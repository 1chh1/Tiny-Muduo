#include "Connector.h"
#include "Channel.h"
#include "EventLoop.h"
#include "SocketsTool.h"
#include "Logger.h"
#include <algorithm>
#include <errno.h>
#include <unistd.h>

const int Connector::kMaxRetryDelayMs;
const int Connector::kInitRetryDelayMs;

/*
自连接检测：比较 getsockname 和 getpeername
什么情况下本地地址会等于对端地址？
内核挑临时端口时不排除正在监听的端口，所以"连 127.0.0.1:8888，本地也拿到 8888"是可能发生的
这种连接 connect 成功，但它连的是自己，双方永远收不到想要的数据
现象极其诡异，连接建立成功，然后永远没有响应，所以命中就按失败处理，重试换端口
*/
static bool isSelfConnect(int sockfd)
{
    InetAddress localAddr = SocketsTool::getLocalAddr(sockfd);
    InetAddress peerAddr  = SocketsTool::getPeerAddr(sockfd);
    const sockaddr_in* l = localAddr.getSockAddr();
    const sockaddr_in* p = peerAddr.getSockAddr();
    return (l->sin_port == p->sin_port) && (l->sin_addr.s_addr == p->sin_addr.s_addr);
}

// 构造里一个 fd 都不建，这时候还不知道用户会不会调 start()
// socket 要等到真正发起连接时才创建
Connector::Connector(EventLoop* loop, const InetAddress& serverAddr):m_loop(loop), 
                                                                     m_serverAddr(serverAddr), 
                                                                     m_connect(false), 
                                                                     m_state(kDisconnected), 
                                                                     m_retryDelayMs(kInitRetryDelayMs)
{
    LOG_DEBUG("Connector::Connector[%p]", this);
}

Connector::~Connector()
{
    LOG_DEBUG("Connector::~Connector[%p]", this);
    // 正常流程下走到这里时 m_channel 应该已经是空的
    // 所有退出路径都会先经过 removeAndResetChannel
    // 这里是兜底
    // 注意，Channel 的析构不关 fd ，所以这里必须手动 close
    // 而且顺序不能反
    // 先从 epoll 摘掉，再关 fd
    if(m_channel)
    {
        m_channel->disableAll();
        m_channel->remove();
        ::close(m_channel->fd());
        m_channel.reset();
    }
}

/*
发起一次非阻塞连接，然后按 errno 分成三类
判断依据不是错误码大小，而是再试一次有没有意义
    可以重试的：对方没监听、网络不通、本地端口被占 —— 过一会儿可能就好了
    不能重试的：权限、fd 非法、不是 socket —— 这是代码写错了，试一万次也一样
*/
void Connector::connect()
{
    int sockfd = SocketsTool::createNONBLOCKING();
    int ret = SocketsTool::connect(sockfd, m_serverAddr);
    int savedErrno = (ret == 0) ? 0 : errno;

    switch(savedErrno)
    {
        // 进行中 / 已连上
        // 都去等可写事件
        case 0:
        case EINPROGRESS:
        case EINTR:
        case EISCONN:
            connecting(sockfd);
            break;

        // 可重试
        // 关掉，退避一段时间再来
        case EAGAIN:
        case EADDRINUSE:
        case EADDRNOTAVAIL:
        case ECONNREFUSED:
        case ENETUNREACH:
            retry(sockfd);
            break;

        // 编程 / 权限错误
        // 重试也没用，直接放弃
        case EACCES:
        case EPERM:
        case EAFNOSUPPORT:
        case EALREADY:
        case EBADF:
        case EFAULT:
        case ENOTSOCK:
            LOG_ERROR("%s : %s : %d connect error : %d", __FILE__, __FUNCTION__, __LINE__, savedErrno);
            ::close(sockfd);
            break;

        // 未知错误
        // 同样放弃
        default:
            LOG_ERROR("%s : %s : %d unexpected connect error : %d", __FILE__, __FUNCTION__, __LINE__, savedErrno);
            ::close(sockfd);
            break;
    }
}

/*
把 connfd 变成一个会被 EPOLLOUT 唤醒的事件源
为什么只注册写和错误，不注册读
    1. 连接阶段没有数据可读
    2. 可写 == connect 有结果了
    3. EPOLLERR 可能比 EPOLLOUT 先到，所以错误回调也要接
*/
void Connector::connecting(int sockfd)
{
    setStatus(kConnecting);
    m_channel.reset(new Channel(m_loop, sockfd));
    m_channel->setWriteCallBack(std::bind(&Connector::handleWrite, this));
    m_channel->setErrorCallBack(std::bind(&Connector::handleError, this));

    // 只关心可写
    // 可写意味着连接有结果了
    m_channel->enableWriting();
}

/*
EPOLLOUT 到了 = 有结果了，但可写本身不代表成功，必须再查 SO_ERROR
两个细节：
    removeAndResetChannel() 必须在回调用户之前做完
        —— 否则同一时刻新旧两个 Channel 都挂在 epoll 上，旧的可能把事件再处理一遍
    成功时要把 m_retryDelayMs 复位
        —— 否则一个曾经退避到 60 秒的连接，下次断线重连第一次失败就得等 60 秒
*/
void Connector::handleWrite()
{
    if(m_state == kConnecting)
    {
        int sockfd = removeAndResetChannel(); // 先摘干净
        int err = SocketsTool::getSocketError(sockfd); // 再查结果

        if(err)
        {
            retry(sockfd);
        }
        else if(isSelfConnect(sockfd)) // 自连接检测
        {
            retry(sockfd);
        }
        else
        {
            // 状态要跟着事实走，fd 交出去了才是 kConnected
            setStatus(kConnected);
            if(m_connect)
            {
                m_retryDelayMs = kInitRetryDelayMs;
                if(m_newConnectionCallBack)
                {
                    m_newConnectionCallBack(sockfd); // fd 交出去
                }
                else
                {
                    // 没人接收的 fd 必须自己关掉，否则泄漏
                    ::close(sockfd);
                }
            }
            else
            {
                // 走到这里说明连上的瞬间用户已经叫停了
                // 状态必须回到 kDisconnected ，fd 已经关了，如果还停在 kConnected ，以后 startInLoop 会被状态检查挡掉，这个 Connector 就永久失效了
                setStatus(kDisconnected);
                ::close(sockfd);
            }
        }
    }
    else
    {
        // 迟到的可写事件，stop() 已经把 channel 摘掉了，但本轮 epoll_wait 的事件列表里还有它
        // m_channel 可能已经为空，所以必须先判空再清理
        LOG_ERROR("Connector::handleWrite - unexpected event, state = %d", m_state);
        if(m_channel)
        {
            int sockfd = removeAndResetChannel();
            ::close(sockfd);
        }
    }
}

// EPOLLERR 比 EPOLLOUT 先到时走这里
// 处理和失败分支完全一样
void Connector::handleError()
{
    LOG_ERROR("%s : %s : %d Connector::handleError state = %d", __FILE__, __FUNCTION__, __LINE__, m_state);
    if(m_state == kConnecting)
    {
        int sockfd = removeAndResetChannel();
        int err = SocketsTool::getSocketError(sockfd);
        LOG_ERROR("%s : %s : %d SO_ERROR = %d", __FILE__, __FUNCTION__, __LINE__, err);
        retry(sockfd);
    }
}

/*
从 epoll 摘掉并交出 fd，同时安排 channel 的延迟销毁
为什么不当场 reset
    此刻正在 Channel::handleEvent 的调用栈里，m_channel 就是那个正在调回调的对象
    当场析构它 = 在自己的成员函数里删掉自己，后面访问任何成员都是 use-after-free
    所以把销毁投递到下一轮，等回调栈退干净了再执行
*/
int Connector::removeAndResetChannel()
{
    m_channel->disableAll();
    m_channel->remove();
    int sockfd = m_channel->fd();
    // 不能在这里直接 reset ，此刻正在 Channel::handleEvent 的调用栈里
    // 析构掉正在使用的对象会导致 use-after-free
    m_loop->queueInLoop(std::bind(&Connector::resetChannel, shared_from_this()));
    return sockfd;
}

void Connector::resetChannel()
{
    m_channel.reset();
}

/*
失败 / 主动停止的统一善后
为什么先 close
    失败的 socket 不能复用，错误状态会"粘"在上面，重试必须新建一个
为什么用 runAfter 而不是 sleep
    sleep 会让整个事件循环停摆，期间所有连接和定时器全部停住
为什么用 shared_from_this
    定时器要等 1 到 60 秒，这期间必须把 Connector 保活
为什么 stopInLoop 里也调它
    此时 m_connect 已经是 false ，只会关 fd + 置状态，不会安排重试，一个函数承担"失败重试"和"主动停止"两种用途，靠的就是 m_connect 这个开关
*/
void Connector::retry(int sockfd)
{
    ::close(sockfd); // 失败的 fd 不能复用
    setStatus(kDisconnected);

    if(m_connect)
    {
        LOG_INFO("Connector::retry - retry connecting to %s in %d milliseconds", m_serverAddr.toIPPort().c_str(), m_retryDelayMs);

        m_loop->runAfter(m_retryDelayMs / 1000.0, std::bind(&Connector::startInLoop, shared_from_this()));

        m_retryDelayMs = std::min(m_retryDelayMs * 2, kMaxRetryDelayMs);
    }
    else
    {
        LOG_DEBUG("%s do not connect", __FUNCTION__);
    }
}

// 意愿立即生效，哪怕是别的线程调的，真正的动作投递到 loop 线程
void Connector::start()
{
    m_connect = true;
    m_loop->runInLoop(std::bind(&Connector::startInLoop, shared_from_this()));
}

void Connector::startInLoop()
{
    if(!inLoopThread(__FUNCTION__))
    {
        return;
    }
    if(m_state != kDisconnected)
    {
        return;
    }

    if(m_connect)
    {
        connect();
    }
    else
    {
        LOG_DEBUG("%s do not connect", __FUNCTION__);
    }
}

/*
停止"尝试连接"，不负责关闭已经建立的连接
已经连上的 TcpConnection 要关，得调 TcpClient::disconnect()
用 queueInLoop 而不是 runInLoop 的原因是 stop 很可能从某个事件回调里被调用
直接执行会让 channel 在当前回调栈里被操作，甚至有 use-after-free 的风险
*/
void Connector::stop()
{
    m_connect = false;
    m_loop->queueInLoop(std::bind(&Connector::stopInLoop, shared_from_this()));
}

void Connector::stopInLoop()
{
    if(!inLoopThread(__FUNCTION__))
    {
        return;
    }
    if(m_state == kConnecting)
    {
        setStatus(kDisconnected);
        int sockfd = removeAndResetChannel();
        retry(sockfd);
    }
}

void Connector::restart()
{
    if(!inLoopThread(__FUNCTION__))
    {
        return;
    }
    setStatus(kDisconnected);
    m_retryDelayMs = kInitRetryDelayMs;
    m_connect = true;
    startInLoop();
}

void Connector::setStatus(Status state)
{
    if(state == m_state)
    {
        return;
    }

    switch(state)
    {
        case kDisconnected:
            LOG_DEBUG("kDisconnected");
            break;
        case kConnecting:
            LOG_DEBUG("kConnecting");
            break;
        case kConnected:
            LOG_DEBUG("kConnected");
            break;
    }

    m_state = state;
}

bool Connector::inLoopThread(const char* func) const
{
    if(m_loop->isInLoopThread())
    {
        return true;
    }
    LOG_ERROR("Connector::%s [%p] called in wrong thread", func, this);
    return false;
}
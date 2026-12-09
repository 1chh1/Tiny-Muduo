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

static bool isSelfConnect(int sockfd)
{
    InetAddress localAddr = SocketsTool::getLocalAddr(sockfd);
    InetAddress peerAddr  = SocketsTool::getPeerAddr(sockfd);
    const sockaddr_in* l = localAddr.getSockAddr();
    const sockaddr_in* p = peerAddr.getSockAddr();
    return (l->sin_port == p->sin_port) && (l->sin_addr.s_addr == p->sin_addr.s_addr);
}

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
    if(m_channel)
    {
        m_channel->disableAll();
        m_channel->remove();
        ::close(m_channel->fd());
        m_channel.reset();
    }
}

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
                    ::close(sockfd);
                }
            }
            else
            {
                // 走到这里说明连上的瞬间用户已经叫停了
                setStatus(kDisconnected);
                ::close(sockfd);
            }
        }
    }
    else
    {
        // 已经不在连接中了，这个 fd 丢掉
        LOG_ERROR("Connector::handleWrite - unexpected event, state = %d", m_state);
        if(m_channel)
        {
            int sockfd = removeAndResetChannel();
            ::close(sockfd);
        }
    }
}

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
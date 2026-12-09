#include "TcpClient.h"
#include "Connector.h"
#include "EventLoop.h"
#include "TcpConnection.h"
#include "SocketsTool.h"
#include "Logger.h"
#include <cstdio>
#include <functional>
#include <unistd.h>

namespace{
    void defaultConnectionCallBack(const TcpConnectionPtr&) {}

    void defaultMessageCallBack(const TcpConnectionPtr&, Buffer* buf, Timestamp)
    {
        buf->retrieveAll();
    }
}

namespace detail{
    void removeConnection(EventLoop* loop, const TcpConnectionPtr& conn)
    {
        loop->queueInLoop(std::bind(&TcpConnection::connectDestroyed, conn));
    }
}

static EventLoop* CheckLoopNotNull(EventLoop* loop)
{
    if(loop == nullptr)
    {
        LOG_FATAL("%s : %s : %d  mainloop is null !", __FILE__, __FUNCTION__, __LINE__);
    }
    return loop;
}

TcpClient::TcpClient(EventLoop* loop, const InetAddress& serverAddr, const std::string& nameArg):m_loop(CheckLoopNotNull(loop)),
                                                                                                 m_connector(new Connector(loop, serverAddr)),
                                                                                                 m_name(nameArg),
                                                                                                 m_connectionCallBack(defaultConnectionCallBack),
                                                                                                 m_messageCallBack(defaultMessageCallBack),
                                                                                                 m_retry(false),
                                                                                                 m_connect(true),
                                                                                                 m_nextConnID(1)
{
    m_connector->setNewConnectionCallBack(std::bind(&TcpClient::newConnection, this, std::placeholders::_1));
    LOG_INFO("TcpClient::TcpClient[%s] - connector %p", m_name.c_str(), static_cast<void*>(m_connector.get()));
}

/*
析构，两件事，顺序不能反
1. 先叫停 Connector
   Connector 可能正挂着一个重试定时器
   不叫停的话，定时器触发会去 connect()，然后回调到一个已经销毁的 TcpClient
2. 把 TcpConnection 的 closeCallBack 换掉
   TcpClient 死了，但 TcpConnection 可能还活着
   它的 closeCallBack 原本绑的是 &TcpClient::removeConnection ，指向一块已经释放的内存
   下次断开时一调就崩，换成 detail::removeConnection ，那个函数完全不依赖 TcpClient
*/
TcpClient::~TcpClient()
{
    m_connector->stop();

    TcpConnectionPtr conn;
    bool unique = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        unique = m_connection.unique();
        conn = m_connection;
    }

    if(conn)
    {
        CloseCallBack cb = std::bind(&detail::removeConnection, m_loop, std::placeholders::_1);
        m_loop->runInLoop(std::bind(&TcpConnection::setCloseCallBack, conn, cb));

        // 只有"我是最后一个持有者"才主动断开
        // conn->connected() 是必需的
        // shutdown 内部只对 kConnected 生效
        // 状态不对时它什么都不做，加了判断语义更清楚
        if(unique && conn->connected())
        {
            conn->shutdown();
        }
    }
}

// 注意，如果 Connector 还停在 kConnected
// 这里的 start() 会被 Connector 的状态检查挡掉
void TcpClient::connect()
{
    m_connect = true;
    m_connector->start();
}

/*
优雅断开，为什么先把 conn 拷出来，解锁，再调 shutdown
    shutdown() 内部会 runInLoop ，如果当前正好在 loop 线程，它会立刻执行 shutdownInLoop
    万一这条路径最终回调到 removeConnection() —— 而它也要锁 m_mutex
    std::mutex 不可重入，当场死锁
    规则，锁内只碰自己的成员，绝不调用可能回调进来的外部函数
*/
void TcpClient::disconnect()
{
    m_connect = false;

    TcpConnectionPtr conn;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        conn = m_connection;
    }

    if(conn)
    {
        conn->shutdown();
    }
}

// 只叫停 Connector 停止尝试连接，不关闭已经建立的连接
// 要连已有的连接一起断，先 disconnect() 再 stop()
void TcpClient::stop()
{
    m_connect = false;
    m_connector->stop();
}

// 返回的是值拷贝，锁一放，用户拿到的是强引用
// 即使这期间 removeConnection 把成员清零了，对象在用户手里也还活着
TcpConnectionPtr TcpClient::connection() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_connection;
}

/*
Connector 连上了，fd 交到这里
线程检查失败时为什么要 close(sockfd)
    这个 fd 是 Connector 通过回调"交给"我们的，责任已经转移
    Connector 那边 channel 已经摘掉，也不会再关它，我们直接 return 就是泄漏
*/
void TcpClient::newConnection(int sockfd)
{
    if(!inLoopThread(__FUNCTION__))
    {
        ::close(sockfd);
        return;
    }

    InetAddress peerAddr  = SocketsTool::getPeerAddr(sockfd);
    InetAddress localAddr = SocketsTool::getLocalAddr(sockfd);

    char buf[64];
    snprintf(buf, sizeof(buf), ":%s#%d", peerAddr.toIPPort().c_str(), m_nextConnID);
    m_nextConnID++;
    std::string connName = m_name + buf;

    TcpConnectionPtr conn(new TcpConnection(m_loop, connName, sockfd, localAddr, peerAddr));

    conn->setConnectionCallBack(m_connectionCallBack);
    conn->setMessageCallBack(m_messageCallBack);
    conn->setWriteCompleteCallBack(m_writeCompleteCallBack);
    conn->setCloseCallBack(std::bind(&TcpClient::removeConnection, this, std::placeholders::_1));

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_connection = conn;
    }

    // 直接调，不投递
    // 本函数由 Connector::handleWrite 触发，而 Connector 就在 m_loop 上，已经在正确的线程了
    // 另外，必须放在 m_connection = conn 之后，因为 connectionCallBack 里用户可能调 connection()
    conn->connectEstablished();
}

/*
连接断开的收尾
三个动作的顺序有讲究
    1. 先从成员里摘掉 —— 摘掉之后 connection() 立刻返回空，用户不会再拿到一个已经断开的连接去 send
    2. 再投递 connectDestroyed —— 此刻正在 TcpConnection::handleClose 的回调栈里，直接调会在回调栈里销毁正在使用的对象
    3. 最后决定要不要重连
*/
void TcpClient::removeConnection(const TcpConnectionPtr& conn)
{
    if(!inLoopThread(__FUNCTION__))
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);

        // "只有确实是我，才把我摘掉"
        // 如果直接 reset ，在"旧连接断开和重连成功挤在同一轮"的场景下
        // 会把刚建立的新连接从成员里抹掉 —— 对象还活着，但 connection() 返回空
        // 上层以为没连上，实际连上了，后续所有判断全错
        if(m_connection == conn)
        {
            m_connection.reset();
        }
        else
        {
            LOG_ERROR("TcpClient::removeConnection - stale connection %s", conn->name().c_str());
        }
    }

    // conn 是按值传进来的 shared_ptr ，functor 把它拷一份进去
    // 这份拷贝把对象保活到下一轮 connectDestroyed 执行完
    m_loop->queueInLoop(std::bind(&TcpConnection::connectDestroyed, conn));

    if(m_retry && m_connect)
    {
        LOG_INFO("TcpClient::connect[%s] - reconnecting to %s", m_name.c_str(), m_connector->serverAddress().toIPPort().c_str());
        m_connector->restart();
    }
}

bool TcpClient::inLoopThread(const char* func) const
{
    if(m_loop->isInLoopThread())
    {
        return true;
    }
    LOG_ERROR("TcpClient::%s [%p] called in wrong thread", func, this);
    return false;
}
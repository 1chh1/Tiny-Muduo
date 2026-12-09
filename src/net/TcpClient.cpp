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

        if(unique && conn->connected())
        {
            conn->shutdown();
        }
    }
}

void TcpClient::connect()
{
    m_connect = true;
    m_connector->start();
}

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

void TcpClient::stop()
{
    m_connect = false;
    m_connector->stop();
}

TcpConnectionPtr TcpClient::connection() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_connection;
}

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

    conn->connectEstablished();
}

void TcpClient::removeConnection(const TcpConnectionPtr& conn)
{
    if(!inLoopThread(__FUNCTION__))
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(m_connection == conn)
        {
            m_connection.reset();
        }
        else
        {
            LOG_ERROR("TcpClient::removeConnection - stale connection %s", conn->name().c_str());
        }
    }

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
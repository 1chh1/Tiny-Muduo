#pragma once

#include "noncopyable.h"
#include "CallBack.h"
#include "InetAddress.h"
#include <mutex>
#include <string>
#include <atomic>

class EventLoop;
class Connector;

using ConnectorPtr = std::shared_ptr<Connector>;

/*
TcpClient 只做四件事
    1. 持有一个 Connector ，让它负责"连"
    2. 持有一个 TcpConnection ，管连上之后的读写与生命周期
    3. 把用户设的三个回调转发给 TcpConnection
    4. 连接断开后决定要不要重连
*/
class TcpClient : noncopyable{
public:
    TcpClient(EventLoop* loop, const InetAddress& serverAddr, const std::string& nameArg);
    ~TcpClient();

    // 开始连接
    void connect();
    // 断开
    void disconnect();
    // 叫停
    void stop();

    // 取当前连接
    TcpConnectionPtr connection() const;

    EventLoop* getLoop() const { return m_loop; }
    bool retry() const { return m_retry; }
    // 允许断线后自动重连
    void enableRetry() { m_retry = true; }

    const std::string& name() const { return m_name; }

    void setConnectionCallBack(const ConnectionCallBack& cb) { m_connectionCallBack = cb; }
    void setMessageCallBack(const MessageCallBack& cb) { m_messageCallBack = cb; }
    void setWriteCompleteCallBack(const WriteCompleteCallBack& cb) { m_writeCompleteCallBack = cb; }

private:
    // Connector 连上了，fd 交到这里
    void newConnection(int sockfd);
    // TcpConnection 断开了，回调到这里
    void removeConnection(const TcpConnectionPtr& conn);

    bool inLoopThread(const char* func) const;

    EventLoop* m_loop;
    ConnectorPtr m_connector;

    const std::string m_name;

    ConnectionCallBack m_connectionCallBack;
    MessageCallBack m_messageCallBack;
    WriteCompleteCallBack m_writeCompleteCallBack;

    std::atomic<bool> m_retry;    // 允许自动重连吗
    std::atomic<bool> m_connect;  // 当前想不想连
    int m_nextConnID; // 连接名计数器

    // 只有 m_connection 需要锁，写它的是 loop 线程的 newConnection / removeConnection
    // 读它的可能是任意线程
    // 不锁可能读到"写了一半"的指针状态
    mutable std::mutex m_mutex;
    TcpConnectionPtr m_connection;
};
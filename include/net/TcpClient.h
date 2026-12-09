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
    int m_nextConnID;

    mutable std::mutex m_mutex;
    TcpConnectionPtr m_connection;
};
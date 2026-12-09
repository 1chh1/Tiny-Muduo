#pragma once

#include "noncopyable.h"
#include "InetAddress.h"
#include <functional>
#include <memory>
#include <atomic>

class EventLoop;
class Channel;

class Connector : noncopyable,
                  public std::enable_shared_from_this<Connector>
{
public:
    using NewConnectionCallBack = std::function<void(int sockfd)>;

    enum Status{
        kDisconnected,
        kConnecting,
        kConnected
    };

    Connector(EventLoop* loop, const InetAddress& serverAddr);
    ~Connector();

    void setNewConnectionCallBack(const NewConnectionCallBack& cb) { m_newConnectionCallBack = cb; }

    // 可以跨线程调用
    void start();
    void stop();

    // 只能在 loop 线程调用
    void restart();

    const InetAddress& serverAddress() const { return m_serverAddr; }
    Status state() const { return m_state; }

private:
    void startInLoop();
    void stopInLoop();
    void connect();
    void connecting(int sockfd);
    void handleWrite();
    void handleError();
    int removeAndResetChannel();
    void resetChannel();
    void retry(int sockfd);
    void setStatus(Status op);
    bool inLoopThread(const char* func) const;

    static const int kMaxRetryDelayMs = 60 * 1000;
    static const int kInitRetryDelayMs = 1000;

    EventLoop* m_loop;
    InetAddress m_serverAddr;
    std::atomic<bool> m_connect; // 当前用户还想不想连
    Status m_state;
    std::unique_ptr<Channel> m_channel;
    NewConnectionCallBack m_newConnectionCallBack;
    int m_retryDelayMs;
};
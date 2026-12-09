#pragma once

#include "noncopyable.h"
#include "InetAddress.h"
#include <functional>
#include <memory>
#include <atomic>

class EventLoop;
class Channel;

/*
Connector
主动发起连接的那一半，和 Acceptor 严格对称
Acceptor  = listenfd 可读 → accept → 交出一个新 fd
Connector = connfd 可写 → 查 SO_ERROR → 交出一个已连上的 fd
两条最容易被忽略的约束
    1. 必须由 shared_ptr 管理。
       重试走的是 runAfter + shared_from_this ，定时器要持一份强引用把对象保活到回调触发。
       用栈对象或裸 new ，第一次 start() 就会抛 bad_weak_ptr
    2. 不存 fd 成员
       每次连接尝试都是一个新 socket，失败即关，成功即交出
       fd 只活在 connect / handleWrite / retry 的局部变量里。
       这样 Connector 关掉一个已经交出去的 fd 在代码上根本不可能发生
*/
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
    void connecting(int sockfd); // 把 connfd 注册进 epoll ，只等可写
    void handleWrite(); // EPOLLOUT ，取 SO_ERROR ，判定成功 / 失败
    void handleError(); // EPOLLERR ，比 EPOLLOUT 先到时走这里，同样按失败处理
    int removeAndResetChannel(); // 摘 epoll ，交出 fd ，延迟销毁 channel
    void resetChannel(); // 延迟到下一轮事件循环才真正析构 channel
    void retry(int sockfd);
    void setStatus(Status op);
    bool inLoopThread(const char* func) const;

    static const int kMaxRetryDelayMs = 60 * 1000;
    static const int kInitRetryDelayMs = 1000;

    EventLoop* m_loop;
    InetAddress m_serverAddr;
    std::atomic<bool> m_connect; // 当前用户还想不想连，用 atomic 原因是 start / stop 允许跨线程调用
    Status m_state;
    std::unique_ptr<Channel> m_channel; // 只在 kConnecting 期间有效。每次重连都要换一个新对象
    NewConnectionCallBack m_newConnectionCallBack;
    int m_retryDelayMs; // 下一次重试要等多久
};
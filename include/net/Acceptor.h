#pragma once

#include "noncopyable.h"
#include "Socket.h"
#include "Channel.h"
#include <functional>

class EventLoop;
class InetAddress;

/*
把 listenfd 包装成一个 Channel ，让接受连接也走事件驱动
listenfd 可读 == 有新连接待 accept
这样框架里不需要为 accept 写任何特殊分支，它和普通读写事件长得一模一样
*/
class Acceptor : noncopyable{
public:
    using NewConnectionCallBack = std::function<void(int sockfd, const InetAddress&)>;
    Acceptor(EventLoop* loop, const InetAddress& listenAddr, bool reuseport);
    ~Acceptor();

    void setNewConnectionCallBack(const NewConnectionCallBack& cb)
    {
        m_newConnectionCallBack = cb;
    }

    bool listening() const { return m_listening; }
    void listen();

private:
    void handleRead();

    EventLoop* m_loop; // Acceptor 用的就是用户定义的 baseloop ，也就是 mainloop
    Socket m_acceptSocket;
    Channel m_acceptChannel;
    NewConnectionCallBack m_newConnectionCallBack;
    bool m_listening;
    int m_idlefd; // 预留的备用 fd ，平时占着不用，fd 耗尽时靠它腾出名额，避免 accept 忙循环
};
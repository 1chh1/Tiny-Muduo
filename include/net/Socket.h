#pragma once

#include "noncopyable.h"

class InetAddress;

// 封装 socketfd
class Socket : noncopyable{
public:
    explicit Socket(int sockfd):m_sockfd(sockfd) {}

    ~Socket();

    int fd() const { return m_sockfd; }
    void bindAddress(const InetAddress& LocalAddr);
    void listen();
    int accept(InetAddress* peerAddr); // 返回 connfd，并把对端地址写进 peerAddr

    void shutdownWrite(); // 半关闭，只关写方向，发 FIN ，读方向还能收

    void setTcpNoDelay(bool on); // 禁用 Nagle
    void setReuseAddr(bool on); // 允许 bind TIME_WAIT 的地址
    void setReusePort(bool on); // 多进程绑同一端口
    void setKeepAlive(bool on); // TCP 层保活探测

private:
    const int m_sockfd;
};
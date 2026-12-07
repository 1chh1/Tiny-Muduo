#pragma once

#include <sys/socket.h>

class InetAddress;

namespace SocketsTool{
    // 创建一个非阻塞并且 exec 时自动关闭的 TCP socket，失败直接终止程序
    int createNONBLOCKING();

    // 非阻塞 connect ，返回 0 表示立刻连上，-1 表示要看 errno
    int connect(int sockfd, const InetAddress& serverAddr);

    // 取出挂在 socket 上的错误码
    int getSocketError(int sockfd);

    // 取本地地址 / 对端地址
    InetAddress getLocalAddr(int sockfd);
    InetAddress getPeerAddr(int sockfd);
}
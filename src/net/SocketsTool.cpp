#include "SocketsTool.h"
#include "InetAddress.h"
#include "Logger.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>

namespace SocketsTool{
    int createNONBLOCKING()
    {
        int sockfd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if(sockfd < 0)
        {
            LOG_FATAL("%s : %s : %d socket create error : %d", __FILE__, __FUNCTION__, __LINE__, errno);
        }
        return sockfd;
    }

    int connect(int sockfd, const InetAddress& serverAddr)
    {
        return ::connect(sockfd, (const sockaddr*)serverAddr.getSockAddr(), sizeof(sockaddr_in));
    }

    int getSocketError(int sockfd)
    {
        int optval;
        socklen_t optlen = sizeof(optval);
        if(::getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &optval, &optlen) < 0)
        {
            return errno;
        }
        return optval;
    }

    InetAddress getLocalAddr(int sockfd)
    {
        sockaddr_in localaddr;
        memset(&localaddr, 0, sizeof(localaddr));
        socklen_t addrlen = sizeof(localaddr);
        if(::getsockname(sockfd, (sockaddr*)&localaddr, &addrlen) < 0)
        {
            LOG_ERROR("%s : %s : %d getsockname error : %d", __FILE__, __FUNCTION__, __LINE__, errno);
        }
        return InetAddress(localaddr);
    }

    InetAddress getPeerAddr(int sockfd)
    {
        sockaddr_in peeraddr;
        memset(&peeraddr, 0, sizeof(peeraddr));
        socklen_t addrlen = sizeof(peeraddr);
        if(::getpeername(sockfd, (sockaddr*)&peeraddr, &addrlen) < 0)
        {
            LOG_ERROR("%s : %s : %d getpeername error : %d", __FILE__, __FUNCTION__, __LINE__, errno);
        }
        return InetAddress(peeraddr);
    }
}
#include "Acceptor.h"
#include "Logger.h"
#include "InetAddress.h"
#include <sys/types.h>
#include <sys/socket.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>

static int createNonblocking()
{
    int sockfd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if(sockfd < 0)
    {
        LOG_FATAL("%s : %s : %d listen socket create error : %d", __FILE__, __FUNCTION__, __LINE__, errno);
    }
    return sockfd;
}

Acceptor::Acceptor(EventLoop* loop, const InetAddress& listenAddr, bool reuseport):m_loop(loop), 
                                                                                   m_acceptSocket(createNonblocking()), 
                                                                                   m_acceptChannel(loop, m_acceptSocket.fd()), 
                                                                                   m_listening(false), 
                                                                                   m_idlefd(::open("/dev/null", O_RDONLY | O_CLOEXEC)) // 启动时就预留一个 fd
{
    m_acceptSocket.setReuseAddr(true);
    if(reuseport)
    {
        m_acceptSocket.setReusePort(true);
    }
    m_acceptSocket.bindAddress(listenAddr);
    m_acceptChannel.setReadCallBack(std::bind(&Acceptor::handleRead, this));
}

Acceptor::~Acceptor()
{
    m_acceptChannel.disableAll();
    m_acceptChannel.remove();
    ::close(m_idlefd);
}

void Acceptor::listen()
{
    if(m_listening)
    {
        return;
    }
    m_listening = true;
    m_acceptSocket.listen();
    m_acceptChannel.enableReading();
}

void Acceptor::handleRead()
{
    InetAddress peerAddr;
    int connfd = m_acceptSocket.accept(&peerAddr);
    if(connfd >= 0)
    {
        if(m_newConnectionCallBack)
        {
            m_newConnectionCallBack(connfd, peerAddr);
        }
        else
        {
            ::close(connfd);
        }
    }
    else
    {
        const int savedErrno = errno;
        LOG_ERROR("%s : %s : %d accept error : %d", __FILE__, __FUNCTION__, __LINE__, savedErrno);
        if(savedErrno == EMFILE)
        {
            LOG_ERROR("%s : %s : %d sockfd reach limit", __FILE__, __FUNCTION__, __LINE__);
            ::close(m_idlefd);
            int fd = ::accept(m_acceptSocket.fd(), NULL, NULL);
            if(fd >= 0)
            {
                ::close(fd);
            }
            m_idlefd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        }
    }
}
// 基于 Tiny-Muduo 的回声服务器
#include "TcpServer.h"
#include "EventLoop.h"
#include "InetAddress.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>

using namespace std::placeholders;

class EchoServer
{
public:
    EchoServer(EventLoop* loop, const InetAddress& listenAddr, const std::string& nameArg):m_server(loop, listenAddr, nameArg)
    {
        // 连接建立 / 断开
        m_server.setConnectionCallBack(std::bind(&EchoServer::onConnection, this, _1));

        // 收到数据
        m_server.setMessageCallBack(std::bind(&EchoServer::onMessage, this, _1, _2, _3));

        // 设置 IO 线程数
        m_server.setThreadNum(2);
    }

    void start() { m_server.start(); }

private:
    void onConnection(const TcpConnectionPtr& conn)
    {
        if(conn->connected())
        {
            std::cout << "[+] " << conn->peerAddress().toIPPort()
                      << " -> " << conn->localAddress().toIPPort()
                      << "  name=" << conn->name() << std::endl;
        }
        else
        {
            std::cout << "[-] " << conn->peerAddress().toIPPort()
                      << "  name=" << conn->name() << std::endl;
        }
    }

    void onMessage(const TcpConnectionPtr& conn, Buffer* buf, Timestamp receiveTime)
    {
        std::string msg = buf->retrieveAllAsString();

        std::cout << "[recv] " << msg.size() << " 字节 "
                  << receiveTime.toString() << " : " << msg;

        if(!msg.empty() && msg.back() != '\n')
        {
            std::cout << std::endl;
        }

        // 原样发回去
        conn->send(msg);
    }

    TcpServer m_server;
};

int main(int argc, char** argv)
{
    int port = (argc > 1) ? std::atoi(argv[1]) : 6000;

    EventLoop loop;                                  // 主线程的事件循环
    InetAddress listenAddr(port, "0.0.0.0");
    EchoServer server(&loop, listenAddr, "EchoServer");

    server.start();                                  // 起 IO 线程 + listen
    loop.loop();                                     // 主线程进入事件循环
    return 0;
}
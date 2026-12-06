#pragma once

#include "Poller.h"
#include <vector>
#include <sys/epoll.h>

class EPollPoller : public Poller{
public:
    EPollPoller(EventLoop* loop);
    ~EPollPoller() override;

    // 重写基类 Poller 的抽象方法
    Timestamp poll(int timeout, ChannelList* activeChannels) override;
    void updateChannel(Channel* channel) override;
    void removeChannel(Channel* channel) override;

private:
    static const int InitEventListSize = 16; // epoll_wait 一次最多带回 16 个事件，如果一次返回满了，说明可能还有事件没取完，下次前容量翻倍

    // 填写活跃的连接，为什么是 const ，它不修改成员，只读 m_events 并往输出参数里填
    void fillActiveChannels(int numEvents, ChannelList* activeChannels) const;
    // 更新 Channel 通道
    void update(int op, Channel* channel);

    using EventList = std::vector<epoll_event>;

    int m_epollfd; // epoll_create1 返回的句柄，析构时 close
    EventList m_events; // epoll_wait 的输出缓冲区，容量会自适应增长
};
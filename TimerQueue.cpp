#include "TimerQueue.h"
#include "EventLoop.h"
#include "Logger.h"
#include <cerrno>
#include <sys/timerfd.h>
#include <unistd.h>

namespace{
    int createtimerfd()
    {
        int timerfd = ::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);

        if(timerfd < 0)
        {
            LOG_FATAL("timerfd_create error : %d", errno);
        }

        return timerfd;
    }
}

TimerQueue::TimerQueue(EventLoop* loop):m_loop(loop), 
                                        m_timerfd(createtimerfd()), 
                                        m_timerfdchannel(loop, m_timerfd), 
                                        m_callingExpTimers(false)
{
    // timerfd 可读时，由 TimerQueue 处理到期任务
    m_timerfdchannel.setReadCallBack([this](Timestamp){ handleRead(); });

    // 开始监听 timerfd 的读事件
    m_timerfdchannel.enableReading();
}

TimerQueue::~TimerQueue()
{
    // 不再监听任何事件
    m_timerfdchannel.disableAll();

    // 从 Poller 中移除 Channel
    m_timerfdchannel.remove();

    // 关闭定时器文件描述符
    ::close(m_timerfd);

    // 释放仍由 TimerQueue 管理的 Timer
    for(const Entry& entry : m_Timers)
    {
        delete entry.second;
    }
}
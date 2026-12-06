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

    struct timespec howMuchTimeFromNow(Timestamp when){ // 计算距离到期还有多久
        int64_t microseconds = when.microSecondsSinceEpoch() - Timestamp::now().microSecondsSinceEpoch(); // 到期时间 - 当前时间

        if(microseconds < 100) // it_value 为 0 会解除定时器，所以设置一个最小的正等待时间
        {
            microseconds = 100;
        }

        struct timespec ts;

        // 微妙转换为秒和纳秒
        ts.tv_sec = static_cast<time_t>(microseconds / Timestamp::kMicroSecondsPerSecond);
        ts.tv_nsec = static_cast<long>((microseconds % Timestamp::kMicroSecondsPerSecond) * 1000);

        return ts;
    }

    void resetimerfd(int timerfd, Timestamp exp) // 重设闹钟
    {
        struct itimerspec newValue{};

        // 设置第一次到期所需的相对等待时间
        newValue.it_value = howMuchTimeFromNow(exp);

        // it_interval 保持为 0 ，内核只通知一次，用户周期任务由 TimerQueue 重新安排

        int ret = ::timerfd_settime(timerfd, 0, &newValue, nullptr); // 使用相对时间并且不关心旧的定时设置

        if(ret < 0)
        {
            LOG_ERROR("timerfd_reset error : %d", errno);
        }
    }

    void readtimerfd(int timerfd) // 读取并确认到期通知
    {
        uint64_t expcnt = 0;
        ssize_t n = ::read(timerfd, &expcnt, sizeof(expcnt));
        if(n != static_cast<ssize_t>(sizeof(expcnt)))
        {
            LOG_ERROR("TimerQueue readtimerfd reads %zd bytes instead of 8", n);
        }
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

TimerID TimerQueue::addTimer(TimerCallBack cb, Timestamp when, double interval)
{
    // 创建定时任务对象
    Timer* timer = new Timer(std::move(cb), when, interval);

    // 把真正的插入操作交给所属 EventLoop 线程
    m_loop->runInLoop([this, timer](){ addTimerInLoop(timer); });

    // 返回任务身份
    return TimerID(timer, timer->seq());
}

bool TimerQueue::insert(Timer* timer)
{
    bool change = false; // 新插入的任务是否为新的最近到期任务

    Timestamp when = timer->exp();

    // 在插入之前，先查看当前最近到期的任务
    TimerList::iterator first = m_Timers.begin();

    if(first == m_Timers.end() || when < first->first) // 如果集合原来为空或者新任务比原最近任务更早
    {
        change = true;
    }

    m_Timers.insert(Entry(when, timer));
    m_activeTimers.insert(ActiveTimer(timer, timer->seq()));

    return change;
}

void TimerQueue::handleRead()
{
    // 本次到期处理统一使用这个时间点
    Timestamp now = Timestamp::now();

    // 读取 timerfd ，确认内核到期通知
    readtimerfd(m_timerfd);

    // 取出所有已经到期的任务
    std::vector<Entry> exp = getExp(now);

    // 标记正在执行到期回调
    m_callingExpTimers = true;

    // 清空上一轮回调期间的取消记录
    m_cancelingTimers.clear();

    // 执行每一个到期任务
    for(const Entry& entry : exp)
    {
        entry.second->run();
    }

    // 本批回调执行结束
    m_callingExpTimers = false;

    // 处理一次性任务、周期任务和下一次闹钟
    reset(exp, now);
}

std::vector<TimerQueue::Entry> TimerQueue::getExp(Timestamp now)
{
    Entry edge(now, reinterpret_cast<Timer*>(UINTPTR_MAX)); // 设置搜索边界
    
    // 找到第一个不应该在本轮执行的任务
    TimerList::iterator end = m_Timers.lower_bound(edge);

    std::vector<Entry> exp(m_Timers.begin(), end); // 本轮需要执行的到期的任务

    m_Timers.erase(m_Timers.begin(), end); // 按时间排序移除本轮到期任务

    for(const Entry& entry : exp) // 按身份排序移除本轮到期任务
    {
        m_activeTimers.erase(ActiveTimer(entry.second, entry.second->seq()));
    }

    return exp;
}

void TimerQueue::reset(const std::vector<Entry>& exp, Timestamp now)
{
    // 逐个处理本批到期任务
    for(const Entry& entry : exp)
    {
        Timer* timer = entry.second;
        ActiveTimer activeTimer(timer, timer->seq());
        bool canceled = m_cancelingTimers.find(activeTimer) != m_cancelingTimers.end();

        if(timer->repeat() && !canceled)
        {
            // 周期任务其没有被取消，计算下一次到期时间，并重新加入两套集合
            timer->restart(now);
            insert(timer);
        }
        else
        {
            // 一次性任务，或者已被取消的周期任务
            delete timer;
        }

        // 根据当前剩余任务中的最近一个，重设内核闹钟
        if(!m_Timers.empty())
        {
            resetimerfd(m_timerfd, m_Timers.begin()->first);
        }
    }
}

void TimerQueue::cancel(TimerID timerid)
{
    m_loop->runInLoop([this, timerid](){ cancelInLoop(timerid); });
}

void TimerQueue::addTimerInLoop(Timer* timer)
{
    bool check = insert(timer);
    if(check)
    {
        resetimerfd(m_timerfd, timer->exp());
    }
}

void TimerQueue::cancelInLoop(TimerID timerid)
{
    if(timerid.m_timer == nullptr)
    {
        return;
    }

    ActiveTimer target(timerid.m_timer, timerid.m_seq);

    ActiveTimerSet::iterator it = m_activeTimers.find(target);

    if(it != m_activeTimers.end()) // 情况一，任务还没到期，仍在两套集合中
    {
        Timer* timer = it->first;
        m_Timers.erase(Entry(timer->exp(),timer));
        m_activeTimers.erase(it);
        delete timer;
    }
    else if(m_callingExpTimers) // 情况二，任务不在有效集合中，而且当前正在执行到期回调，它可能已经在 exp 中，因为只记录取消，不立即 delete
    {
        m_cancelingTimers.insert(target);
    }
    else // 情况三，没有找到，而且当前也没有执行到期回调，说明任务可能已经执行或取消或身份无效，直接返回
    {
        return;
    }
}
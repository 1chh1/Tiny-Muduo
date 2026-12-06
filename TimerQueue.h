#pragma once

#include "Channel.h"
#include "Timer.h"
#include "TimerID.h"
#include "noncopyable.h"
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

class EventLoop;

class TimerQueue : noncopyable{
public:
    TimerQueue(EventLoop* loop);
    ~TimerQueue();

    // 添加定时任务，并返回任务身份
    TimerID addTimer(TimerCallBack cb, Timestamp when, double interval);

    // 根据任务身份取消任务
    void cancel(TimerID timerid);

private:
    // 按到期时间保存任务
    using Entry = std::pair<Timestamp, Timer*>;
    using TimerList = std::set<Entry>;

    // 按任务身份保存任务
    using ActiveTimer = std::pair<Timer*, int64_t>;
    using ActiveTimerSet = std::set<ActiveTimer>;

    // timerfd 可读时，处理到期任务
    void handleRead();

    // 找出所有已经到期的任务
    std::vector<Entry> getExp(Timestamp now);

    // 处理执行完的周期任务，并重设下一次内核闹钟
    void reset(const std::vector<Entry>& exp, Timestamp now);

    // 把新 Timer 放入两套集合，返回值表示它是否成为了最近到期的任务
    bool insert(Timer* timer);

    // 在所属 EventLoop 线程中真正添加任务
    void addTimerInLoop(Timer* timer);

    // 在所属 EventLoop 线程中真正取消任务
    void cancelInLoop(TimerID timerid);

    EventLoop* m_loop; // 这个 TimerQueue 属于哪个 EventLoop
    const int m_timerfd;
    Channel m_timerfdchannel;
    TimerList m_Timers;
    ActiveTimerSet m_activeTimers;
    bool m_callingExpTimers; // 当前是否正在依次执行这一批到期任务的回调
    ActiveTimerSet m_cancelingTimers; // 在这一批到期回调执行期间，哪些任务被要求取消
};
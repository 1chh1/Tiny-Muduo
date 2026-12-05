#pragma once

#include "Timestamp.h"
#include "noncopyable.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <utility>

// 定时任务到期后执行的回调类型
using TimerCallBack = std::function<void()>;

class Timer : noncopyable{
public:
/*
cb : 到期后执行的任务
when : 到期时间
interval : 周期间隔，单位为秒，值为 0 表示一次性任务
*/
    Timer(TimerCallBack cb, Timestamp when, double interval);

    // 执行定时任务
    void run() const
    {
        if(m_callback)
        {
            m_callback();
        }
    }

    // 获取到期时间
    Timestamp exp() const { return m_exp; }

    // 是否是周期性任务
    bool repeat() const { return m_repeat; }

    // 获取任务的唯一序号
    int64_t seq() const { return m_seq; }

    // 如果是周期任务，根据 now 计算下一次到期时间
    void restart(Timestamp now);

private:
    TimerCallBack m_callback; // 到期后执行的回调
    Timestamp m_exp; // 下一次到期时间
    const double m_interval; // 周期间隔，单位为秒
    const bool m_repeat; // 是否为周期性任务
    const int64_t m_seq; // 定时任务的唯一序号
    static std::atomic<int64_t> m_numCreated; // 所有 Timer 对象共用一个计数器，用于生成唯一序号
};
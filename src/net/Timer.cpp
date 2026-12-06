#include "Timer.h"

// 静态成员的定义与初始化
std::atomic<int64_t> Timer::m_numCreated{0};

Timer::Timer(TimerCallBack cb, Timestamp when, double interval):m_callback(std::move(cb)), 
                                                                m_exp(when), 
                                                                m_interval(interval), 
                                                                m_repeat(interval > 0.0), 
                                                                m_seq(++m_numCreated) {}
                                                        
void Timer::restart(Timestamp now)
{
    if(m_repeat)
    {
        // 下一次到期时间 = 当前处理时间 + 周期间隔
        m_exp = addTime(now, m_interval);
    }
    else
    {
        // 一次性任务不需要安排下一次执行
        m_exp = Timestamp();
    }
}
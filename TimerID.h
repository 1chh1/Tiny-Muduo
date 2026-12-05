#pragma once

#include <cstdint>

class Timer;

class TimerID{
public:
    TimerID():m_timer(nullptr), 
              m_seq(0) {}
    
    TimerID(Timer* timer, int64_t seq):m_timer(timer), 
                                       m_seq(seq) {}

private:
    Timer* m_timer;
    int64_t m_seq;

    // TimerQueue 需要读取这两个私有成员
    friend class TimerQueue;
};
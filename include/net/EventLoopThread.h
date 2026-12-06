#pragma once

#include "noncopyable.h"
#include "Thread.h"
#include <functional>
#include <mutex>
#include <condition_variable>
#include <string>

class EventLoop;

/*
一个 EventLoopThread = 一个线程 + 一个 EventLoop ，两者绑死
目的，保证 loop 生在哪个线程就死在哪个线程
*/
class EventLoopThread : noncopyable{
public:
    using ThreadInitCallBack = std::function<void(EventLoop*)>;

    EventLoopThread(const ThreadInitCallBack& cb = ThreadInitCallBack(), const std::string& name = std::string());
    ~EventLoopThread();

    EventLoop* startLoop(); // 阻塞直到子线程把 loop 建好，返回它的地址，调用方拿到就能立刻用

private:
    void threadFunc();
    
    EventLoop* m_loop;
    bool m_exiting;
    Thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_cond;
    ThreadInitCallBack m_callback;
};
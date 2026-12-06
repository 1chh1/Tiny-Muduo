#include "EventLoopThread.h"
#include "EventLoop.h"

EventLoopThread::EventLoopThread(const ThreadInitCallBack& cb, const std::string& name):m_loop(nullptr), 
                                                                                        m_exiting(false), 
                                                                                        m_thread(std::bind(&EventLoopThread::threadFunc, this), name), // 注意，这里只是把函数绑定好存进 Thread ，并没有创建线程，真正的 std::thread 要等 startLoop() 里调 m_thread.start() 才诞生
                                                                                        m_callback(cb) {}

EventLoopThread::~EventLoopThread()
{
    m_exiting = true;
    if(m_loop != nullptr)
    {
        m_loop->quit(); // 让子线程的 loop.loop() 结束
        m_thread.join(); // 等子线程真正退出
    }
}

EventLoop* EventLoopThread::startLoop()
{
    m_thread.start(); // 启动底层的新线程

    EventLoop* loop = nullptr;
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        while(m_loop == nullptr)
        {
            m_cond.wait(lock);
        }
        loop = m_loop;
    }
    return loop;
}

// 下面这个方法是在单独的新线程里面运行的
void EventLoopThread::threadFunc()
{
    EventLoop loop; // 创建一个独立的 EventLoop ，和上面的线程是一一对应的，one loop per thread

    if(m_callback)
    {
        m_callback(&loop);
    }

    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_loop = &loop;
        m_cond.notify_one();
    }

    loop.loop();
    std::unique_lock<std::mutex> lock(m_mutex);
    m_loop = nullptr;
}
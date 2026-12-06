#include "Thread.h"
#include "CurrentThread.h"
#include <semaphore.h>
#include <cstdio>

std::atomic_int32_t Thread::m_numCreated{0};

Thread::Thread(ThreadFunc func, const std::string& name):m_started(false), 
                                                         m_joined(false), 
                                                         m_tid(0), 
                                                         m_func(std::move(func)), 
                                                         m_name(name)
{
    setDefaultName();
}

Thread::~Thread()
{
    if(m_started && !m_joined)
    {
        m_thread->join(); // 必须 join 不能 detach ，m_func 是成员变量，子线程执行的是 this->m_func() ，detach 之后 Thread 对象先析构，子线程还在读成员会导致 use-after-free
    }
}

void Thread::start() // 一个 Thread 对象，记录的就是一个新线程的详细信息
{
    m_started = true;
    sem_t sem;
    sem_init(&sem, false, 0); // 第二个参数 0 表示线程间共享，初值 0
    // 开启线程
    m_thread = std::make_shared<std::thread>([&](){
        // 获取线程的 tid 值
        m_tid = CurrentThread::tid(); // 只能由子线程自己取

        sem_post(&sem); // 通知父线程 tid 已经写好了

        // 开启一个新线程，专门执行该线程函数
        m_func();
    });

    // 这里必须等待获取上面新创建的线程的 tid 值
    sem_wait(&sem);
}

void Thread::join()
{
    m_joined = true;
    m_thread->join();
}

void Thread::setDefaultName()
{
    int num = ++m_numCreated;
    if(m_name.empty())
    {
        char buf[32] = {0};
        snprintf(buf, sizeof(buf), "Thread%d", num);
        m_name = buf;
    }
}

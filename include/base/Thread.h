#pragma once

#include "noncopyable.h"
#include <functional>
#include <thread>
#include <memory>
#include <unistd.h>
#include <string>
#include <atomic>

// 线程类
class Thread : noncopyable{
public:
    using ThreadFunc = std::function<void()>;

    explicit Thread(ThreadFunc, const std::string& name = std::string());
    ~Thread();

    void start();
    void join();

    bool started() const { return m_started; }
    pid_t tid() const { return m_tid; }
    const std::string& name() const { return m_name; }
    static int numCreated() { return m_numCreated; }

private:
    void setDefaultName();

    bool m_started;
    bool m_joined;
    std::shared_ptr<std::thread> m_thread; // 用堆上的 shared_ptr 存放 std::thread，为了把"线程对象的创建"推迟到 start()
    pid_t m_tid; // 由子线程自己写入，构造时置 0
    ThreadFunc m_func;
    std::string m_name;
    static std::atomic_int32_t m_numCreated; // 多个线程可能同时创建 Thread，自增必须原子，否则会重名
};
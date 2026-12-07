#include "Logger.h"
#include "Timestamp.h"
#include <iostream>
#include <cstdio>
#include <mutex>

namespace{
    std::mutex m_mutex; // 线程安全设计，同一时刻只有一个线程能写

    const char* levelName(int level)
    {
        switch(level)
        {
            case INFO:
                return "INFO";
            case ERROR:
                return "ERROR";
            case FATAL:
                return "FATAL";
            case DEBUG:
                return "DEBUG";
            default:
                return "UNKNOWN";
        }
    }
}

// 获取日志唯一的实例对象
Logger& Logger::instance()
{
    static Logger logger; // C++11 保证函数内静态变量的初始化是线程安全的
    return logger;
}

// 写日志 [级别信息] [当前时间] [msg]
void Logger::log(int level, std::string msg)
{
    // 现在本地栈上拼出完整一行，不加锁
    char line[1024];
    snprintf(line, sizeof(line), "[%s] TIME : %s Message : %s\n", levelName(level), Timestamp::now().toString().c_str(), msg.c_str());

    // 加锁
    std::lock_guard<std::mutex> lock(m_mutex);
    std::cout << line << std::flush;
}
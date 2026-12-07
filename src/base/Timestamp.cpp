#include "Timestamp.h"
#include <sys/time.h>
#include <time.h>

Timestamp::Timestamp():m_microSecondsSinceEpoch(0) {}

Timestamp::Timestamp(int64_t microSecondsSinceEpoch):m_microSecondsSinceEpoch(microSecondsSinceEpoch) {}

Timestamp Timestamp::now() // 获取当前时间
{
    struct timeval tv;
    ::gettimeofday(&tv, nullptr); // 第二个参数是时区，传 nullptr 表示不关心
    return Timestamp(static_cast<int64_t>((tv.tv_sec) * kMicroSecondsPerSecond + tv.tv_usec));
}

std::string Timestamp::toString() const
{
    char buf[128] = {0};
    time_t seconds = static_cast<time_t>(m_microSecondsSinceEpoch / kMicroSecondsPerSecond);
    struct tm tm_buf; // 自己提供缓冲区，走栈，天然线程安全
    tm* tm_time = ::localtime_r(&seconds, &tm_buf);
    snprintf(buf, 128, "%4d/%02d/%02d %02d:%02d:%02d",
        tm_time->tm_year + 1900,
        tm_time->tm_mon + 1,
        tm_time->tm_mday,
        tm_time->tm_hour,
        tm_time->tm_min,
        tm_time->tm_sec);
    return buf;
}
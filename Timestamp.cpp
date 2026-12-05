#include "Timestamp.h"
#include <sys/time.h>
#include <time.h>

namespace{
    const int64_t kMicroSecondsPerSecond = 1000 * 1000;
}

Timestamp::Timestamp():m_microSecondsSinceEpoch(0) {}

Timestamp::Timestamp(int64_t microSecondsSinceEpoch):m_microSecondsSinceEpoch(microSecondsSinceEpoch) {}

Timestamp Timestamp::now() // 获取当前时间
{
    struct timeval tv;
    ::gettimeofday(&tv, nullptr);
    return Timestamp(static_cast<int64_t>((tv.tv_sec) * kMicroSecondsPerSecond + tv.tv_usec));
}

std::string Timestamp::toString() const
{
    char buf[128] = {0};
    time_t seconds = static_cast<time_t>(m_microSecondsSinceEpoch / kMicroSecondsPerSecond);
    tm* tm_time = localtime(&seconds);
    snprintf(buf, 128, "%4d/%02d/%02d %02d:%02d:%02d",
        tm_time->tm_year + 1900,
        tm_time->tm_mon + 1,
        tm_time->tm_mday,
        tm_time->tm_hour,
        tm_time->tm_min,
        tm_time->tm_sec);
    return buf;
}
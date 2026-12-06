#pragma once

#include <iostream>
#include <string>

// 时间类
class Timestamp{
private:
    int64_t m_microSecondsSinceEpoch; // 这是一个类的成员变量，它记录了从 1970年1月1日到现在，总共过去了多少微秒

public:
    Timestamp();
    explicit Timestamp(int64_t microSecondsSinceEpoch); // explicit 防止隐式转换

    static Timestamp now(); // 获取当前时间

    std::string toString() const; // 将时间转为可读格式，必须 const ，否则 Timestamp::now().toString() 这种"临时对象调用"编译不过

    int64_t microSecondsSinceEpoch() const { return m_microSecondsSinceEpoch; } // 暴露内部值，供定时器做整数算术

    static const int64_t kMicroSecondsPerSecond = 1000 * 1000; // 单位换算常量
};

// 比较两个时间点的先后
inline bool operator<(Timestamp lhs, Timestamp rhs)
{
    return lhs.microSecondsSinceEpoch() < rhs.microSecondsSinceEpoch();
}

// 判断两个时间点是否相同
inline bool operator==(Timestamp lhs, Timestamp rhs)
{
    return lhs.microSecondsSinceEpoch() == rhs.microSecondsSinceEpoch();
}

// 计算某个时间点再过 seconds 秒后的时间
inline Timestamp addTime(Timestamp timestamp, double seconds)
{
    // 把秒转换为微妙
    int64_t delta = static_cast<int64_t>(seconds * Timestamp::kMicroSecondsPerSecond);

    return Timestamp(timestamp.microSecondsSinceEpoch() + delta);
}
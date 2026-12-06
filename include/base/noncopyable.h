#pragma once

// noncopyable 被继承以后，派生类对象可以正常的构造和析构，但无法进行拷贝构造和赋值
// 网络库里凡是"持有 fd / 线程 / 独占资源"的类都应该继承它
class noncopyable{
public:
    noncopyable(const noncopyable&) = delete; // = delete 是编译期拦截，有人拷贝时直接编译报错，而不是等到运行时才断言失败
    void operator=(const noncopyable&) = delete;
    
protected: // 构造/析构放 protected，外部无法直接定义 noncopyable 对象，它只能作为基类被继承，同时派生类仍能正常构造、析构
    noncopyable() = default;
    ~noncopyable() = default;
}; // 空基类会被编译器 EBO 优化掉，sizeof 不会因为继承它而变大
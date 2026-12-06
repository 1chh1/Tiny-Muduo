#pragma once

namespace CurrentThread{
    extern __thread int t_cachetid; // __thread 让每个线程各有一份副本，读写天然无锁

    void cachetid(); // 真正去系统调用拿 tid，只在第一次调用 tid() 时执行

    inline int tid()
    {
        if(__builtin_expect(t_cachetid == 0, 0)) // __builtin_expect 告诉编译器这条分支几乎不走，省掉一次系统调用
        {
            cachetid();
        }
        return t_cachetid;
    }
}
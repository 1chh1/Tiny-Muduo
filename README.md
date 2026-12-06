# Tiny-Muduo

一个手写的 C++11 网络库，实现 **主从 Reactor + one loop per thread**，
参考陈硕《Linux 多线程服务器编程》中的 muduo，去 boost、纯标准库实现。

## 特性

- **epoll 事件驱动**（水平触发 LT），`data.ptr` 直接回指 Channel，事件分发零查找
- **主从 Reactor**：main loop 只负责 `accept`，N 个 sub loop 各自一个 epoll 负责读写
- **跨线程任务投递**：`runInLoop` / `queueInLoop` + `eventfd` 唤醒
- **每连接读写缓冲**：`readv` 两段式读取，写不完自动进缓冲并注册 `EPOLLOUT`
- **背压保护**：输出缓冲高水位回调，防止慢客户端拖垮内存
- **生命周期安全**：`shared_ptr` + `weak_ptr`（tie）守卫，回调期间对象不被销毁
- **定时器**：基于 `timerfd`，支持 `runAt` / `runAfter` / `runEvery` / `cancel`

## 环境要求

| 依赖 | 版本 | 说明 |
|---|---|---|
| 操作系统 | Linux | 依赖 `epoll` / `eventfd` / `timerfd` |
| 编译器 | g++ 7+ | C++11 |
| CMake | 3.15+ | |
| pthread | - | 由 glibc 提供 |

## 编译

```bash
git clone <你的仓库地址>
cd Tiny-Muduo

mkdir -p build && cd build
cmake ..
make -j4
```

产物：`lib/libtinymuduo.so`

## 写一个自己的服务器

先看示例：[`exam/tinymuduo_server.cpp`](exam/tinymuduo_server.cpp)（回声服务器，约 70 行）。

编译命令（在仓库根目录执行）：

```bash
g++ -std=c++11 exam/tinymuduo_server.cpp \
    -o exam/tinymuduo_server \
    -Iinclude/base -Iinclude/net \
    -Llib -ltinymuduo -pthread \
    -Wl,-rpath,'$ORIGIN/../lib'
```

**三个要点：**

1. **两个 `-I`**：头文件按 `base/` 和 `net/` 分层存放，但 include 语句仍是不带路径的
   （`#include "TcpServer.h"`），所以两个目录都要加。
   如果你把 include 改成 `#include "net/TcpServer.h"`，只需 `-Iinclude`。
2. **`-Llib -ltinymuduo`**：链接时找库。
3. **`-Wl,-rpath,'$ORIGIN/../lib'`**：运行时找库。
   不加的话运行会报 `cannot open shared object file`，需要改成：
   `LD_LIBRARY_PATH=lib ./exam/tinymuduo_server`

## 运行

```bash
./exam/tinymuduo_server 6000
```

另开一个终端：

```bash
printf 'hello tinymuduo\n' | nc -q 1 127.0.0.1 6000
```

期望输出：

```
[+] 127.0.0.1:53210 -> 127.0.0.1:6000  name=EchoServer-0.0.0.0:6000#1
[recv] 16 字节 @ 2026/12/06 15:00:00 : hello tinymuduo
[-] 127.0.0.1:53210  name=EchoServer-0.0.0.0:6000#1
```

## 最小使用示例

```cpp
#include "TcpServer.h"
#include "EventLoop.h"
#include "InetAddress.h"

int main()
{
    EventLoop loop;
    InetAddress addr(6000, "0.0.0.0");
    TcpServer server(&loop, addr, "Echo");

    server.setMessageCallBack([](const TcpConnectionPtr& conn, Buffer* buf, Timestamp) {
        conn->send(buf->retrieveAllAsString());   // 原样回发
    });

    server.setThreadNum(2);   // 0 = 单线程（方便调试）
    server.start();
    loop.loop();
}
```

## 目录结构

```
Tiny-Muduo/
├── include/
│   ├── base/        时间、日志、线程等与网络无关的设施
│   └── net/         事件循环、连接、缓冲、定时器
├── src/
│   ├── base/
│   └── net/
├── exam/            使用示例（回声服务器）
└── CMakeLists.txt
```

## 已知限制

- 仅支持 Linux（用了 `epoll` / `eventfd` / `timerfd`）
- 仅水平触发（LT），未实现 ET
- 业务回调运行在 IO 线程，**回调里不要阻塞**（sleep / 同步查库）
- 没有内置 worker 线程池，计算密集的业务需要自己另开线程

## License

MIT
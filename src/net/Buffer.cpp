#include "Buffer.h"
#include <algorithm>
#include <errno.h>
#include <sys/uio.h>
#include <unistd.h>

void Buffer::retrieve(size_t len)
{
    if(len < readableBytes())
    {
        m_readindex += len;
    }
    else // len 超过可读长度时直接全部清空，防止调用方传错导致越界
    {
        retrieveAll();
    }
}

void Buffer::retrieveAll()
{
    m_readindex = kCheapPrepend;
    m_writeindex = kCheapPrepend;
}

std::string Buffer::retrieveAsString(size_t len)
{
    len = std::min(len, readableBytes()); // 防御，调用方传超了也不会读到缓冲区外面
    std::string res(peek(), len);
    retrieve(len); // 上一句把缓冲区中可读的数据读取出来，这一句是对缓冲区进行复位操作
    return res;
}

void Buffer::ensureWriteableBytes(size_t len)
{
    if(writeableBytes() < len)
    {
        makeSpace(len); // 扩容函数
    }
}

void Buffer::makeSpace(size_t len)
{
    // 判断，尾部空位 + 头部可回收空间，够不够放下 len
    // 够，把可读数据搬到开头
    // 不够，扩容
    if(writeableBytes() + prependableBytes() - kCheapPrepend < len)
    {
        m_buf.resize(m_writeindex + len);
    }
    else
    {
        size_t readable = readableBytes();
        std::copy(begin() + m_readindex, begin() + m_writeindex, begin() + kCheapPrepend);
        m_readindex = kCheapPrepend;
        m_writeindex = m_readindex + readable;
    }
}

void Buffer::append(const char* data, size_t len)
{
    ensureWriteableBytes(len);
    std::copy(data, data + len, beginWrite());
    m_writeindex += len;
}

ssize_t Buffer::readfd(int fd, int* savederrno)
{
    char extrabuf[65536]; // 64K
    // iovec 是"分散/聚集 IO"的描述符，readv 可以一次把数据写进多块不连续的内存
    struct iovec vec[2];
    const size_t writeable = writeableBytes();
    vec[0].iov_base = begin() + m_writeindex;
    vec[0].iov_len = writeable;
    vec[1].iov_base = extrabuf;
    vec[1].iov_len = sizeof(extrabuf);

    const int iovcnt = (writeable < sizeof(extrabuf)) ? 2 : 1;
    ssize_t n = ::readv(fd, vec, iovcnt);
    if(n < 0)
    {
        *savederrno = errno;
    }
    else if(n <= writeable)
    {
        m_writeindex += n;
    }
    else
    {
        m_writeindex = m_buf.size();
        append(extrabuf, n - writeable);
    }

    return n;
}

ssize_t Buffer::writefd(int fd, int* savederrno)
{
    ssize_t n = ::write(fd, peek(), readableBytes());
    if(n < 0)
    {
        *savederrno = errno;
    }
    return n;
}
# Week 12：综合实战结业（可观测的异步 KV Server）

> **来自老工程师的嘱托**：
> 这是漫长旅途的最后一周，也是你采摘胜利果实的时候。
> 很多人的简历上写的都是“基于 C++ 实现了增删改查”、“做了一个图书管理系统”。这对于高级岗位来说，太单薄了。
> 
> 今天，我们要把前十一周写的所有高难度底层组件全部拼装起来，打造一个类似于微型 Redis 的系统：**异步内存键值存储引擎（Asynchronous Key-Value Server）**。
> 
> 它必须具备以下**企业级亮点**：
> 1. **全异步网络驱动**：基于 Week 09 的 Asio，支持极高并发。
> 2. **独立计算线程池**：基于 Week 05 的 ThreadPool，解析和存储逻辑绝不阻塞网络。
> 3. **高并发数据结构**：基于 Week 06 的分段锁（StripedMap）思想，保证多线程下 KV 存取的极高吞吐。
> 4. **熔断与背压**：基于 Week 10 的水位控制，在极端压测下保护服务器不死。
> 5. **可观测性面板**：系统定期打印自己的 QPS、队列堆积量等健康指标。
> 
> 做完这个项目，你对 C++ 的理解将彻底脱胎换骨。

---

## Day 1: 系统集成与协议设计

### 🎯 知识点深度剖析：定好规矩再干活

网络通信必须要有协议。为了简单起见，我们不手写复杂的二进制协议（像 Protobuf 或 flatbuffers），我们使用类似 Redis 的**纯文本换行符协议**。
客户端发送：
- `SET key value\n` (设置键值)
- `GET key\n` (获取值)
- `DEL key\n` (删除键)

服务端回应：
- `OK\n`
- `VALUE value\n`
- `NOT_FOUND\n`
- `ERROR msg\n`

**极其重要的细节**：TCP 是面向流的协议，存在**粘包**和**半包**问题。客户端发了一个 `GET a\n`，服务器可能先收到 `GE`，再收到 `T a\n`。所以我们不能用 `async_read_some` 瞎读了，Asio 提供了专门解决这个问题的神器：**`asio::async_read_until`**。它会一直帮你缓存数据，直到读到那个 `\n` 才触发你的回调！

### 💻 详细编码实操指南

**任务 1：准备骨架与基础协议**
创建一个全新的最终工程目录 `week12/`。把之前的 `ThreadPool.h` 拷贝过来。
新建 `week12/KVServer.h` 骨架：
（今天我们先把网络壳子搭好，并引入 `async_read_until`）

```cpp
#pragma once
#include <iostream>
#include <string>
#include <memory>
#include <asio.hpp>
#include <spdlog/spdlog.h>
#include "ThreadPool.h"

using asio::ip::tcp;

class KVConnection : public std::enable_shared_from_this<KVConnection> {
public:
    KVConnection(tcp::socket socket, ThreadPool& pool)
        : socket_(std::move(socket)), pool_(pool) {}

    void Start() { DoReadUntilNewline(); }

private:
    void DoReadUntilNewline() {
        auto self(shared_from_this());
        // 神器：读取直到遇到 \n
        asio::async_read_until(socket_, buffer_, '\n',
            [this, self](std::error_code ec, std::size_t length) {
                if (!ec) {
                    // 把直到 \n 的这行数据提取出来
                    std::istream is(&buffer_);
                    std::string line;
                    std::getline(is, line); 
                    // 处理 Windows 的 \r
                    if (!line.empty() && line.back() == '\r') line.pop_back();

                    // 交给线程池处理！
                    pool_.enqueue([this, self, line]() {
                        ProcessCommand(line);
                    });
                    
                    // 继续挂钩子等下一行
                    DoReadUntilNewline();
                } else if (ec != asio::error::eof) {
                    spdlog::error("读取错误: {}", ec.message());
                }
            });
    }

    void ProcessCommand(const std::string& cmd) {
        // TODO: 明天实现真正的 KV 解析和存储
        std::string response = "ECHO: " + cmd + "\n";
        
        auto self(shared_from_this());
        asio::post(socket_.get_executor(), [this, self, response]() {
            DoWrite(response);
        });
    }

    void DoWrite(const std::string& msg) {
        auto msg_ptr = std::make_shared<std::string>(msg);
        auto self(shared_from_this());
        asio::async_write(socket_, asio::buffer(*msg_ptr),
            [this, self, msg_ptr](std::error_code ec, std::size_t) {});
    }

    tcp::socket socket_;
    ThreadPool& pool_;
    asio::streambuf buffer_; // async_read_until 必须使用动态扩容的 streambuf
};
```
*(注意补充 Server 类的 Accept 逻辑，与 Week 09 类似。)*

---

## Day 2: 业务逻辑与高并发存储引擎

### 🎯 知识点深度剖析：造一个“防弹”的字典

如果在线程池里，所有的线程都用同一把大锁去修改一个 `std::unordered_map`，这个系统的瓶颈立刻就会从网络层转移到锁竞争上。
我们要使用 Week 06 学到的**分段锁（StripedMap）**来作为底层存储引擎。

### 💻 详细编码实操指南

**任务 1：把 StripedMap 引入并升级**
新建（或复制修改）`week12/StripedMap.h`。确保它提供了以下线程安全的接口：
- `void Set(const string& k, const string& v)`
- `bool Get(const string& k, string& v)`
- `bool Delete(const string& k)`

**任务 2：解析纯文本协议并操作存储**
回到 `KVServer.h` 的 `ProcessCommand` 中。我们需要把命令按空格拆分（`SET key value`）：
```cpp
    // 假设在 KVConnection 构造时，把全局的 StripedMap 引用也传进来了
    // StripedMap<std::string, std::string>& store_;

    void ProcessCommand(const std::string& cmd) {
        std::string response;
        
        // 极简的字符串拆分
        size_t first_space = cmd.find(' ');
        std::string action = cmd.substr(0, first_space);
        
        if (action == "GET" && first_space != std::string::npos) {
            std::string key = cmd.substr(first_space + 1);
            std::string val;
            if (store_.Get(key, val)) {
                response = "VALUE " + val + "\n";
            } else {
                response = "NOT_FOUND\n";
            }
        } 
        else if (action == "SET" && first_space != std::string::npos) {
            size_t second_space = cmd.find(' ', first_space + 1);
            if (second_space != std::string::npos) {
                std::string key = cmd.substr(first_space + 1, second_space - first_space - 1);
                std::string val = cmd.substr(second_space + 1);
                store_.Put(key, val);
                response = "OK\n";
            } else {
                response = "ERROR Invalid SET format\n";
            }
        }
        else {
            response = "ERROR Unknown command\n";
        }
        
        // 安全打回 IO 线程
        auto self(shared_from_this());
        asio::post(socket_.get_executor(), [this, self, response]() {
            DoWrite(response);
        });
    }
```
用 telnet 连上去测一下 `SET` 和 `GET`。一个微型的高并发数据库诞生了！

---

## Day 3: 可观测性看板 (Metrics)

### 🎯 知识点深度剖析：能把脉的系统才是好系统

系统在黑盒里狂跑，我们心里没底。我们需要一个定时的探针，每隔 5 秒向控制台打印一次当前服务器的“体检报告”：
- 目前累计处理了多少个请求？
- 目前的 QPS（每秒请求数）是多少？
- 线程池的队列里压了多少个任务还没处理？

这在工业界叫做 Metrics 采集。

### 💻 详细编码实操指南

**任务 1：增加全局计数器与定时打印**
在 `KVServer` 类中：
```cpp
    // 增加原子计数器
    std::atomic<long long> total_requests_{0};
    long long last_requests_{0};
    
    // 在 Server 类里挂一个专用的定时器
    asio::steady_timer metrics_timer_;

    // 在构造函数里启动定时器
    KVServer(...) : metrics_timer_(io_context, std::chrono::seconds(5)) {
        // ...
        PrintMetrics();
    }

    void PrintMetrics() {
        metrics_timer_.async_wait([this](std::error_code ec) {
            if (!ec) {
                long long current = total_requests_.load(std::memory_order_relaxed);
                long long qps = (current - last_requests_) / 5;
                last_requests_ = current;
                
                spdlog::info("--- [服务器体检报告] ---");
                spdlog::info("总请求数: {}", current);
                spdlog::info("当前 QPS: {} /s", qps);
                spdlog::info("线程池积压数: {}", pool_.GetPendingTaskCount());
                spdlog::info("----------------------");
                
                // 再次挂上 5 秒后的定时器
                metrics_timer_.expires_after(std::chrono::seconds(5));
                PrintMetrics();
            }
        });
    }
```
记得在 `KVConnection` 成功处理一条命令后，执行 `server_ref.total_requests_++;`（可以通过传参把引用带给 Connection）。

---

## Day 4: 极限破坏性压测与最后调优

### 🎯 知识点深度剖析：炼狱火海的洗礼

今天是这 12 周中最刺激的一天。我们要用多线程脚本对你的服务器发起狂暴的毁灭性攻击，看看它会不会崩，QPS 极限能冲到多少。

### 💻 详细编码实操指南

**任务 1：编写极致压测脚本**
新建 `week12/benchmark.py`：
```python
import socket
import threading
import time

def attack():
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.connect(('127.0.0.1', 8080))
        # 建立连接后，疯狂发送数据
        for i in range(50000):
            s.sendall(f"SET k{i} v{i}\n".encode())
            s.recv(1024) # 等待回复
            
            s.sendall(f"GET k{i}\n".encode())
            s.recv(1024)
        s.close()
    except Exception as e:
        print(e)

threads = []
# 开启 20 个攻击线程，总计 200 万次请求
for i in range(20):
    t = threading.Thread(target=attack)
    threads.append(t)
    t.start()

start = time.time()
for t in threads:
    t.join()
print(f"压测完成！总耗时 {time.time() - start:.2f} 秒")
```

**任务 2：迎战与观测**
在 CMake 中开启 `-O2` 优化（一定要关掉 Sanitizers，因为它们会极大拖慢性能导致测不准 QPS）。
启动你的 C++ Server，然后启动 Python 压测脚本。
**注视你的 C++ 终端面板！**
你将看到那份炫酷的 `[服务器体检报告]` 稳定地每 5 秒输出一次，QPS 可能会飙升到好几万甚至十万以上。线程池积压数随着请求的波动而平滑起伏，服务器丝般顺滑，毫无压力地接下了两百万次并发读写！

---

## Day 5: 毕业复盘与简历闪光点沉淀

### 🎯 写在最后的话

恭喜你！历时整整 12 周，每天 2 小时，你在下班后的无数个深夜里，亲手用 C++11 从零敲出了一个包含线程池、异步网络、高级锁和观测面板的企业级中间件。
你不再是那个面对 `Segmentation Fault` 不知所措的新人，也不是那个一写多线程就害怕死锁的菜鸟。你掌握了 CMake、Sanitizers、perf、GTest，你理解了 Asio 的事件循环，你懂得了内存模型的奥秘。

### 💻 详细编码实操指南

**最后一次任务：把这些黄金经验写进简历**
不要只写：“用 C++ 写了一个 KV 服务器”。
**请这样写在你的简历项目经历中：**

> **项目名称：基于现代 C++ 的高性能异步 KV 存储系统**
> - **架构设计**：采用 Reactor + Worker Thread Pool 架构，利用 Boost.Asio (`io_context`) 处理底层网络事件，彻底解耦网络 IO 与业务计算。
> - **并发编程**：手写无锁 / `condition_variable` 驱动的带有**背压（Backpressure）机制**的阻塞队列，有效防范突发流量引发的 OOM。深入运用 `std::unique_ptr` 与 `std::shared_ptr` / `weak_ptr` 解决异步回调环境下的悬垂引用与对象生命周期灾难。
> - **性能优化**：针对全局锁引发的竞争瓶颈，设计并实现了**分段锁（Striped Lock）**哈希表；利用 `perf` 抓取火焰图（FlameGraph），使用 `alignas` 消除 CPU 伪共享（False Sharing），应用右值移动语义（`std::move`）消除深拷贝，使单机 QPS 达到 10 万+。
> - **工程化**：基于 CMake 搭建构建系统，引入 GoogleTest 进行多线程极限正确性验证，集成 AddressSanitizer (ASan) 与 ThreadSanitizer (TSan) 保证零内存泄漏与零数据竞争；集成 spdlog 实现低延迟连接上下文追踪与系统 Metrics 定时巡检。

**提交你最终的毕业代码：**
```bash
git add .
git commit -m "Week 12: 12周特训圆满结业！全异步高性能观测 KV Server 交付！"
```

带着这份代码和简历，去拿下你心仪的高级 C++ 岗位吧。江湖路远，老兵祝你前程似锦！

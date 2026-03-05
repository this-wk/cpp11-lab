# Week 10：并发与网络的终极融合（架构分离与背压）

> **来自老工程师的嘱托**：
> 这周是你进阶架构师的必经之路。前九周，我们分别造了两台极其精密的发动机：
> 一台是**多线程计算引擎（ThreadPool）**（负责吃 CPU）；
> 一台是**异步网络 IO 引擎（Asio Server）**（负责吞吐网卡数据）。
> 
> 现在我们要把它们拼装成一辆跑车。
> 最经典的工业级架构（也是 Nginx, Redis 6.0+, Node.js 的核心思想）：**Reactor + Worker Pool 模式**。
> `io_context`（单线程或极少线程）只负责极其轻量级的接客和搬运数据。一旦网络包收齐了，绝对不能在 IO 线程里去解码、查数据库或者做复杂运算！必须立刻把它打包成一个 Task，一脚踢进 `ThreadPool` 去处理。
> IO 线程瞬间解脱，去接待下一个客人。
> 
> 但跨线程交互有一个致命的坑：业务线程算完结果后，**绝对不能**直接在业务线程里调用 `socket.async_write`！因为 Asio 的 socket 不是线程安全的！
> 
> 这周，我们将解决多线程与 Asio 交互的安全问题，并且引入高可用服务器的终极护甲：**网络层背压控制**。

---

## Day 1: Asio 的多线程模型与 strand 机制探索

### 🎯 知识点深度剖析：为什么 Socket 不能并发读写？

很多初学者觉得：“既然我有多个线程，那我把同一个 `io_context` 交给 4 个线程去 `run()`，不就变成了多线程网络服务器了吗？”
是的，Asio 确实支持把 `io_context.run()` 放到多个线程里跑（这叫内部多线程模型）。

但这就引发了深渊级的灾难：如果一个连接（Socket A）同时来了两个包，Asio 会把这两个回调函数分别丢给两个不同的线程去执行。如果你在回调里修改了 `Connection` 对象的内部状态（比如解析缓冲区），立刻发生**数据竞争（Data Race）**，瞬间崩溃。

为了解决这个问题，Asio 发明了 **`strand`**。它就像是附着在回调函数上的一个“排队令牌”。只要被同一个 `strand` 包装过的回调，Asio 会在底层做调度，保证它们**绝对不会在同一时刻在两个线程里被并行执行**。

#### 📚 老兵推荐阅读（理论补强）
1. **Boost.Asio 官方指南**: [Strands: Use Threads Without Explicit Locking](https://www.boost.org/doc/libs/1_82_0/doc/html/boost_asio/overview/core/strands.html)。理解为什么在多线程 run 的架构下，strand 取代了 mutex。

### 💻 详细编码实操指南

*(注：在我们的架构中，为了极致的清晰可控，我们不采用 `io_context` 内部多线程，而是采用 `单 IO 线程 + 独立 ThreadPool` 的架构。所以今天不需要写很长的代码，只要在纸上或脑子里明确这个界限即可。)*

**核心架构约定（请牢记）：**
- 我们的 `io_context` **只在主线程里 `run()`**。所以所有的网络回调（Read/Write/Accept）必定全部在主线程执行。这保证了网络层的**绝对单线程安全，不需要加任何锁！**
- 复杂的业务逻辑在 Week 05 写的 `ThreadPool` 中执行。

---

## Day 2: 架构分离——把数据踢给线程池

### 🎯 知识点深度剖析：解救被绑架的 IO 线程

回顾 Week 09 的代码，在 `DoRead` 收到数据后，我们直接调用了 `DoWrite` 回发。
假如我们收到的不是简单的 Echo 字符串，而是一个要求“计算素数”的指令，如果你在 `DoRead` 里面写个 `for` 循环算 5 秒钟。这 5 秒内，`io_context.run()` 所在的线程被卡死，服务器直接假死，所有新来的客户端连都连不上！

我们要把计算部分剥离：
收到包 -> 丢给 ThreadPool -> IO 线程立刻返回 -> 继续异步接客或读下一个包。

### 💻 详细编码实操指南

**任务 1：准备带有 ThreadPool 的新服务器**
把你 Week 05 的 `ThreadPool.h`，和 Week 09 的 `AsyncServer.h`/`Connection.h` 拷贝到一个新目录 `week10/`。

**任务 2：修改 Connection 收到数据的逻辑**
在 `Connection.h` 中，我们需要引入一个对外部 `ThreadPool` 的引用（通常在构建 Connection 时由 Server 传给它）。
```cpp
#include "ThreadPool.h"
// ...
class Connection : public std::enable_shared_from_this<Connection> {
public:
    Connection(tcp::socket socket, ThreadPool& pool) 
        : socket_(std::move(socket)), pool_(pool), conn_id_(++global_conn_id_) {}
        
    // ...
private:
    void DoRead() {
        auto self(shared_from_this());
        socket_.async_read_some(asio::buffer(buffer_),
            [this, self](std::error_code ec, std::size_t length) {
                if (!ec) {
                    spdlog::debug("[Conn-{}] 收到包，大小: {} bytes。投递给计算线程池。", conn_id_, length);
                    
                    // 把拿到的数据深拷贝出来（因为 buffer_ 下一轮读取马上要用了，不能共享）
                    std::string payload(buffer_, length);
                    
                    // 将耗时任务丢给 ThreadPool！
                    // 注意：在 Lambda 中捕获 self，保证在业务线程干活期间，连接不被销毁。
                    pool_.enqueue([this, self, payload]() {
                        ProcessBusinessLogic(payload);
                    });
                    
                    // IO 线程毫不留恋，瞬间去等待下一个包！
                    DoRead(); 
                } 
                // ... 错误处理
            });
    }

    void ProcessBusinessLogic(const std::string& payload) {
        // 【注意：这个函数现在是运行在 ThreadPool 的子线程里的！】
        spdlog::info("[Conn-{}] 业务线程开始处理复杂的计算...", conn_id_);
        
        // 模拟耗时运算
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
        std::string result = "Processed: " + payload;
        
        // 危险！明天解决：如何在子线程把结果安全地发回网络？
        // DoWrite(result); // 绝对不能在这里直接调 async_write！
    }
    
    ThreadPool& pool_;
    // ...
};
```

---

## Day 3: 异步回包与跨线程投递 (asio::post)

### 🎯 知识点深度剖析：安全跨越线程鸿沟

昨天我们在 `ProcessBusinessLogic` 停住了。
由于 `ProcessBusinessLogic` 运行在业务线程池中，如果你直接在里面调用 `socket_.async_write`，这就意味着你**在一个毫无保护的子线程里访问了被 IO 线程主导的 socket 对象**。
Asio 严禁对同一个 Socket 的非安全跨线程访问。

我们需要一种机制：**业务线程算完结果后，打个车把结果送回到 IO 线程的手里，让 IO 线程去执行发送**。
这个机制叫 **`asio::post`**。
`asio::post(io_context, task)` 的作用是：把一个任务强行塞进 `io_context` 的事件队列里。当 `io_context` 闲下来时（在它自己的那个安全线程里），就会执行你塞进来的这个任务。
这极其优雅地解决了跨线程通信的问题，彻底免去了数据加锁！

### 💻 详细编码实操指南

**任务 1：用 post 安全回包**
修改 `Connection.h`：
```cpp
    void ProcessBusinessLogic(const std::string& payload) {
        spdlog::info("[Conn-{}] 业务处理完成，准备跨线程回包。", conn_id_);
        std::string result = "Processed: " + payload;
        
        // 安全做法：把回包的指令，通过 post 打包发还给 IO 线程执行！
        // 我们需要把 result 深拷贝（按值捕获），因为这个函数马上就退出了。
        // 同时依然需要捕获 self，保证生命周期。
        auto self(shared_from_this());
        asio::post(socket_.get_executor(), [this, self, result]() {
            // 【注意：这个 Lambda 将会在 IO 线程中被安全执行！】
            DoWriteSafe(result);
        });
    }

    // 这个函数永远只在 IO 线程中被调用
    void DoWriteSafe(const std::string& result) {
        // 由于 async_write 要求数据在发送期间不能销毁，
        // 我们必须把 result 存到 Connection 类的成员变量（比如一个发送队列）中，
        // 或者使用 std::make_shared 分配在堆上。这里为了演示最安全的方式，用 shared_ptr。
        auto buf_ptr = std::make_shared<std::string>(result);
        
        auto self(shared_from_this());
        asio::async_write(socket_, asio::buffer(*buf_ptr),
            [this, self, buf_ptr](std::error_code ec, std::size_t /*length*/) {
                // buf_ptr 在这里被捕获，所以只要发送没完，这段内存就不会销毁。
                // 发送完毕后，闭包销毁，buf_ptr 计数归零，自动释放内存。
                if (!ec) {
                    spdlog::debug("[Conn-{}] 安全回包成功！", conn_id_);
                } else {
                    spdlog::error("[Conn-{}] 回包失败: {}", conn_id_, ec.message());
                }
            });
    }
```
仔细品味 `ProcessBusinessLogic` 到 `asio::post` 的这一步跨越。这是架构层面上的神来之笔。

---

## Day 4: 终极护甲——网络层背压控制 (Backpressure)

### 🎯 知识点深度剖析：当业务崩溃时，保护服务器的最后一关

你的线程池有极限。还记得我们在 Week 05 给 `ThreadPool` 配套的 `BoundedBlockingQueue` 吗？它最大只能堆积 1000 个任务。
当 10 万个黑客连接疯狂向你发包，IO 线程瞬间收到了 10 万个包，试图 `enqueue` 进线程池。
由于队列满了，`enqueue` 底层的 `Put()` 会触发 `wait` 阻塞！
这意味着什么？**一旦线程池满载，发起投递的 IO 线程将被直接卡死（阻塞）！** IO 线程一死，整个服务器所有的网络收发全面瘫痪。

在真正的工业级服务器中，我们必须实现**基于水位的背压降级策略**。
如果在投递任务时发现线程池快满了，我们要么拒绝请求并立刻给客户端返回“系统繁忙（503）”，要么让该连接**暂停读取网络包**（不再发起下一次 `async_read`），直到业务处理完。

### 💻 详细编码实操指南

**任务 1：升级 ThreadPool，提供水位接口**
在 `ThreadPool.h` 中，增加一个获取排队数量的接口：
```cpp
    // 增加在 BoundedBlockingQueue 中：
    // size_t Size() const { std::lock_guard<std::mutex> lock(mutex_); return queue_.size(); }
    
    // 在 ThreadPool 中暴露：
    size_t GetPendingTaskCount() const { return tasks_.Size(); }
    size_t GetMaxQueueSize() const { return max_queue_size_; } // 构造时记录一下
```

**任务 2：在 Connection 收到包时进行熔断判断**
修改 `Connection.h` 的 `DoRead`：
```cpp
                if (!ec) {
                    std::string payload(buffer_, length);
                    
                    // --- 熔断防御机制开始 ---
                    if (pool_.GetPendingTaskCount() >= pool_.GetMaxQueueSize() * 0.9) {
                        // 当队列满载率达到 90% 时触发熔断，保护 IO 线程不被阻塞
                        spdlog::warn("[Conn-{}] 系统严重过载！拒绝服务并丢弃数据。", conn_id_);
                        
                        auto self(shared_from_this());
                        asio::post(socket_.get_executor(), [this, self]() {
                            DoWriteSafe("HTTP/1.1 503 Service Unavailable\r\n\r\n");
                        });
                        
                        // 依然要继续 DoRead，否则就断连了，只是我们把刚刚的包扔了
                        DoRead(); 
                        return;
                    }
                    // --- 熔断防御机制结束 ---
                    
                    // 安全投递给线程池
                    pool_.enqueue([this, self, payload]() {
                        ProcessBusinessLogic(payload);
                    });
                    
                    DoRead(); 
                } 
```
这就是极其宝贵的工业级经验。只有这样，无论受到多猛烈的攻击，你的系统都能保证最低限度的可用性，而不会全面崩溃死锁。

---

## Day 5: 链路验证、压测与本周验收

### 🎯 知识点深度剖析：集大成者

回顾这周，我们完成了一条极其复杂的非阻塞生命周期链路：
`IO 线程收到数据` -> `检查水位` -> `深拷贝数据` -> `捕获 shared_from_this` -> `丢入 ThreadPool 队列` -> `业务子线程接管` -> `处理 500ms` -> `asio::post 打包结果` -> `IO 线程接管` -> `堆分配发送缓冲区` -> `async_write 发送` -> `发送完成，销毁临时内存`。

在这条链路上，数据没有发生过一次竞争（全是所有权的转移），线程没有发生过一次无谓的死等。这就是高性能 C++ 的艺术。

### 💻 详细编码实操指南

**任务 1：编写完整的 Main 函数与 CMake 配置**
新建 `week10/main.cpp`，把上面的 Server 组装起来：
```cpp
#include <iostream>
#include "AsyncServer.h"
#include "ThreadPool.h"

int main() {
    spdlog::set_level(spdlog::level::debug);
    try {
        asio::io_context io_context;
        // 核心：创建 4 个打工人的线程池，最多堆积 5000 个任务
        ThreadPool pool(4, 5000);
        
        // 启动服务器
        AsyncServer server(io_context, 8080, pool);
        
        // 主线程化身为纯粹的网络 IO 线程！
        io_context.run();
    } catch (std::exception& e) {
        spdlog::critical("Server Crash: {}", e.what());
    }
    return 0;
}
```
*(注：需要稍微修改一下 `AsyncServer` 的构造函数，把 pool 传进去并在创建 `Connection` 时塞给它。)*

在 CMake 中加入此程序，**并且开启 TSan（线程消毒剂）**！
编译并运行。

**任务 2：用 Python 脚本触发背压熔断**
拿出上周写的 Python 狂暴攻击脚本，连接目标改为 8080 端口。
你可以把 Python 脚本里的 `time.sleep` 去掉，换成一个 `while True:` 疯狂发包死循环。
观察服务器终端！
你会激动地发现，一开始所有任务都在被线程池处理（耗时 500ms），随后队列堆积迅速超过 4500（90% 水位）。
紧接着，**熔断机制触发**！屏幕上大量喷出 `[系统严重过载！拒绝服务并丢弃数据。]`。服务器坚如磐石，没有任何崩溃死锁的迹象，当你关掉脚本后，系统会在几秒钟内消化完积压任务，再次恢复平静的接客状态。

**任务 3：提交你的里程碑代码**
```bash
git add .
git commit -m "Week 10: 达成顶级网络架构：多线程 Reactor 模型融合，掌握 asio::post 跨线程安全通信与高水位背压熔断"
```

你太棒了！最难的两座大山（并发、网络架构）已被你征服。下周（Week 11），我们将回到 C++ 基础，把平常工作中最容易写丑的 STL 算法进行一波现代化清洗改造。好好休息，迎接胜利的曙光！

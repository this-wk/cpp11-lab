# Week 09：全异步 TCP Server (百万并发的基石)

> **来自老工程师的嘱托**：
> 上周我们用同步（阻塞）的方式写了一个网络服务器，它简单易懂。但是，同步服务器有一个致命缺陷：一个客户连进来，我们就得为他开一个专门的线程（Thread-per-connection）。
> 
> 如果有 1 万个客户连进来，我们就得开 1 万个线程。光是这 1 万个线程的栈内存，就能吃掉你几个 G；更别提 CPU 在这 1 万个线程之间切换时，基本上就不用干正事了，全在做无用功。这就是著名的 **C10K 问题**。
> 
> 工业界的终极解法是：**全异步网络模型**。
> 无论你有 1 万个还是 100 万个连接，我都只用极少数的几个线程（甚至只用 1 个线程！）来处理。因为绝大多数连接在绝大多数时间里都在“发呆”（等用户发数据）。我们只要在数据真正到达的那一瞬间，触发一个回调去处理就行了。
> 
> 这周，我们将把 Asio 的威力全部释放，手写一个绝不阻塞、永不悬挂的现代异步 TCP 服务器。这是所有大型 C++ 后端项目（如 Nginx、Redis 底层网络库）的核心模型。

---

## Day 1: 异步接客 (async_accept) 的循环流水线

### 🎯 知识点深度剖析：如何永不休止地接客？

在同步模式下，我们用一个死循环 `while(true) { acceptor.accept(); }` 来接客，它会把当前线程死死卡住。
在异步模式下，我们调用 `acceptor.async_accept()`。这个调用会**瞬间返回**。
那下一个客人怎么接？
极其精妙的设计：**在接客完成的回调函数里，再次调用 `async_accept`！** 这样就形成了一个自我驱动的永动机。

### 💻 详细编码实操指南

**任务 1：搭建异步 Server 骨架**
新建 `week09/AsyncServer.h`：
```cpp
#pragma once
#include <iostream>
#include <asio.hpp>
#include <memory>

using asio::ip::tcp;

class AsyncServer {
public:
    AsyncServer(asio::io_context& io_context, short port)
        : io_context_(io_context),
          acceptor_(io_context, tcp::endpoint(tcp::v4(), port)) 
    {
        std::cout << "[Server] 启动在端口 " << port << "，准备接收连接...\n";
        DoAccept(); // 挂上第一个钩子
    }

private:
    void DoAccept() {
        // 发起异步 Accept。
        // 注意：在 Asio 较新版本中，我们不需要提前创建一个 socket 传进去。
        // async_accept 会在回调的参数里直接把建好的 socket 扔给你！
        acceptor_.async_accept(
            [this](std::error_code ec, tcp::socket socket) {
                if (!ec) {
                    std::cout << "[Server] 收到新连接: " 
                              << socket.remote_endpoint().address().to_string() << "\n";
                    
                    // TODO: 明天我们在这里创建一个 Connection 对象来接管这个 socket
                } else {
                    std::cerr << "[Server Accept Error] " << ec.message() << "\n";
                }

                // 无论成功还是失败，都必须再次挂上钩子，迎接下一个客人！
                DoAccept(); 
            });
    }

    asio::io_context& io_context_;
    tcp::acceptor acceptor_;
};
```
写一个 `week09/day01.cpp` 测试它，只包含 `io_context` 的创建和 `io_context.run()`。你会发现程序挂起了，用 telnet 连一下，能看到“收到新连接”的日志，然后连接立刻断开（因为我们还没接管 socket）。

---

## Day 2: 异步读写与 Connection 生命周期的终极防御

### 🎯 知识点深度剖析：谁来给连接收尸？

我们把接到的 `socket` 交给一个新类 `Connection`。
然后 `Connection` 发起一个 `async_read` 等待客户端发数据。
**危险降临**：因为是异步的，`Connection` 对象在堆上分配后，如果主线程没人保存它的指针，它是不是立刻就被析构了？等数据来了，回调一执行，当场崩溃。

昨天（Week08 Day2）我们学过了救命绝招：`std::enable_shared_from_this`。
1. `Connection` 必须用 `std::make_shared` 在堆上创建。
2. 每次发起 `async_read` 或 `async_write` 时，必须在 Lambda 闭包里**按值捕获 `shared_from_this()`**。
3. 只要底层的操作系统还在读写数据（回调还没执行完），这个 `shared_ptr` 的拷贝就一直在，`Connection` 就绝不会死！
4. 当客户端断开连接，或者发生错误时，我们不再发起下一次读写（不再挂钩子）。此时，最后一个回调执行完毕，Lambda 被销毁，智能指针计数归零，`Connection` 被**极其优雅地自动释放（收尸）**！

### 💻 详细编码实操指南

**任务 1：手撕固若金汤的 Connection 类**
在 `AsyncServer.h` 上方，添加 `Connection` 类：
```cpp
class Connection : public std::enable_shared_from_this<Connection> {
public:
    // 将 socket 的所有权 move 进来
    explicit Connection(tcp::socket socket) : socket_(std::move(socket)) {}

    void Start() {
        DoRead();
    }

private:
    void DoRead() {
        // 核心防御：续命！
        auto self(shared_from_this());
        
        // 异步读一些数据到 buffer_ 中
        socket_.async_read_some(asio::buffer(buffer_),
            [this, self](std::error_code ec, std::size_t length) {
                if (!ec) {
                    std::cout << "[Connection] 收到 " << length << " 字节数据。\n";
                    // 读到了，原封不动地异步写回去
                    DoWrite(length);
                } else if (ec == asio::error::eof) {
                    std::cout << "[Connection] 客户端正常断开。\n";
                    // 注意：不调用 DoRead() 了，自然死亡
                }
            });
    }

    void DoWrite(std::size_t length) {
        auto self(shared_from_this());
        
        asio::async_write(socket_, asio::buffer(buffer_, length),
            [this, self](std::error_code ec, std::size_t /*length*/) {
                if (!ec) {
                    // 写完了，再次挂上读钩子，等待客户端下一次说话
                    DoRead();
                }
            });
    }

    tcp::socket socket_;
    char buffer_[1024]; // 专属于这个连接的接收缓冲区
};
```

**任务 2：对接 Server**
回到 `AsyncServer` 的 `DoAccept` 里，补全那个 TODO：
```cpp
                if (!ec) {
                    std::cout << "[Server] 收到新连接...\n";
                    // 必须用 make_shared 创建，并立刻调用 Start()
                    std::make_shared<Connection>(std::move(socket))->Start();
                }
```
再用 telnet 连上去疯狂敲字。你可以开 10 个 telnet 窗口同时连，你会发现服务器游刃有余，而整个系统**只有一个线程**！

---

## Day 3: 注入日志上下文 (连接级追踪)

### 🎯 知识点深度剖析：在茫茫人海中找到那个 Bug

在异步服务器里，因为所有连接的代码都在同一个 `io_context` 线程里交叉执行，如果用 `std::cout`，你会看到这样的日志：
```text
收到数据
发回数据
客户端断开
收到数据
```
完全不知道是谁发的数据！是谁断开了！
所以，必须为每一个 `Connection` 赋予一个**全局唯一的 ID**（通常可以用自增的原子整数），并在所有的日志里带上这个 ID。这就叫**上下文追踪（Context Tracking）**。
我们将结合 Week 05 引入的 `spdlog` 来实现这种企业级日志。

### 💻 详细编码实操指南

**任务 1：升级 Connection，接入 spdlog 和 ConnID**
在 CMake 里确保链接了 `spdlog`。
修改 `Connection` 类：
```cpp
#include <spdlog/spdlog.h>
#include <atomic>

class Connection : public std::enable_shared_from_this<Connection> {
public:
    explicit Connection(tcp::socket socket) 
        : socket_(std::move(socket)), 
          conn_id_(++global_conn_id_) 
    {
        // 缓存远端 IP，因为如果 socket 出错断开后，再去调 remote_endpoint() 会抛异常
        remote_ip_ = socket_.remote_endpoint().address().to_string();
        spdlog::info("[Conn-{}] 连接建立来自 {}", conn_id_, remote_ip_);
    }

    ~Connection() {
        spdlog::info("[Conn-{}] 对象已析构，资源完全回收。", conn_id_);
    }

    void Start() { DoRead(); }

private:
    void DoRead() {
        auto self(shared_from_this());
        socket_.async_read_some(asio::buffer(buffer_),
            [this, self](std::error_code ec, std::size_t length) {
                if (!ec) {
                    spdlog::debug("[Conn-{}] 收到包，大小: {} bytes", conn_id_, length);
                    DoWrite(length);
                } else {
                    if (ec == asio::error::eof || ec == asio::error::connection_reset) {
                        spdlog::info("[Conn-{}] 客户端断开连接。", conn_id_);
                    } else {
                        spdlog::error("[Conn-{}] 读失败: {}", conn_id_, ec.message());
                    }
                }
            });
    }
    // DoWrite 里也加上 spdlog
    // ...

    tcp::socket socket_;
    char buffer_[1024];
    int conn_id_;
    std::string remote_ip_;
    
    // 全局静态的原子自增计数器，为每个连接生成唯一 ID
    static std::atomic<int> global_conn_id_; 
};
// 在头文件末尾或 cpp 文件里初始化
// std::atomic<int> Connection::global_conn_id_{0};
```

---

## Day 4: 优雅关闭与资源清理 (Shutdown vs Close)

### 🎯 知识点深度剖析：不要暴力切断别人的网线

当服务器想要主动踢掉一个客户端，或者服务器准备停机维护时，直接 `delete` 对象或者调用 `socket.close()` 是极其野蛮的。
因为可能操作系统的发送缓冲区里还有你刚刚 `async_write` 的数据没发完！直接 close 会导致这些数据丢失。

**优雅关闭网络连接的标准做法**（TCP 半关闭机制）：
1. 告诉对方“我不会再发数据了”：调用 `socket.shutdown(tcp::socket::shutdown_send)`。
2. 此时底层的 TCP 会给对方发送一个 `FIN` 包。
3. 你的服务器继续保持接收状态（`async_read` 依然挂着）。
4. 对方收到 `FIN`，知道你完事了，对方也会关闭发送。
5. 此时你的 `async_read` 会收到一个 `asio::error::eof`！
6. 收到 EOF 后，你明白双方都清理干净了，此时再去调用 `socket.close()` 回收操作系统的文件描述符（fd）。

### 💻 详细编码实操指南

**任务 1：为 Connection 增加主动关闭接口**
```cpp
    // 供外部业务调用的主动关闭接口
    void Stop() {
        std::error_code ec;
        // 停止发送，触发 TCP 挥手
        socket_.shutdown(tcp::socket::shutdown_send, ec);
        if (ec) {
            spdlog::warn("[Conn-{}] Shutdown 失败: {}", conn_id_, ec.message());
            // 如果连 shutdown 都失败了（可能底层已经炸了），强行 close
            socket_.close(ec);
        } else {
            spdlog::info("[Conn-{}] 发起优雅关闭(FIN)...", conn_id_);
        }
    }
```
*提示：在实际工程中，如果是服务器想关机，可以遍历保存的所有 `shared_ptr<Connection>` 并调用它们的 `Stop()`。*

---

## Day 5: 压测与本周验收 (千万并发第一步)

### 🎯 知识点深度剖析：验证非阻塞 IO 的强悍

这周写出的 Echo Server，看起来代码不多，但这几十行代码蕴含了极其深厚的功力（事件循环、内存安全续命、异步读写、全家桶日志）。
只要操作系统限制（`ulimit -n` 打开文件数）允许，这个单线程的程序理论上可以轻松挂载几万甚至几十万个空闲连接。

### 💻 详细编码实操指南

**任务 1：用 Python 写一个残暴的并发客户端脚本**
因为手写几千个 telnet 不太可能，我们在 `week09` 目录下建一个 Python 压测脚本 `bomb.py`：
```python
import socket
import time
import threading

def attack(client_id):
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.connect(('127.0.0.1', 8080))
        msg = f"Hello from client {client_id}\n".encode()
        s.sendall(msg)
        data = s.recv(1024)
        # 故意不关闭连接，占用服务器资源
        time.sleep(10)
        s.close()
    except Exception as e:
        print(f"Client {client_id} error: {e}")

threads = []
# 瞬间建立 1000 个 TCP 连接！
for i in range(1000):
    t = threading.Thread(target=attack, args=(i,))
    threads.append(t)
    t.start()

for t in threads:
    t.join()
print("All attack finished.")
```

**任务 2：启动 Server 并迎击**
1. 编译你的 `day01_to_day04` 合体出的 `AsyncServer`（记得开 ASan！测试有没有内存泄漏）。
2. 启动 `./build/async_server`。
3. 另开终端，执行 `python3 bomb.py`。
4. 观察 Server 屏幕！你会看到日志像瀑布一样飞滚，1000 个连接瞬间被单线程接管并分配 ID，数据被精准回显。
5. 10秒后，客户端集中断开，你可以看到 Server 打出 1000 条析构回收日志。整个过程无任何卡顿，ASan 无任何报错！

**任务 3：提交里程碑**
```bash
git add .
git commit -m "Week 09: 攻克全异步网络模型，掌握 Connection 生命周期管理与 C10K 基石"
```

这周你完成了一个坚不可摧的网络接入层。但目前它有个缺陷：在 `DoRead` 收到数据后，如果是直接原样回发就很快；如果是进行一次长达 5 秒的数据库查询呢？因为我们是单线程 `io_context`，这 5 秒内，其他所有的客户端都无法被响应！
下周，终极融合：我们要把本周的网络层，和 Week 05 写的 `ThreadPool` 拼接在一起，实现完美的“网络 IO 线程 + 业务计算线程池”的企业级架构！周末快乐！

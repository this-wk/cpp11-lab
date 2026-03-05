# Week 08：网络编程与 Boost.Asio 基础思维模型

> **来自老工程师的嘱托**：
> 欢迎来到这 12 周计划的下半场。前七周我们把“并发计算”和“底层性能”挖了个底朝天。但一个系统不能只是自己一个人在那儿瞎算，它得和外面通信。
> 
> 讲到 C++ 的网络编程，很多人第一时间想到的是底层的 Socket API（`socket`, `bind`, `listen`, `accept`, `epoll/select`）。
> 如果你去手写裸 `epoll`，光是处理“半包/粘包”、“非阻塞读写产生的 EAGAIN”、“连接的生命周期”就能让你崩溃。
> 
> 现代 C++ 后端工程师的标准做法是：站在巨人的肩膀上。
> **Boost.Asio（Asynchronous Input/Output）** 是 C++ 工业界最权威、应用最广的异步网络库。它甚至被提议作为未来 C++ 标准库网络部分的基石。
> 
> Asio 很难学，因为它满篇都是回调、异步和难以捉摸的生命周期。但这周，我会带你直接拆解它的核心思维模型。只要你懂了它的模型，所有网络框架对你来说都是透明的。

---

## Day 1: Asio 的心脏——io_context 与事件循环

### 🎯 知识点深度剖析：是谁在帮你跑代码？

如果你理解 Node.js 的 Event Loop（事件循环），你就能秒懂 Asio。
在 Asio 里，有一个绝对的核心对象叫做 **`io_context`**（老版本叫 `io_service`）。

你可以把它想象成一个**任务分发中心**。
所有的异步操作（比如：“等待 3 秒钟”、“等待网卡收到一个数据包”），你都不会在自己的线程里死等（Block）。
你只做一件事：向 `io_context` 提交一个请求，并且附带一个**回调函数（Handler/Lambda）**，说：“老兄，等这事儿办完了，你帮我调用一下这个函数”。然后你就可以去干别的了。

当你在代码最后调用 **`io_context.run()`** 时，奇迹就开始了。
这个 `run()` 函数就是一个死循环！它会去检查有没有事件完成（通过底层的 epoll/kqueue），如果有，它就会在这个调用 `run()` 的线程里，执行你绑定的那个回调函数。
**极其重要的准则**：如果 `io_context` 发现现在没有任何待处理的异步任务了，`run()` 就会立刻返回并退出！你的程序就结束了。

#### 📚 老兵推荐阅读（理论补强）
1. **Boost.Asio 官方 Tutorial**: [Timer.1 - Using a timer synchronously](https://www.boost.org/doc/libs/1_82_0/doc/html/boost_asio/tutorial/tuttimer1.html) 以及 Timer.2。这是最纯正的官方入门。
2. **理解 Proactor 模式**：Asio 底层使用的是 Proactor 模式（系统帮你把数据读到了内存，再通知你），而 epoll 是 Reactor 模式（系统通知你可以读了，你自己去调用 read 读到内存）。

### 💻 详细编码实操指南

**任务 1：在 CMake 中引入 Asio（非 Boost 版本）**
Boost 库极其庞大，编译太慢。幸好作者把 Asio 剥离出来做成了一个只有头文件的独立库（**Standalone Asio**），完全脱离 Boost！
在 `CMakeLists.txt` 中引入：
```cmake
# 引入独立的 asio (header-only)
FetchContent_Declare(
  asio
  URL https://github.com/chriskohlhoff/asio/archive/refs/tags/asio-1-28-0.zip
)
FetchContent_MakeAvailable(asio)

# 为了让 asio 以 standalone 模式运行（不依赖 boost），需要加个宏
add_compile_definitions(ASIO_STANDALONE)
```

**任务 2：编写你的第一个 Asio 定时器程序**
新建 `week08/day01_timer.cpp`：
```cpp
#include <iostream>
#include <asio.hpp>
#include <chrono>

int main() {
    // 1. 所有的 Asio 程序都必须有一个 io_context
    asio::io_context io;

    // 2. 创建一个定时器，绑定到 io_context 上，设定 2 秒后触发
    asio::steady_timer timer(io, std::chrono::seconds(2));

    std::cout << "[主流程] 提交异步等待请求..." << std::endl;
    
    // 3. 发起异步等待 (async_wait)，并传入一个 Lambda 作为完成时的回调 (Handler)
    // 此时代码不会阻塞！它会瞬间执行过去！
    timer.async_wait([](const asio::error_code& error) {
        if (!error) {
            std::cout << "[回调函数] 2秒到了！闹钟响了！" << std::endl;
        }
    });

    std::cout << "[主流程] 准备进入 io_context.run() 事件循环死等..." << std::endl;
    
    // 4. 启动事件循环！
    // run() 会阻塞在这里，不断分发事件，直到所有注册的异步任务都执行完毕。
    io.run();

    std::cout << "[主流程] io_context.run() 退出了，程序结束。" << std::endl;
    return 0;
}
```
把 `day01_timer.cpp` 加入 CMake 编译并运行。观察那精准的 2 秒等待，体会控制权在主流程和回调函数之间的转移。

---

## Day 2: 异步回调与对象的生死时速

### 🎯 知识点深度剖析：悬挂引用的复仇

在 Week 03 讲 Lambda 的时候，我强调过 `[&]` 的致命危险。到了 Asio 这里，这个危险被放大了 100 倍。

假设你在一个类 `Session` 的成员函数里发起了一个 `async_wait`，并且你在回调 Lambda 里捕获了 `this` 指针，想要在事件完成时修改类的成员变量。
如果在这个事件完成**之前**（比如定时器还在走，或者网络包还没来），外部把这个 `Session` 对象 `delete` 了！
当事件终于完成，`io_context.run()` 欢天喜地地去执行回调函数，一访问 `this->data`，**立刻 Segmentation Fault 核心转储！**

**Asio 编程第一铁律**：只要你发起了一个异步操作，你必须、绝对、一定要保证，在回调函数被执行完之前，你所访问的对象（无论是业务对象还是缓冲区）**绝对活着**！

最标准的解法：使用我们 Week 04 学的 `std::shared_ptr`。在发起异步调用时，把 `shared_ptr` 通过值捕获 `[ptr]` 传进回调 Lambda 里。这样只要事件没执行完，Lambda 里的智能指针就能强行给对象续命，保证它不死！

### 💻 详细编码实操指南

**任务 1：用 shared_ptr 给异步对象续命**
新建 `week08/day02_lifetime.cpp`：
```cpp
#include <iostream>
#include <asio.hpp>
#include <memory>
#include <chrono>
#include <thread>

class Printer : public std::enable_shared_from_this<Printer> {
public:
    Printer(asio::io_context& io) : timer_(io) {
        std::cout << "Printer 被创建。" << std::endl;
    }
    
    ~Printer() {
        std::cout << "Printer 彻底销毁。" << std::endl;
    }

    void Start() {
        timer_.expires_after(std::chrono::seconds(2));
        
        // 极其危险的反面教材：
        // timer_.async_wait([this](const asio::error_code& e){ this->count_++; });
        
        // 救命神药：通过 shared_from_this() 获取自身的 shared_ptr，并按值捕获！
        auto self = shared_from_this();
        
        timer_.async_wait([self](const asio::error_code& error) {
            if (!error) {
                std::cout << "[异步回调执行] count = " << ++self->count_ << std::endl;
            }
        });
    }

private:
    asio::steady_timer timer_;
    int count_ = 0;
};

int main() {
    asio::io_context io;
    
    {
        // 我们在一个局部作用域里创建 Printer
        auto p = std::make_shared<Printer>(io);
        p->Start();
        std::cout << "[主流程] 离开局部作用域，p 准备销毁..." << std::endl;
    } 
    // 注意：在这里 p 虽然出了作用域，但因为它被 Lambda 捕获了，所以 Printer 并没有被销毁！

    std::cout << "[主流程] 启动 run()..." << std::endl;
    io.run(); // 事件循环开始，2秒后执行回调，回调执行完，Lambda 销毁，Printer 彻底销毁！
    
    return 0;
}
```
运行它。你可以清晰地看到析构函数是在回调执行完毕之后才被调用的。如果你把捕获 `self` 改成捕获 `this` 并在外面销毁对象，程序大概率会立刻崩溃。

---

## Day 3: TCP 基础——Acceptor 与 Socket 的初体验

### 🎯 知识点深度剖析：接客与握手

我们要正式触碰网络了。
TCP 服务器的核心模型有两个主要对象：
1. **`ip::tcp::acceptor`（迎宾员）**：它绑定在某个端口（比如 8080）上，专门负责等待客户端的连接请求。
2. **`ip::tcp::socket`（服务员）**：当有客户连进来时，`acceptor` 就会生成一个新的 `socket`，专门负责和这个客户进行一对一的读写通信。

今天我们先不用异步，用最基础的**同步（阻塞）**模型来写一个极简的 Echo（回声）服务器，感受一下 Asio 的接口之美。

### 💻 详细编码实操指南

**任务 1：编写同步 Echo 服务器**
新建 `week08/day03_sync_echo.cpp`：
```cpp
#include <iostream>
#include <asio.hpp>
#include <thread>

using asio::ip::tcp;

// 处理单个客户端的会话
void Session(tcp::socket sock) {
    try {
        std::cout << "[Session] 客户端连入: " << sock.remote_endpoint().address().to_string() << "\n";
        char data[1024];
        
        while (true) {
            asio::error_code error;
            // 阻塞式读取客户端数据
            size_t length = sock.read_some(asio::buffer(data), error);
            
            if (error == asio::error::eof) {
                std::cout << "[Session] 客户端主动断开连接。\n";
                break; // 对方关闭了连接
            } else if (error) {
                throw asio::system_error(error); // 其他错误
            }
            
            // 原封不动地发回去 (Echo)
            asio::write(sock, asio::buffer(data, length));
        }
    } catch (std::exception& e) {
        std::cerr << "[Session 异常] " << e.what() << "\n";
    }
}

int main() {
    try {
        asio::io_context io_context;
        
        // 创建 Acceptor，监听 IPv4 的 8080 端口
        tcp::acceptor acceptor(io_context, tcp::endpoint(tcp::v4(), 8080));
        std::cout << "Server listening on port 8080...\n";

        // 死循环等待客人
        while (true) {
            tcp::socket socket(io_context);
            // 阻塞在这里，直到有客户端连进来
            acceptor.accept(socket);
            
            // 为这个客户端开一个专线线程去处理 (同步模型的老套路)
            std::thread(Session, std::move(socket)).detach();
        }
    } catch (std::exception& e) {
        std::cerr << "Exception: " << e.what() << "\n";
    }
    return 0;
}
```

**任务 2：使用 Telnet 客户端测试**
编译运行你的服务器程序。
打开一个新的终端窗口（如果是 Windows 可以用 PowerShell，如果是 Linux 可以直接敲）：
输入：`telnet 127.0.0.1 8080` （如果没有 telnet，可以使用 `nc 127.0.0.1 8080`）。
连上之后，随便敲几个字符按回车。你会发现服务器把你的字符原封不动地还给了你。
恭喜，你已经打通了网络七层模型！

---

## Day 4: 缓冲区与内存管理（asio::buffer）

### 🎯 知识点深度剖析：网络读写不需要多余的拷贝

在 C 语言写 Socket 的时候，你调用 `read(fd, buf, size)`，传的是一个裸指针和大小。
在 Asio 里，网络读写接口（如 `read_some`, `async_read`, `async_write`）统统不接受裸指针或容器，它们只接受一个神奇的东西：**`asio::buffer`**。

`asio::buffer` 本质上是一个**极其轻量级的“适配器（Adapter）”**。
无论你是有一个 `char array[1024]`，还是有一个 `std::vector<char>`，还是有一个 `std::string`，你都可以把它用 `asio::buffer()` 包裹起来。
它内部仅仅保存了**指向你数据的指针和数据长度**，它**绝对不会拷贝你的数据**！

这给 C++ 程序员带来了极大的自由和危险：
**既然 `asio::buffer` 不拷贝数据，如果在使用它进行异步收发（`async_write`）的期间，你底层的 `std::string` 被销毁了或者被改变了，灾难就会发生！**

#### 📚 老兵推荐阅读（理论补强）
1. **Boost.Asio 官方文档**: [Buffers](https://www.boost.org/doc/libs/1_82_0/doc/html/boost_asio/overview/core/buffers.html)。理解 Scatter-Gather（分散-聚集）I/O。

### 💻 详细编码实操指南

**任务 1：体验 asio::buffer 的包裹魔法**
新建 `week08/day04_buffer.cpp`：
```cpp
#include <iostream>
#include <asio.hpp>
#include <string>
#include <vector>

void PrintBufferInfo(const asio::const_buffer& buf) {
    // data() 拿到裸指针，size() 拿到长度
    std::cout << "Buffer size: " << buf.size() << " bytes\n";
    std::cout << "Content: ";
    std::cout.write(static_cast<const char*>(buf.data()), buf.size());
    std::cout << "\n-------------------\n";
}

int main() {
    // 形式 1：包裹原生数组
    char raw_buf[] = "Hello Raw Array";
    PrintBufferInfo(asio::buffer(raw_buf));

    // 形式 2：包裹 std::string (用于发送)
    std::string str_buf = "Hello std::string";
    PrintBufferInfo(asio::buffer(str_buf));

    // 形式 3：包裹 std::vector (推荐的二进制数据接收容器)
    std::vector<char> vec_buf{'H', 'e', 'l', 'l', 'o', ' ', 'V', 'e', 'c'};
    PrintBufferInfo(asio::buffer(vec_buf));

    return 0;
}
```
这代码没有网络连接，只是让你理解 `buffer` 这个核心组件的用法，它是明天我们要写异步网络服务器的地基。

---

## Day 5: 模型总结与本周验收

### 🎯 知识点深度剖析：事件循环与异步机制的大一统

这周我们接触了 Asio 的基石。今天我们不写新代码，而是要把前四天的思维模型融会贯通。
如果说过去我们写多线程，是“你主动去干活”；
在 Asio 的世界里，就是“你把事情托付给 io_context，然后等它来叫你（好莱坞原则：Don't call us, we'll call you）”。

在真实的异步服务器中：
你的 `main` 函数里只会有一个 `io_context`。
你会挂上一个 `acceptor.async_accept`（等着接客）。
然后你会毫不犹豫地调用 `io_context.run()` 陷入沉睡。
当客人来了，`acceptor` 的回调被触发，你在回调里创建一个包含着 `shared_ptr` 的 `Connection` 对象，给它分配一个 `std::vector` 的 buffer，然后立刻在这个对象里发起 `async_read` 听客人说话，同时 `acceptor` 继续挂上下一次 `async_accept`。
整个服务器就像一台极高效率的流水线，所有事件都是由底层的 `epoll` 触发，没有一丝一毫因为“死等数据”而导致的资源浪费。

### 💻 详细编码实操指南

**任务 1：复盘绘图**
在你的 `week08.md` 笔记中，用文字或者简单的流程图，画出一个包含 1 个 `io_context` 和 1 个 `async_wait` 定时器的程序，它从启动、注册回调、休眠等待、到被操作系统唤醒执行回调的全生命周期过程。

**任务 2：整理代码并提交**
确保本周使用独立版 Asio 的代码全部在 CMake 中编译通过。
```bash
git add .
git commit -m "Week 08: 跨过门槛，掌握现代网络库 Boost.Asio 的 io_context、事件循环与缓冲区模型"
```

下周，是最最激动人心的一周。我们要把本周学的 Asio 模型大爆发，手写一个全异步的、带日志的、支持千万级并发连接的 TCP Echo Server！这是你简历上最有分量的作品底座。周末愉快！

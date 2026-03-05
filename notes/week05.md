# Week 05：工业级线程池手写实战（ThreadPool）

> **来自老工程师的嘱托**：
> 欢迎来到第五周。前四周我们把砖块（锁、条件变量、队列、智能指针、future）都烧好了，现在我们要开始盖大厦了。
> 
> 在任何一个高并发的后端服务（如 Web 服务器、游戏服务器）中，**线程池（ThreadPool）**都是绝对的心脏。
> 如果每来一个请求就 `std::thread t(...)` 新建一个线程，用完就销毁，频繁的系统调用和上下文切换会把 CPU 的算力全部浪费在“启动/销毁”上。
> 线程池的哲学是：提前养一批“打工人（Worker Threads）”，让它们排排坐；外面一旦有任务，就扔进“任务队列”；打工人从队列里抢任务干，干完继续等下一个。
> 
> 这周，我们将手把手写出一个带有背压控制、支持任意函数签名、能返回 future 结果的现代 C++ 线程池。这也是大厂最硬核的面试题之一。

---

## Day 1: 线程池的核心数据结构设计

### 🎯 知识点深度剖析：线程池里到底装了什么？

一个标准的现代线程池，内部结构极其清爽，主要就三样东西：
1. **打工人集合**：一个 `std::vector<std::thread>`，存放真正干活的系统线程。
2. **任务队列**：一个线程安全的阻塞队列，也就是我们在 Week 02 手写的 `BoundedBlockingQueue`。
3. **状态开关**：一个 `std::atomic<bool>` 或者被锁保护的 `bool`，用来标记“线程池是否正在关闭”，如果是，就不能再往里塞新任务了。

**难点在于任务队列的类型。**
业务丢进来的任务可能是 `void()`，可能是 `int(int, int)`。为了把它们统一塞进一个队列，我们必须用到 Week 03 Day 4 学过的**类型擦除**：把所有的任务统统包装成 `std::function<void()>` 丢进队列里。打工人拿出来的时候，直接 `task()` 执行即可。

#### 📚 老兵推荐阅读（理论补强）
1. **《C++ Concurrency in Action》 Chapter 8.1**: *A basic thread pool*. 看看大师是如何一步步构建线程池的。

### 💻 详细编码实操指南

**任务 1：搭建 ThreadPool 的骨架**
把你 Week 02 写的 `BoundedBlockingQueue.h` 拷贝到本周目录。
新建 `week05/ThreadPool.h`：
```cpp
#pragma once
#include <vector>
#include <thread>
#include <functional>
#include <atomic>
#include <iostream>
#include "BoundedBlockingQueue.h"

class ThreadPool {
public:
    // 构造函数：指定线程数和任务队列的最大容量（背压防御）
    ThreadPool(size_t num_threads, size_t max_queue_size)
        : tasks_(max_queue_size), stop_(false) 
    {
        // 启动打工人
        for (size_t i = 0; i < num_threads; ++i) {
            workers_.emplace_back([this] { WorkerLoop(); });
        }
    }
    
    // 暂时先留空析构函数
    ~ThreadPool() {}

    // 删除拷贝和赋值（线程池这么重的资源绝对不能拷贝）
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

private:
    // 打工人的死循环
    void WorkerLoop() {
        while (!stop_) {
            // 这里我们先随便写点伪代码，明天完善
            // std::function<void()> task = tasks_.Take();
            // task();
        }
    }

    std::vector<std::thread> workers_;
    // 我们的万能任务队列
    BoundedBlockingQueue<std::function<void()>> tasks_;
    std::atomic<bool> stop_;
};
```

---

## Day 2: 优雅关闭与“毒丸”机制（Poison Pill）

### 🎯 知识点深度剖析：怎么让打工人安全下班？

线程池的关闭是极其凶险的。
如果在 `~ThreadPool()` 里直接粗暴地调用 `exit()` 或者不管不顾地让主线程结束，那些还在干活的子线程会因为访问了已被销毁的资源而引发惨烈的 `Segmentation Fault` 甚至 `core dumped`。

**正确的下班流程（优雅关闭 Graceful Shutdown）：**
1. 把 `stop_` 标志位置为 `true`，拒绝外界再投递新任务。
2. 此时，可能还有一些打工人正在 `tasks_.Take()` 上呼呼大睡（因为队列是空的）。怎么把它们叫醒？
3. **毒丸机制（Poison Pill）**或者利用条件变量的唤醒：我们需要在 `BoundedBlockingQueue` 中加入一个 `Stop()` 机制，它能唤醒所有阻塞在 `Take()` 上的线程，并且让 `Take()` 知道“不是来活了，而是公司破产了”，从而安全退出循环。
4. 挨个调用 `worker.join()`，确保每一个打工人都平安离开大楼，主线程才能销毁自己。

### 💻 详细编码实操指南

**任务 1：给你的 BoundedBlockingQueue 加一个 Stop 接口**
打开 `BoundedBlockingQueue.h`，增加停止机制：
```cpp
// 在 private 里增加一个标志
// bool stopped_{false};

// 在 public 增加：
void Stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    stopped_ = true;
    not_empty_.notify_all(); // 把所有沉睡的消费者全部叫醒
    not_full_.notify_all();  // 把所有被阻塞的生产者也叫醒
}

// 修改 Take 逻辑，支持安全退出
bool Take(T& item) {
    std::unique_lock<std::mutex> lock(mutex_);
    // 等待条件：队列不为空，或者队列已经停止了！
    not_empty_.wait(lock, [this]() { return !queue_.empty() || stopped_; });
    
    // 如果公司停摆了，且队列里的存货干完了，就返回 false 让打工人下班
    if (stopped_ && queue_.empty()) {
        return false; 
    }
    
    item = std::move(queue_.front());
    queue_.pop_front();
    not_full_.notify_one();
    return true;
}
```

**任务 2：完善 ThreadPool 的析构与打工人循环**
回到 `ThreadPool.h`：
```cpp
    ~ThreadPool() {
        stop_ = true;
        tasks_.Stop(); // 通知队列：不用等新活了，赶紧让工人醒来
        
        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join(); // 亲自看着每一个员工安全离开
            }
        }
        std::cout << "[ThreadPool] 所有线程安全退出，资源回收完毕。\n";
    }

private:
    void WorkerLoop() {
        while (true) {
            std::function<void()> task;
            // 尝试拿任务。如果拿不到（返回 false），说明公司倒闭且活干完了
            if (!tasks_.Take(task)) {
                break; // 下班！
            }
            // 真正干活！
            task(); 
        }
    }
```

---

## Day 3: 万能的任务提交接口 (submit -> future)

### 🎯 知识点深度剖析：线程池的灵魂所在

第一天我们把所有任务存成了 `std::function<void()>`。
但调用者怎么把 `int add(int, int)` 投递进去，又怎么拿到那个 `int` 结果呢？
这就是我们在 Week 03 Day 4 辛苦手写的那个 **`WrapTask`** 的用武之地。

我们需要一个模板函数 `submit(F&& f, Args&&... args)`。
它内部使用 `std::packaged_task` 将你的函数包装起来，榨取出 `std::future`。然后把这个 task 进一步包装成无参的 `std::function<void()>` 丢进队列，最后把 `future` 潇洒地扔给主线程。

### 💻 详细编码实操指南

**任务 1：实现终极的 `enqueue` 方法**
在 `ThreadPool.h` 中补充这个大杀器：
```cpp
#include <future>
#include <memory>
#include <stdexcept>
// ...

public:
    // 万能提交接口。返回值是一个 future
    template<class F, class... Args>
    auto enqueue(F&& f, Args&&... args) 
        -> std::future<typename std::result_of<F(Args...)>::type>
    {
        using return_type = typename std::result_of<F(Args...)>::type;

        // 1. 将函数和参数打包
        auto task = std::make_shared<std::packaged_task<return_type()>>(
            std::bind(std::forward<F>(f), std::forward<Args>(args)...)
        );

        // 2. 获取 future
        std::future<return_type> res = task->get_future();

        // 3. 拦截：如果线程池正在关闭，拒绝接客
        if (stop_) {
            throw std::runtime_error("enqueue on stopped ThreadPool");
        }

        // 4. 将任务塞进无参大铁盒，丢入阻塞队列
        // 这里的 Put 也是需要改成 bool 返回值的版本哦，参考 Day 2
        tasks_.Put([task]() { (*task)(); });

        return res; // 返回给用户
    }
```

---

## Day 4: 引入工业级日志库 spdlog，实现可观测性埋点

### 🎯 知识点深度剖析：瞎子摸象与上帝视角

现在你的线程池已经能跑了。但在生产环境中，如果系统变卡，你怎么知道是为什么？
是任务太多把队列塞满了触发了背压？还是打工人都卡在某个慢查询上了？
你需要给线程池加上**“可观测性（Observability）”**埋点。

我们将引入 C++ 工业界最快、最著名、且**绝对线程安全**的日志库：**`spdlog`**。
它内部极其精巧地使用了无锁队列或微小锁粒度，让你在多线程狂暴打印时既不交错乱码，也不拖慢业务性能。

#### 📚 老兵推荐阅读
1. **GitHub `gabime/spdlog` 官方 Wiki**: 了解它是如何做到异步写入极致性能的。

### 💻 详细编码实操指南

**任务 1：通过 CMake 引入 spdlog**
在 `CMakeLists.txt` 里追加：
```cmake
FetchContent_Declare(
  spdlog
  URL https://github.com/gabime/spdlog/archive/refs/tags/v1.13.0.zip
)
FetchContent_MakeAvailable(spdlog)
```

**任务 2：给线程池加上极其专业的上帝之眼**
修改 `ThreadPool.h`，引入 `<spdlog/spdlog.h>`：
```cpp
    ~ThreadPool() {
        spdlog::info("[ThreadPool] 收到关闭信号，准备清退 {} 个工人...", workers_.size());
        // ... (前面的关闭逻辑)
        spdlog::info("[ThreadPool] 安全销毁完毕。");
    }

    template<class F, class... Args>
    auto enqueue(F&& f, Args&&... args) -> ... {
        // ...
        spdlog::debug("[ThreadPool] 收到新任务。当前队列排队数: {}", tasks_.Size());
        tasks_.Put([task]() { 
            // 甚至可以在执行前后打点耗时，这里就不展开了
            (*task)(); 
        });
        // ...
    }
```

---

## Day 5: 极限压测与本周验收

### 🎯 知识点深度剖析：是骡子是马，拉出来遛遛

一个没有经过极限压测的并发组件，就是一颗定时炸弹。今天我们要向你手写的这台机器发起猛烈的攻击：
开 100 个外部线程，疯狂向这个只有 4 个打工人、队列容量只有 1000 的线程池里投递 10 万个复杂计算任务，同时监控它的内存是否泄漏，是否死锁。

### 💻 详细编码实操指南

**任务 1：编写压测代码**
新建 `week05/day05_benchmark.cpp`：
```cpp
#include <iostream>
#include <vector>
#include <chrono>
#include <spdlog/spdlog.h>
#include "ThreadPool.h"

// 模拟一个耗时的业务逻辑
int HeavyWork(int id) {
    int sum = 0;
    for (int i = 0; i < 10000; ++i) sum += (i % 2);
    // 偶尔打印一下，证明有人在干活
    if (id % 10000 == 0) {
        spdlog::info("Task {} is processing...", id);
    }
    return sum + id;
}

int main() {
    spdlog::set_level(spdlog::level::info); // 屏蔽 debug 日志以提高压测性能
    
    // 4个工人，队列最多积压 1000 个任务（背压生效）
    ThreadPool pool(4, 1000);
    
    std::vector<std::future<int>> results;
    
    spdlog::info("--- 开始狂暴投递 100,000 个任务 ---");
    auto start_time = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < 100000; ++i) {
        // 由于队列容量只有 1000，当主线程投递太快时，
        // 这里的 enqueue (底层的 Put) 会被 BoundedBlockingQueue 的 not_full_ 阻塞！
        // 这就是极其完美的背压防御！
        results.push_back(pool.enqueue(HeavyWork, i));
    }
    
    spdlog::info("投递完毕。开始等待所有结果...");
    
    long long total_sum = 0;
    for (auto& fut : results) {
        total_sum += fut.get(); // 阻塞获取结果
    }
    
    auto end_time = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double> diff = end_time - start_time;
    
    spdlog::info("压测通过！总耗时: {:.2f} 秒。计算特征值: {}", diff.count(), total_sum);
    
    return 0;
}
```

**任务 2：联合 ASan 与 TSan 的终极验证**
在 `CMakeLists.txt` 中：
```cmake
add_executable(day05_benchmark week05/day05_benchmark.cpp)
target_link_libraries(day05_benchmark PRIVATE spdlog::spdlog)
# 请务必分别开启 ASan (测内存泄漏) 和 TSan (测死锁/竞争) 各跑一遍！
target_compile_options(day05_benchmark PRIVATE -fsanitize=thread -g -O2)
target_link_options(day05_benchmark PRIVATE -fsanitize=thread)
```
编译运行，欣赏终端里飞速滚动的精美日志和完美的执行结果。

**任务 3：提交你的杰作**
```bash
git add .
git commit -m "Week 05: 登峰造极，手撕支持 future、背压防御与 spdlog 观测的工业级 ThreadPool"
```
这个 `ThreadPool.h` 值得你珍藏在你的 GitHub 里。下周，我们将沉下心来，探索 C++ 并发最底层的魔法：`std::atomic` 和无锁编程初步。周末痛快玩吧！

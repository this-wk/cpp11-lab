# Week 02：条件变量与 BlockingQueue（工业级组件手写实战）

> **来自老工程师的嘱托**：
> 上周我们学会了用“锁”来防止多个线程互相踩踏。但这还不够。
> 在真实的后端系统中，线程之间不仅要“防备”对方，更需要**“协作”**。比如经典的“生产者-消费者”模型：网络线程收到了数据（生产），把它塞进队列；业务线程（消费）从队列里拿数据去处理。
> 
> 如果队列是空的，业务线程该干嘛？写个死循环 `while(queue.empty()) { ... }` 一直检查吗？那叫 **Busy Waiting（忙等待）**，你的 CPU 占用率会瞬间飙到 100%，不仅浪费电，还把机器卡死。
> 
> 这周，我们要学习线程间协作的终极武器：**条件变量（Condition Variable）**。
> 并且，作为这周的结业考试，我会手把手带你写出一个在后端开发中使用频率最高、也是面试手撕代码环节出场率极高的基础组件——**线程安全的阻塞队列（BlockingQueue）**。写好它，你才能算半只脚踏入了并发编程的门。

---

## Day 1: 条件变量与“虚假唤醒”（Spurious Wakeup）的幽灵

### 🎯 知识点深度剖析：如何优雅地让线程“睡大觉”？

当一个线程需要等待某个条件满足（比如“队列里有数据了”）时，最好的办法是让它把 CPU 交出来，进入操作系统的睡眠队列。直到其他线程大喊一声（`notify`），它才醒过来继续干活。在 C++11 里，这就是 `std::condition_variable`。

**它的核心工作流程极其精妙：**
1. 线程先拿到互斥锁 `mutex`。
2. 检查条件。如果条件不满足，调用 `cv.wait(lock)`。
3. **（极其重要的一步）** `wait` 操作会在内部**原子性地**帮你把锁解开，并让当前线程进入休眠状态！如果不解锁，其他线程根本拿不到锁，也就无法往队列里塞数据，系统就死锁了。
4. 当另一个线程存入数据，并调用 `cv.notify_one()` 或 `cv.notify_all()` 时。
5. 休眠的线程被唤醒，它会在 `wait` 函数内部**重新去抢那把锁**。抢到锁之后，`wait` 函数才会返回，线程继续往下走。

**但是！这里隐藏着多线程世界里最著名的坑：虚假唤醒（Spurious Wakeup）。**
由于操作系统底层信号机制的实现妥协，有时候**即使没有任何人调用 `notify`，休眠的线程也可能会莫名其妙地醒过来**！如果醒来后你直接往下执行，你会发现队列依然是空的，然后你去取数据，直接导致段错误崩溃。
**应对死律：** `wait` 必须、永远、绝对要配合一个 `while` 循环来使用（或者使用 C++11 提供的带谓词的 wait 重载）。醒来第一件事，就是再检查一遍条件到底满不满足。

#### 📚 老兵推荐阅读（理论补强）
1. **《C++ Concurrency in Action》 Chapter 4.1.1**：详细讲解了 `std::condition_variable` 的用法，以及为什么必须配合 `std::unique_lock`（因为要在 wait 内部解锁，`lock_guard` 臣妾做不到啊）。
2. **维基百科 [Spurious wakeup](https://en.wikipedia.org/wiki/Spurious_wakeup)**：了解一下为什么 POSIX 线程库（pthreads）在设计时允许虚假唤醒的存在（主要是为了性能和底层信号处理的简化）。

### 🏆 学到什么水平才算通关？
能闭着眼睛在白板上默写出带有 `while` 检查的 wait 循环模式。深刻理解 `wait` 内部的“解锁 -> 睡觉 -> 唤醒 -> 重新加锁”三部曲。

### 💻 详细编码实操指南

**任务 1：编写一个 Ping-Pong 交替打印程序**
我们要起两个线程，线程A只能打印 Ping，线程B只能打印 Pong，要求必须严格交替输出（Ping, Pong, Ping, Pong...）。
新建 `week02/day01.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>

std::mutex mtx;
std::condition_variable cv;
bool is_ping_turn = true; // 状态标志（也就是条件）

void PingThread() {
    for (int i = 0; i < 5; ++i) {
        // 1. 必须使用 unique_lock
        std::unique_lock<std::mutex> lock(mtx);
        
        // 2. 经典面试题：带谓词的 wait
        // 它的底层等价于: while (!is_ping_turn) { cv.wait(lock); }
        // 完美防范虚假唤醒！
        cv.wait(lock, []() { return is_ping_turn; });
        
        std::cout << "Ping" << std::endl;
        
        // 3. 改变状态，并通知另一个线程
        is_ping_turn = false;
        cv.notify_one(); 
    }
}

void PongThread() {
    for (int i = 0; i < 5; ++i) {
        std::unique_lock<std::mutex> lock(mtx);
        // Pong 线程等待的条件是 is_ping_turn 变成 false
        cv.wait(lock, []() { return !is_ping_turn; });
        
        std::cout << "Pong" << std::endl;
        
        is_ping_turn = true;
        cv.notify_one();
    }
}

int main() {
    std::thread t1(PingThread);
    std::thread t2(PongThread);
    t1.join();
    t2.join();
    return 0;
}
```
编译并运行，欣赏严丝合缝的交替输出。仔细品味 `wait` 里面传进去的 Lambda 表达式。

---

## Day 2: 封装的力量（无界阻塞队列）

### 🎯 知识点深度剖析：别让裸奔的 mutex 脏了你的业务代码

很多新手写并发，喜欢在业务代码（比如网络解析模块）里到处写 `mtx.lock()` 和 `cv.wait()`。时间长了，代码像一团乱麻，一旦死锁，根本不知道是哪个模块漏了解锁。

在架构设计中，同步原语（锁、条件变量）应该被**深度封装**在数据结构的内部。对外部调用者来说，他只管调用 `queue.push()` 和 `queue.take()`，他根本不需要知道里面有没有锁。这就是面向对象封装在并发编程里的魅力。

今天我们要手写一个泛型的无界阻塞队列 `BlockingQueue<T>`。
**无界**的意思是容量没有上限（底层用 `std::deque` 或 `std::queue`）。
当队列空时，`take()` 阻塞等待。当有数据 `push()` 进来时，唤醒等待的线程。

### 🏆 学到什么水平才算通关？
不看任何参考资料，能在 10 分钟内手撕一个没有任何并发 Bug、支持泛型模板的 `BlockingQueue<T>` 的完整实现。这是大厂极高频的笔试题。

### 💻 详细编码实操指南

**任务 1：手写 BlockingQueue 头文件**
新建 `week02/BlockingQueue.h`：
```cpp
#pragma once
#include <queue>
#include <mutex>
#include <condition_variable>
#include <cassert>

template<typename T>
class BlockingQueue {
public:
    BlockingQueue() = default;
    
    // 禁用拷贝和赋值语义（包含锁的对象绝对不能被拷贝！）
    BlockingQueue(const BlockingQueue&) = delete;
    BlockingQueue& operator=(const BlockingQueue&) = delete;

    void Put(const T& x) {
        // 大括号控制锁的粒度
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push(x);
        } // 离开大括号，解锁！
        // 为什么要在解锁后 notify？（见老兵思考题）
        not_empty_.notify_one();
    }

    T Take() {
        std::unique_lock<std::mutex> lock(mutex_);
        // 循环等待，直到队列不为空。完美防范虚假唤醒。
        not_empty_.wait(lock, [this]() { return !queue_.empty(); });
        
        assert(!queue_.empty());
        T front = queue_.front();
        queue_.pop();
        return front;
    }

    size_t Size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }

private:
    // mutable 关键字允许在 const 成员函数（如 Size()）中被上锁
    mutable std::mutex mutex_;
    std::condition_variable not_empty_;
    std::queue<T> queue_;
};
```
**老兵思考题**：在 `Put` 函数里，我是先出了大括号（解锁），然后再调用的 `notify_one()`。如果我不加大括号，把 `notify_one()` 写在解锁之前，会有什么问题？
*（答案：如果带着锁 notify，休眠的线程瞬间被唤醒，但它醒来第一件事就是去抢锁。结果发现锁还在你手里没释放，于是它只能再次憋屈地陷入内核态等待锁。这叫“悲观上下文切换”，严重影响性能。先解锁，再通知，是高级 C++ 程序员的基本修养。）*

**任务 2：写一个简单的单测验证它**
自己写一个 `week02/day02.cpp`，起一个生产者线程不断 `Put`，一个消费者线程不断 `Take` 并打印。感受一下生产者-消费者解耦的美妙。

---

## Day 3: 背压控制（有界阻塞队列 BoundedBlockingQueue）

### 🎯 知识点深度剖析：为什么无界队列是系统雪崩的元凶？

昨天的代码有个致命缺陷。如果你的生产者（比如网络收包线程）非常快，每秒收 10 万个包；而你的消费者（比如查数据库写磁盘的业务线程）非常慢，每秒只能处理 1000 个。
那么你的无界队列每秒钟就会积压 9.9 万个任务。几分钟后，内存被彻底撑爆，Linux 系统的 OOM-Killer 会毫不留情地把你的进程杀掉。

在真正的生产环境中，所有的队列、缓存，**必须是有界的（Bounded）**！
当队列满的时候，生产者必须被阻塞挂起。这在系统架构里叫做**背压（Backpressure）**：当下游处理不过来时，把压力反向传递给上游，强迫上游减速。

要实现有界队列，我们需要**两个条件变量**：
1. `not_empty_`：队列为空时，消费者在上面等待。
2. `not_full_`：队列达到 `max_size` 时，生产者在上面等待。

#### 📚 老兵推荐阅读（理论补强）
1. **架构思想**：可以搜索一下 "Backpressure in Software Architecture"（软件架构中的背压）。理解为什么它是构建高可用微服务（如响应式流 Reactive Streams）的核心基石。

### 🏆 学到什么水平才算通关？
能熟练运用双条件变量模型。明白 `Put` 和 `Take` 中通知逻辑的交叉对应关系（`Put` 唤醒 `not_empty_`，`Take` 唤醒 `not_full_`）。

### 💻 详细编码实操指南

**任务 1：升级为 BoundedBlockingQueue**
新建 `week02/BoundedBlockingQueue.h`：
```cpp
#pragma once
#include <deque>
#include <mutex>
#include <condition_variable>

template<typename T>
class BoundedBlockingQueue {
public:
    explicit BoundedBlockingQueue(size_t max_size) : max_size_(max_size) {}

    void Put(const T& x) {
        std::unique_lock<std::mutex> lock(mutex_);
        // 阻塞生产者：如果达到了最大容量，就在 not_full_ 上睡觉
        not_full_.wait(lock, [this]() { return queue_.size() < max_size_; });
        
        queue_.push_back(x);
        
        // 唤醒消费者：现在肯定不为空了
        not_empty_.notify_one(); 
    }

    T Take() {
        std::unique_lock<std::mutex> lock(mutex_);
        // 阻塞消费者：如果空了，就在 not_empty_ 上睡觉
        not_empty_.wait(lock, [this]() { return !queue_.empty(); });
        
        T front = queue_.front();
        queue_.pop_front();
        
        // 唤醒生产者：我拿走了一个，现在肯定不满（有空位）了！
        not_full_.notify_one(); 
        
        return front;
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable not_empty_;
    std::condition_variable not_full_;
    std::deque<T> queue_;
    size_t max_size_;
};
```
仔细品鉴这个代码的对称美。

---

## Day 4: 性能榨汁机（emplace 与右值移动优化）

### 🎯 知识点深度剖析：不要让无意义的拷贝拖垮吞吐量

回到我们的 `Put(const T& x)` 接口。
假设我们的队列里装的是一个极大的对象：
```cpp
struct BigTask {
    std::string payload; // 可能有几MB大
    std::vector<int> data;
};
BoundedBlockingQueue<BigTask> q(100);

BigTask task;
task.payload = "huge data...";
q.Put(task); 
```
在这段代码里，当我们调用 `queue_.push_back(x)` 时，底层发生了一次极其昂贵的深拷贝（Deep Copy）！
C++11 引入了右值引用（Rvalue Reference）和移动语义（Move Semantics）。既然外部的 `task` 放入队列后可能就不再使用了，我们为什么不直接把它的内部资源“偷”过来呢？

我们需要提供一个 `Put(T&& x)` 的右值重载接口，并且配合使用 `emplace_back` 或者 `std::move`。
**`emplace_back` 的魔法**：它不接收对象，而是接收构造对象的“参数”。它直接在容器内部申请好的内存上，调用构造函数把对象“原地造出来（In-place Construction）”，连拷贝和移动都省了，性能达到极致。

#### 📚 老兵推荐阅读（理论补强）
1. **《Effective Modern C++》 Item 41**: *Consider pass by value for copyable parameters that are cheap to move and always copied*. 
2. **《Effective Modern C++》 Item 42**: *Consider emplacement instead of insertion*. （极度重要，详细论述了 `push_back` 和 `emplace_back` 的底层原理区别）。

### 🏆 学到什么水平才算通关？
深刻理解左值与右值的区别。在设计任何接受数据的组件时，永远记得提供支持 `std::move` 的重载版本或使用模板转发机制。

### 💻 详细编码实操指南

**任务 1：为队列补充高性能接口**
在 `BoundedBlockingQueue.h` 中，补充一个右值引用版本的 `Put`：
```cpp
    // 接收右值（临时对象，或被 std::move 强转的对象）
    void Put(T&& x) {
        std::unique_lock<std::mutex> lock(mutex_);
        not_full_.wait(lock, [this]() { return queue_.size() < max_size_; });
        
        // 关键点：使用 std::move 将右值引用向下传递，触发底层 deque 的移动构造函数
        queue_.push_back(std::move(x));
        
        not_empty_.notify_one();
    }
```
*（扩展思考：如果想更进一步，可以实现可变参数模板的 `Emplace` 方法。今天先掌握 `std::move`。）*

**任务 2：验证深拷贝被消除**
写一个测试程序 `week02/day04.cpp`：
```cpp
#include <iostream>
#include <string>
#include "BoundedBlockingQueue.h"

class TraceObject {
public:
    TraceObject() { std::cout << "  Default Constructor\n"; }
    // 拷贝构造函数
    TraceObject(const TraceObject& other) { std::cout << "  Copy Constructor (昂贵！)\n"; }
    // 移动构造函数 (C++11)
    TraceObject(TraceObject&& other) noexcept { std::cout << "  Move Constructor (廉价！)\n"; }
};

int main() {
    BoundedBlockingQueue<TraceObject> q(10);
    
    TraceObject obj1;
    std::cout << "1. 传左值 (将触发拷贝):\n";
    q.Put(obj1);
    
    TraceObject obj2;
    std::cout << "\n2. 传右值 (将触发移动):\n";
    q.Put(std::move(obj2)); // obj2 的资源被掏空，放入了队列
    
    std::cout << "\n3. 直接传临时对象 (将触发移动):\n";
    q.Put(TraceObject());
    
    return 0;
}
```
运行它，观察控制台输出。看到 `Move Constructor` 的时候，意味着你的性能得到了巨大的救赎。

---

## Day 5: 终极验收与 TSan 并发防腐测试

### 🎯 知识点深度剖析：如何证明你的并发组件没有 Bug？

并发组件写完了，怎么测？自己开两个线程跑一下，没崩就算成功了吗？
**绝对不行！** 因为操作系统的线程调度是随机的，千分之一概率的 Bug，在你本地电脑上可能跑一天都不会出现，一上生产环境峰值并发时立刻崩溃。

测试并发组件（如我们的 `BoundedBlockingQueue`）的工业级标准做法是：
使用 GTest，建立一个**多生产者-多消费者（MPMC）**的极限压力测试环境。
- 我们起 5 个生产者，每个生产者狂塞 10000 个递增的数字进去。
- 我们起 5 个消费者，每个消费者不断取数据并累加求和。
- 最后断言：消费者累加出来的总和，必须严格等于那 5 万个数字在数学上的等差数列求和总数！且不能有任何线程发生死锁死等。
- 同时，全程开启 TSan 进行数据竞争的“实况监听”。

### 💻 详细编码实操指南

**任务 1：编写极限多线程 GTest 测试例**
新建 `week02/test_queue.cpp`：
```cpp
#include <gtest/gtest.h>
#include <thread>
#include <vector>
#include <atomic>
#include "BoundedBlockingQueue.h"

TEST(BoundedQueueTest, MultiProducerMultiConsumer) {
    const int kNumProducers = 5;
    const int kNumConsumers = 5;
    const int kItemsPerProducer = 10000;
    
    // 故意把队列设得很小，让背压和条件变量极其频繁地触发
    BoundedBlockingQueue<int> queue(100);
    
    std::atomic<long long> total_sum{0};
    std::atomic<int> consume_count{0};
    
    auto producer_func = [&]() {
        for (int i = 1; i <= kItemsPerProducer; ++i) {
            queue.Put(i);
        }
    };
    
    auto consumer_func = [&]() {
        while (true) {
            // 如果消费够了总数，就退出线程
            if (consume_count >= kNumProducers * kItemsPerProducer) {
                break;
            }
            int val = queue.Take();
            total_sum += val;
            consume_count++;
        }
    };
    
    std::vector<std::thread> producers;
    std::vector<std::thread> consumers;
    
    for (int i = 0; i < kNumProducers; ++i) producers.emplace_back(producer_func);
    for (int i = 0; i < kNumConsumers; ++i) consumers.emplace_back(consumer_func);
    
    for (auto& t : producers) t.join();
    
    // 优雅退出的一个小技巧：为了防止消费者由于条件判断的微小时差阻塞在 Take() 里
    // 生产者全生产完了，我们给消费者塞几个退出信号包（毒丸）或者直接等消费总数够了。
    // 这里依赖 consume_count 的判断，如果有阻塞，测试会挂起（被我们发现 Bug）。
    
    for (auto& t : consumers) {
        // 给可能卡在 take 的消费者喂一个额外数据，促使其重新判断 while 退出
        queue.Put(0); 
        t.join();
    }
    
    // 数学期望：每个生产者发出 1~10000 的和： (1+10000)*10000/2 = 50005000
    long long expected_sum = 50005000LL * kNumProducers;
    
    EXPECT_EQ(total_sum.load(), expected_sum);
}
```

**任务 2：用 CMake + TSan + GTest 联合运行**
在 `CMakeLists.txt` 中注册这个测试，**并且一定要在这个测试目标上挂载 `-fsanitize=thread` 编译选项！**
编译并执行 `ctest --output-on-failure`。
如果测试瞬间绿灯通过，并且 TSan 没有报任何红字，恭喜你，你手写出了一个企业级的高性能多线程阻塞队列！我们将把它作为 Week 5 线程池的核心基石。

**任务 3：提交你的军功章**
```bash
git add .
git commit -m "Week 02: 攻克条件变量，手撕带背压机制的高性能 BoundedBlockingQueue"
```
下周，我们要学习一种极其优雅的异步结果获取机制：`future`，敬请期待。周末好好休息！

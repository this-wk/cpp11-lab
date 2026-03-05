# Week 06：原子操作与锁的进阶（无锁编程的深水区）

> **来自老工程师的嘱托**：
> 过去五周，我们使用的并发防御武器都是 `std::mutex`（互斥锁）。它非常可靠，但它的代价是：当线程拿不到锁时，会被操作系统挂起，发生**线程上下文切换（Context Switch）**，这个开销在纳秒级的微观世界里是非常巨大的（可能高达几微秒）。
> 
> 有没有一种方法，不需要把线程挂起，也能保证对数据的并发读写是绝对安全的？
> 欢迎来到 C++ 并发编程的最深水区：**底层原子操作（Atomic Operations）与内存模型（Memory Model）**。
> 
> 在这周，我们将学习如何用硬件级别的支持，抛弃笨重的互斥锁，实现极速的无锁（Lock-free）甚至等待无关（Wait-free）的代码。这是你通往顶级性能优化专家的必经之路，也是 C++ 区别于其他高级语言的硬核底蕴。

---

## Day 1: std::atomic 基础与无锁计数器

### 🎯 知识点深度剖析：CPU 是怎么保证“不被打断”的？

在普通代码里，`count++` 翻译成汇编是三条指令：读到寄存器 -> 寄存器加1 -> 写回内存。中间随时会被打断。
如果我们用 `std::atomic<int> count;`，再执行 `count++`。编译器会利用底层 CPU 的特殊指令（比如 x86 下的 `LOCK XADD`，或者 ARM 下的 `LL/SC`）。这种指令在执行时，会在硬件总线上锁住这块内存，保证这三个动作一气呵成，绝对不可分割。这就叫**原子性（Atomicity）**。

因为没有涉及到操作系统的休眠和唤醒，纯硬件搞定，所以它的性能比 `std::mutex` 快非常多（在争用不剧烈的情况下）。

#### 📚 老兵推荐阅读（理论补强）
1. **《C++ Concurrency in Action》 Chapter 5.1 & 5.2**: 认识 `std::atomic` 家族。了解什么是 `is_lock_free()`（C++ 标准甚至允许 atomic 在某些奇葩硬件上退化成锁，所以要学会检查）。

### 🏆 学到什么水平才算通关？
能熟练使用 `std::atomic<T>` 替换简单的计数器和状态标志位。了解 `load()`、`store()` 和 `fetch_add()` 的基本语义。

### 💻 详细编码实操指南

**任务 1：用 atomic 替换互斥锁计数器**
新建 `week06/day01.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <vector>
#include <atomic>
#include <chrono>
#include <spdlog/spdlog.h>

// 曾经我们为了保护它需要一把大锁
// int global_counter = 0;
// std::mutex mtx;

// 现在的神兵利器
std::atomic<int> atomic_counter{0};

void Worker() {
    for (int i = 0; i < 100000; ++i) {
        // 这行代码是绝对线程安全的！底层翻译为原子加法指令。
        atomic_counter++; 
        // 等同于 atomic_counter.fetch_add(1);
    }
}

int main() {
    auto start = std::chrono::high_resolution_clock::now();
    
    std::vector<std::thread> threads;
    for (int i = 0; i < 10; ++i) threads.emplace_back(Worker);
    for (auto& t : threads) t.join();
    
    auto end = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double, std::milli> ms = end - start;
    
    spdlog::info("最终结果 (期望 1000000): {}", atomic_counter.load());
    spdlog::info("耗时: {:.2f} ms", ms.count());
    
    // 硬件探秘：检查它是不是真的硬件无锁
    if (atomic_counter.is_lock_free()) {
        spdlog::info("硬件证明：这个 atomic 是真无锁的！");
    }
    return 0;
}
```
编译并运行。不仅结果绝对正确，而且耗时远低于加锁的版本。

---

## Day 2: 内存模型初步 (memory_order_relaxed / seq_cst)

### 🎯 知识点深度剖析：编译器和 CPU 对你的代码做了什么手脚？

这是 C++ 并发最烧脑的部分。
为了优化性能，编译器会**打乱你代码的执行顺序**（指令重排）；更可怕的是，在多核 CPU 下，因为有各级 Cache（L1/L2/L3）的存在，一个核心对内存的修改，**并不一定会立刻被另一个核心看到**（可见性问题）。

默认情况下，当你操作 `std::atomic` 时，C++ 采用的是最严苛的内存顺序：`std::memory_order_seq_cst`（顺序一致性）。它要求所有线程看到的操作顺序必须完全一致，这需要 CPU 插入很重的内存屏障（Memory Barrier），会牺牲一定的性能。

如果你仅仅是想做一个“网页访问量统计器”，你根本不关心两个线程谁先加谁后加，你只在乎最终的总数。这个时候，你可以告诉编译器：“放飞自我吧，只要保证这步加法不被打断就行，顺序随便乱”。这就是最松散的 `std::memory_order_relaxed`。

#### 📚 老兵推荐阅读（理论补强）
1. **《C++ Concurrency in Action》 Chapter 5.3**: Synchronizing operations and enforcing ordering。仔细理解什么是 `happens-before` 关系。这可能需要反复读三遍以上。

### 🏆 学到什么水平才算通关？
面试时，当面试官问你 `memory_order`，你能说出：
- `seq_cst` 是默认的最安全也是最慢的。
- `relaxed` 只保证自身的原子性，不保证周围其他代码的可见性顺序，适用于纯计数器。

### 💻 详细编码实操指南

**任务 1：为你的计数器松绑**
修改昨天 `day01.cpp` 中的累加代码：
```cpp
void Worker() {
    for (int i = 0; i < 100000; ++i) {
        // 使用 relaxed 松散模型。
        // 因为这段循环里，我们除了加 counter，没有其他相互依赖的逻辑（比如没用它做 if 判断）
        atomic_counter.fetch_add(1, std::memory_order_relaxed);
    }
}
```
重新编译。在 x86 架构下，你可能看不出太大区别（因为 x86 是一种强内存序架构）；但在 ARM 架构（如 Mac M系列芯片、手机芯片）上，这种优化会带来可观的性能提升。

---

## Day 3: Acquire-Release 语义与手写自旋锁 (SpinLock)

### 🎯 知识点深度剖析：拿什么保证你写的数据别人一定能读到？

假设一个经典场景：线程A往一个全局结构体里写好了一大堆数据，最后把一个原子标志位 `ready` 设为 `true`。线程B一直死循环等 `ready == true`，等到了就去读那些数据。

如果线程A写 `ready.store(true, memory_order_relaxed)` 会发生什么恐怖的事？
因为是 relaxed，CPU 可能会把 `ready=true` 的指令**重排到写数据之前**！导致线程B看到了 ready，冲进去读数据，结果读到了还未初始化的垃圾内存！

**Acquire-Release 语义**就是为了解决这个“一写一读”的发布订阅问题而生的：
- 线程A：写标志位时使用 `std::memory_order_release`。它保证：在这一行**之前**所有的内存写入，绝对不会被重排到这一行之后。
- 线程B：读标志位时使用 `std::memory_order_acquire`。它保证：在这一行**之后**的所有内存读取，绝对不会被重排到这一行之前。
两者一结合，形成了一道坚不可摧的“同步屏障”。

**自旋锁 (SpinLock)**：利用这种机制，我们可以用一个原子布尔值写一个自旋锁。拿不到锁的线程就在 `while` 里原地空转（消耗 CPU 但不休眠），适合临界区极小、立刻就能拿到的场景。

### 💻 详细编码实操指南

**任务 1：手写基于 `atomic_flag` 的极致自旋锁**
新建 `week06/day03_spinlock.cpp`：
```cpp
#include <iostream>
#include <atomic>
#include <thread>
#include <vector>

class SpinLock {
public:
    void lock() {
        // test_and_set() 是原子的：读取当前值并设置为 true。
        // 如果别人已经是 true 了，说明锁被占用，我在 while 里原地疯狂打转等待。
        // std::memory_order_acquire 保证拿到锁之后，才能去读写被保护的数据。
        while (flag_.test_and_set(std::memory_order_acquire)) {
            // 这里可以插入 _mm_pause() 缓解 CPU 压力，但为了展示极简原理暂略
        }
    }

    void unlock() {
        // 释放锁。
        // std::memory_order_release 保证：在我释放锁之前对数据的修改，必定已经写回了内存！
        flag_.clear(std::memory_order_release);
    }

private:
    // ATOMIC_FLAG_INIT 保证了初始化为 false。它是 C++11 里唯一保证永远无锁的类型。
    std::atomic_flag flag_ = ATOMIC_FLAG_INIT;
};

SpinLock spinlock;
int shared_data = 0;

void FastWorker() {
    for (int i = 0; i < 100000; ++i) {
        spinlock.lock();
        shared_data++; // 临界区极小，用自旋锁非常合适
        spinlock.unlock();
    }
}

int main() {
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back(FastWorker);
    for (auto& t : threads) t.join();
    
    std::cout << "自旋锁保护下的数据: " << shared_data << std::endl;
    return 0;
}
```
把这段代码加入 CMake 并跑一下。你刚刚写出了一把比操作系统 Mutex 更底层的锁！

---

## Day 4: 并发数据结构设计权衡 (分段锁思想)

### 🎯 知识点深度剖析：为什么不用一把大锁锁住整个 Map？

上周我们手写了 Cache，用一把 `std::mutex` 锁住了整个 `std::map`。
如果这是一个有 10 万并发连接的服务器，100 个线程都在争抢同一把锁，哪怕它们查的是完全不同的 Key（比如 A 查 "user1"，B 查 "user2"），它们也会被这把全局大锁堵得死死的，性能直线崩溃。这种现象叫做**锁竞争（Lock Contention）**。

在无锁哈希表（极其极其复杂）和全局大锁之间，工业界最常用的妥协方案是：**分段锁（Striped Locks / Lock Striping）**。
它的思想极其巧妙：我不锁整个 Map，我建一个有 16 个桶（Buckets）的数组，每个桶里有一把独立的小锁和一个小的 `std::map`（或者 list）。
当你要查一个 Key 时，先对其算一个 Hash 模 16，落到第几个桶，就只去抢那个桶的锁！
这样，100 个线程就被分散到了 16 把锁上，锁冲突的概率降低了 16 倍，吞吐量暴增。这就是著名的 Java `ConcurrentHashMap`（早年版本）和 C++ `TBB` 库的核心思想。

### 🏆 学到什么水平才算通关？
深刻理解“锁粒度（Lock Granularity）”的概念。能够手写出一个简单的分段锁哈希表骨架。

### 💻 详细编码实操指南

**任务 1：手撕分段锁 ConcurrentHashMap 的骨架**
新建 `week06/StripedMap.h`：
```cpp
#pragma once
#include <vector>
#include <list>
#include <mutex>
#include <functional>
#include <utility>

template<typename Key, typename Value>
class StripedMap {
private:
    // 每个桶包含一把自己的锁和存数据的链表（这里用 list 简单解决哈希冲突）
    struct Bucket {
        std::mutex mutex;
        std::list<std::pair<Key, Value>> data;
    };

    std::vector<Bucket> buckets_;
    std::hash<Key> hasher_;

public:
    // 构造函数，默认开 16 个桶
    explicit StripedMap(size_t num_buckets = 16) : buckets_(num_buckets) {}

    // 禁用拷贝
    StripedMap(const StripedMap&) = delete;
    StripedMap& operator=(const StripedMap&) = delete;

    void Put(const Key& key, const Value& value) {
        // 核心：算出这把钥匙该去哪个桶
        size_t bucket_idx = hasher_(key) % buckets_.size();
        
        // 仅仅锁住这一个桶！其他 15 个桶里的数据依然可以被并发读写不受影响！
        std::lock_guard<std::mutex> lock(buckets_[bucket_idx].mutex);
        
        // 在链表里找找有没有这个 key
        for (auto& kv : buckets_[bucket_idx].data) {
            if (kv.first == key) {
                kv.second = value; // 覆盖旧值
                return;
            }
        }
        // 没找到，就插入新值
        buckets_[bucket_idx].data.emplace_back(key, value);
    }

    bool Get(const Key& key, Value& out_val) {
        size_t bucket_idx = hasher_(key) % buckets_.size();
        
        // 同样，只锁住自己那个桶
        std::lock_guard<std::mutex> lock(buckets_[bucket_idx].mutex);
        
        for (const auto& kv : buckets_[bucket_idx].data) {
            if (kv.first == key) {
                out_val = kv.second;
                return true;
            }
        }
        return false;
    }
};
```
感受这种化整为零的设计美学。它的吞吐量远超全局单锁的 Map。

---

## Day 5: 性能对比压测与本周验收

### 🎯 知识点深度剖析：纸上得来终觉浅

我们造了自旋锁，又造了分段锁。今天我们要写一段压测代码，真刀真枪地拉出来和系统自带的互斥锁比比性能。

### 💻 详细编码实操指南

**任务 1：编写并发压测**
写一个 `week06/day05_benchmark.cpp`。你自己设计以下场景：
1. 起 10 个线程，疯狂操作一个用全局 `std::mutex` 保护的 `std::map` 100万次。记录耗时。
2. 起 10 个线程，疯狂操作昨天写的 `StripedMap` 100万次。记录耗时。
在 CMake 中开启 `-O2` 优化并运行。你会震撼地发现分段锁把全局锁按在地上摩擦。

**任务 2：提交里程碑**
梳理本周晦涩难懂的 `atomic` 概念进入 `week06.md` 笔记。
执行：
```bash
git add .
git commit -m "Week 06: 深入并发深水区，掌握 atomic 内存序、自旋锁与分段锁吞吐量优化"
```

这周的内容极其烧脑。能把这些概念吃透，你在任何 C++ 架构师面试中都能谈笑风生。下周，我们要休息一下脑子，玩一玩性能诊断工具和火焰图。周末愉快！

# Week 07：性能诊断与调优（性能榨汁机）

> **来自老工程师的嘱托**：
> 上周我们在 `atomic` 的深水区里游了一圈，脑细胞死伤无数。这周我们换换脑子，做点非常有成就感的事情：**性能调优**。
> 
> 初级程序员看到程序跑得慢，第一反应是：“加配置！堆机器！”。
> 中级程序员看到程序跑得慢，第一反应是：“我猜这里慢，我加个 `gettimeofday` 算一下时间”。
> 高级程序员看到程序跑得慢，什么也不猜，默默打开 **`perf`** 采样，生成一张极其炫酷的**火焰图（FlameGraph）**，然后指着图里最宽的那座“山峰”说：“瓶颈在这里，它发生了伪共享（False Sharing），加一行 `alignas(64)`，性能提升 10 倍”。
> 
> 这周，我们将掌握这套降维打击的分析方法。

---

## Day 1 & Day 2: 制造瓶颈，采集与分析热点 (perf 闭环)

*(注：这两天的内容紧密相连，第一天写代码并采样，第二天分析并绘制火焰图。)*

### 🎯 知识点深度剖析：为什么你的程序跑不快？

程序慢，无外乎两种原因：
1. **On-CPU（计算密集型）**：CPU 一直在满负荷跑（100% 占用率），但是跑得都是废指令。比如在一个大循环里不断地 `malloc/free`，或者疯狂地深拷贝大对象。
2. **Off-CPU（I/O密集型/锁争用）**：CPU 占用率很低，线程都在睡觉。要么是在等磁盘/网络 I/O，要么就是所有的线程都在等同一把锁。

我们这周重点解决 **On-CPU** 的问题。
在 Week 00 的时候，我们初步接触过 `perf record`。今天我们要学习它的进阶用法，并引入性能分析界的核武器：**火焰图（FlameGraph）**。
火焰图是前 Netflix 性能专家 Brendan Gregg 发明的。它的 x 轴表示 CPU 采样到的频率（越宽表示耗时越久），y 轴表示函数调用栈的深度。只需一眼，你就能找到拖慢整个系统的罪魁祸首。

#### 📚 老兵推荐阅读（理论补强）
1. **Brendan Gregg 官方主页**: [Flame Graphs](https://www.brendangregg.com/flamegraphs.html)。
2. **Linux `perf` 原理**: 了解 `perf` 是如何利用 CPU 硬件性能计数器（PMU, Performance Monitoring Unit）来产生中断并抓取调用栈的。

### 💻 详细编码实操指南

**任务 1：编写一个糟糕的字符串处理程序**
新建 `week07/day01_bottleneck.cpp`：
```cpp
#include <iostream>
#include <vector>
#include <string>
#include <chrono>

// 一个极度低效的函数：按值传递了大字符串，引发海量拷贝
std::string ProcessString(std::string s) {
    std::string result = s + "_processed";
    return result;
}

void HeavyComputation() {
    std::vector<std::string> data;
    std::string base_str(1000, 'x'); // 构造一个 1000 字节的大字符串

    for (int i = 0; i < 100000; ++i) {
        // 灾难发生：base_str 被按值拷贝进函数，返回值又发生拷贝，push_back 再拷贝
        data.push_back(ProcessString(base_str));
    }
}

int main() {
    std::cout << "开始低效计算...\n";
    auto start = std::chrono::high_resolution_clock::now();
    
    HeavyComputation();
    
    auto end = std::chrono::high_resolution_clock::now();
    std::cout << "耗时: " 
              << std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count() 
              << " ms\n";
    return 0;
}
```

**任务 2：用 perf 采样**
在 CMake 中以 **Release 模式（极其重要，必须加 -O2 -g -fno-omit-frame-pointer）**编译这段代码。
执行采集：
```bash
# -g 记录调用栈，-F 99 频率设为 99Hz（避免与系统 100Hz 的时钟滴答同频产生共振误差）
perf record -g -F 99 ./build/day01_bottleneck
```

**任务 3：生成炫酷的火焰图（Day 2 任务）**
你需要去 Github 下载 FlameGraph 的脚本：
```bash
# 回到你的家目录或其他非工程目录
git clone https://github.com/brendangregg/FlameGraph.git
```
回到你的 `cpp11-lab` 目录，执行以下流水线将 `perf.data` 转化为 svg 图像：
```bash
# 1. 导出 perf 数据
perf script > out.perf

# 2. 折叠调用栈
../FlameGraph/stackcollapse-perf.pl out.perf > out.folded

# 3. 渲染火焰图
../FlameGraph/flamegraph.pl out.folded > perf_bad.svg
```
用浏览器打开 `perf_bad.svg`！
你会震惊地发现，整个程序的绝大部分 CPU 时间，全部耗费在了 `std::string` 的构造、拷贝和 `malloc` 内存分配上！

---

## Day 3: 消除冗余拷贝，体验数据导向优化

### 🎯 知识点深度剖析：传值 vs 传引用 vs std::move

看到了火焰图上的结论，我们要对症下药。
在 C++ 中，消除无意义拷贝的收益往往大得惊人（经常能提升几十倍性能）。

1. **观察者模式**：如果一个函数只是读取字符串，不需要修改它，绝对要传 `const std::string&`。
2. **转移语义**：如果我们不再需要原来的对象了，尽量使用 `std::move()` 掏空它，而不是深拷贝。
3. **空间预分配**：`vector` 在 `push_back` 时由于容量不足引发的扩容搬移，也是极大的性能杀手。如果已知总数，请务必先 `reserve()`。

### 💻 详细编码实操指南

**任务 1：化腐朽为神奇的代码重构**
新建 `week07/day03_optimized.cpp`：
```cpp
#include <iostream>
#include <vector>
#include <string>
#include <chrono>

// 优化 1：改为常量引用传递，消除参数的深拷贝
std::string ProcessStringFast(const std::string& s) {
    // 优化 2：可以直接预分配 result 的空间，避免字符串拼接时的扩容
    std::string result;
    result.reserve(s.size() + 10);
    result = s + "_processed";
    return result;
}

void HeavyComputationFast() {
    std::vector<std::string> data;
    // 优化 3：已知要放 10 万个元素，提前预分配 vector 的容量！消除 vector 的扩容拷贝！
    data.reserve(100000); 
    
    std::string base_str(1000, 'x'); 

    for (int i = 0; i < 100000; ++i) {
        // 优化 4：利用 emplace_back 原地构造，并且如果 ProcessStringFast 返回的是右值，
        // 编译器会自动调用 string 的移动构造函数，再次消除入队时的拷贝！
        data.emplace_back(ProcessStringFast(base_str));
    }
}

int main() {
    std::cout << "开始高效计算...\n";
    auto start = std::chrono::high_resolution_clock::now();
    
    HeavyComputationFast();
    
    auto end = std::chrono::high_resolution_clock::now();
    std::cout << "优化后耗时: " 
              << std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count() 
              << " ms\n";
    return 0;
}
```
编译并运行。对比 `day01` 的耗时，看看提升了多少倍（通常在 5~10 倍左右）！这就是 C++ 优化的魅力。

---

## Day 4: 内存对齐与伪共享 (False Sharing) 终极杀手

### 🎯 知识点深度剖析：多线程里的“隐形刺客”

这是本周最硬核的底层知识，也是大厂高阶面试必考题。

多核 CPU 在读取内存时，并不是一个字节一个字节读的。它是以**缓存行（Cache Line）**为单位读取的，目前主流 CPU 的 Cache Line 大小通常是 **64 字节**。

假设你写了这样一个结构体，给两个线程分别做累加：
```cpp
struct Counters {
    std::atomic<int> thread1_count; // 4 字节
    std::atomic<int> thread2_count; // 4 字节
};
```
这两个原子变量挨在一起，总共 8 个字节，它们**必定处于同一个 64 字节的缓存行中**。
当 CPU 核心 1 修改 `thread1_count` 时，为了保证缓存一致性协议（如 MESI），它必须强行把核心 2 里的这一整行 64 字节的缓存置为“失效（Invalid）”！
反之，核心 2 修改 `thread2_count` 时，也会让核心 1 的缓存失效。

结果就是：虽然两个线程修改的是**完全不同的变量**，甚至都没有加互斥锁，但它们在物理硬件上发生了极其剧烈的冲突，导致 CPU 缓存频繁失效，内存总线拥堵，性能暴跌。
这种明明没有共享数据，却因为数据挨得太近而导致的硬件冲突，叫做**伪共享（False Sharing）**。

怎么破？
把它们拉开！让它们**不在同一个缓存行里**。
C++11 提供了 `alignas` 关键字，可以强制指定变量的内存对齐方式。

#### 📚 老兵推荐阅读（理论补强）
1. **Wikipedia**: [False sharing](https://en.wikipedia.org/wiki/False_sharing)。
2. **C++17 新特性预习**: C++17 直接引入了 `<new>` 头文件中的 `std::hardware_destructive_interference_size` 来完美解决硬编码 64 字节对齐的问题，可以查阅了解。

### 💻 详细编码实操指南

**任务 1：重现伪共享惨案，并用 alignas 修复**
新建 `week07/day04_falsesharing.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <atomic>
#include <vector>
#include <chrono>

// 糟糕的设计：这两个原子变量在同一个 Cache Line 里
struct BadCounters {
    std::atomic<long long> a{0};
    std::atomic<long long> b{0};
};

// 完美的设计：强制 a 和 b 对齐到 64 字节的边界，它们绝对会被分配到两个不同的 Cache Line 中！
struct GoodCounters {
    alignas(64) std::atomic<long long> a{0};
    alignas(64) std::atomic<long long> b{0};
};

template<typename T>
void WorkerA(T& counters) {
    for (int i = 0; i < 10000000; ++i) counters.a.fetch_add(1, std::memory_order_relaxed);
}

template<typename T>
void WorkerB(T& counters) {
    for (int i = 0; i < 10000000; ++i) counters.b.fetch_add(1, std::memory_order_relaxed);
}

int main() {
    // 测糟糕的设计
    BadCounters bad;
    auto start1 = std::chrono::high_resolution_clock::now();
    std::thread t1(WorkerA<BadCounters>, std::ref(bad));
    std::thread t2(WorkerB<BadCounters>, std::ref(bad));
    t1.join(); t2.join();
    auto end1 = std::chrono::high_resolution_clock::now();
    
    // 测完美的设计
    GoodCounters good;
    auto start2 = std::chrono::high_resolution_clock::now();
    std::thread t3(WorkerA<GoodCounters>, std::ref(good));
    std::thread t4(WorkerB<GoodCounters>, std::ref(good));
    t3.join(); t4.join();
    auto end2 = std::chrono::high_resolution_clock::now();
    
    std::cout << "发生伪共享的耗时: " 
              << std::chrono::duration_cast<std::chrono::milliseconds>(end1 - start1).count() << " ms\n";
    std::cout << "使用 alignas(64) 消除伪共享后的耗时: " 
              << std::chrono::duration_cast<std::chrono::milliseconds>(end2 - start2).count() << " ms\n";
              
    return 0;
}
```
把代码加进 CMake，**开启 -O2 优化**编译运行！
体会一下这仅仅因为改变了内存布局（零逻辑变动）就带来的巨大性能飞跃。这就是底层硬件知识的威力！

---

## Day 5: 性能报告与验收

### 🎯 知识点深度剖析：沉淀你的“吹牛”资本

这周我们没有写庞大的架构代码，但我们学会了如何在纳米级别压榨 CPU 的性能。
以后在简历上，如果写“优化了系统性能”，这是虚的。
如果你写：“利用 perf 绘制火焰图定位系统热点，通过消除 std::string 深拷贝、预分配容量以及利用 alignas(64) 消除多线程下的 False Sharing 伪共享，最终使模块吞吐量提升 4 倍。”——这叫顶级专家的硬实力。

### 💻 详细编码实操指南

**任务 1：复盘与总结**
在你的 `week07.md` 里，写下这段话的答案：
1. 什么是 perf 的采样原理？必须开启哪两个编译参数？
2. 什么是伪共享？如何用一行代码解决它？

**任务 2：提交代码**
```bash
git add .
git commit -m "Week 07: 掌握 perf 火焰图分析，彻底攻克 C++ 拷贝开销与 CPU 伪共享瓶颈"
```

下周，我们将跨入一个全新的大领域：**网络编程（Networking）**。我们将基于现代 C++ 的网络霸主 `Boost.Asio`，开始构建我们高并发服务器的最后一块拼图。周末好好休息！

# Week 01：并发地基与 STL 失效规则（踩坑的开始）

> **来自老工程师的嘱托**：
> 欢迎来到真正的战场。上周我们打造了完美的兵器（CMake + GTest + ASan/TSan），这周我们要开始硬核对抗了。
> 并发编程（多线程）是高级 C++ 工程师的试金石。很多人写了几年代码，一遇到多线程问题依然是靠“猜”和“玄学”。为什么会崩溃？为什么数据不对？
> 
> 本周我们要解决两个最常见、也是面试必考的“血崩点”：
> 1. **数据竞争（Data Race）**与**死锁（Deadlock）**：怎么正确地加锁。
> 2. **STL 迭代器失效（Iterator Invalidation）**：为什么我的指针突然变成了野指针？
> 
> 记住，并发编程里没有“好像对了”，跑 1 万次对了，第 10001 次崩溃，那就是全盘皆输。我们要用极其严谨的逻辑来掌控代码。

---

## Day 1: 互斥锁与数据保护（RAII的极致美学）

### 🎯 知识点深度剖析：为什么我们要抛弃手动的 `.lock()`？

多线程最经典的问题：两个人同时去 ATM 取同一笔钱（或者两个线程同时执行 `count++`）。由于 `count++` 在底层并不是原子的（它分为三步：从内存读到寄存器、寄存器+1、写回内存），如果两个线程交错执行，结果就会出错。这就是**数据竞争（Data Race）**。
我们需要用互斥锁（`std::mutex`）把临界区保护起来，保证同一时刻只有一个线程能进去。

但是，初学者最喜欢写这样的代码：
```cpp
m.lock();
// 做一些事情
if (error) return; // 糟糕！这里提前返回了，锁没释放！
// 或者这里抛出了一个 Exception，锁依然没释放！
m.unlock();
```
只要发生一次忘记解锁，整个系统就会永久卡死（死锁）。

C++ 的老祖宗 Bjarne Stroustrup 发明了 C++ 最伟大的特性：**RAII (Resource Acquisition Is Initialization，资源获取即初始化)**。
它的核心思想是：把资源的生命周期和对象的生命周期绑定。在构造函数里获取资源（加锁），在析构函数里释放资源（解锁）。由于局部对象在离开作用域（哪怕是由于抛异常离开）时，编译器**必定**会调用其析构函数，这就保证了资源绝对安全释放。

C++11 提供了 `std::lock_guard`，它就是锁的 RAII 封装。

#### 📚 老兵推荐阅读（理论补强）
1. **《C++ Concurrency in Action》(C++ 并发编程实战) 第二版**：**Chapter 3.1 & 3.2**。这是 C++ 并发编程的《圣经》，作者 Anthony Williams 是 C++ 标准委员会并发工作组主席。这两节会详细告诉你为什么绝不能向锁外部传递被保护数据的指针。
2. **《Effective Modern C++》 Item 14**：了解一下 `noexcept`，明白为什么异常安全在并发中如此重要。

### 🏆 学到什么水平才算通关？
在你的职业生涯中，**绝对、永远、不要在业务代码里手写 `.lock()` 和 `.unlock()`**。一律使用 `std::lock_guard` 或 `std::unique_lock` 来管理锁。你能向别人解释清楚 RAII 机制是如何防范异常导致死锁的。

### 💻 详细编码实操指南

**任务 1：用 TSan 感受数据竞争的恐怖**
在 `cpp11-lab` 中创建 `week01/day01.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <vector>

int global_counter = 0;

// 10万次累加
void IncrementWithoutLock() {
    for (int i = 0; i < 100000; ++i) {
        global_counter++; // 致命：没有任何保护的并发写
    }
}

int main() {
    std::vector<std::thread> threads;
    // 起 10 个线程去累加
    for (int i = 0; i < 10; ++i) {
        threads.push_back(std::thread(IncrementWithoutLock));
    }
    
    // 等待所有线程执行完毕
    for (auto& t : threads) {
        t.join();
    }
    
    // 期望是 1000000，但实际每次跑结果都不一样！
    std::cout << "Final counter: " << global_counter << std::endl;
    return 0;
}
```

**任务 2：用 CMake 和 TSan 抓住现行**
在你的 `CMakeLists.txt` 里加上：
```cmake
add_executable(day01 week01/day01.cpp)
# 开启 ThreadSanitizer 抓并发 Bug
target_compile_options(day01 PRIVATE -fsanitize=thread -g -Wall)
target_link_options(day01 PRIVATE -fsanitize=thread)
# 注意：跑 TSan 时，请把前面 Day 2 的 asan_test 注释掉或关掉 ASan，因为两者不能共存！
```
编译并运行：`cmake --build build && ./build/day01`
**屏幕现象**：红色的警告 `WARNING: ThreadSanitizer: data race` 赫然出现！告诉你某个线程在 Write 内存，而另一个线程也在读/写这块内存。

**任务 3：用 RAII 完美修复它**
修改 `day01.cpp`，引入 `<mutex>`，用 `std::lock_guard` 修复它：
```cpp
#include <mutex>
// ... 其他代码不变

std::mutex mtx;

void IncrementWithLock() {
    for (int i = 0; i < 100000; ++i) {
        // 利用大括号构造一个极其小的局部作用域，精确控制锁的粒度
        {
            std::lock_guard<std::mutex> lock(mtx); // 构造时自动 lock()
            global_counter++; 
        } // 离开这个大括号时，lock 析构，自动 unlock()
    }
}
```
再次用 TSan 编译运行。干干净净，没有报错，结果死死钉在 `1000000`。

---

## Day 2: 死锁规避与高级锁控制

### 🎯 知识点深度剖析：经典的“哲学家就餐问题”与转账死锁

假设你要实现一个银行转账功能。每个账户（Account）都有一把自己的锁。
A 向 B 转账：锁定 A -> 锁定 B -> 扣钱 -> 加钱 -> 解锁 B -> 解锁 A。
看上去很完美对吧？

如果同一时刻，A 向 B 转账，而 B 也正在向 A 转账。
线程 1：锁定 A（成功），准备锁定 B（等待）。
线程 2：锁定 B（成功），准备锁定 A（等待）。
恭喜你，两个线程互相等待对方手里的锁，永远卡死。这就是**死锁（Deadlock）**的四大条件之一：循环等待。

怎么破？**保证全局的加锁顺序一致**！只要所有人都是先锁内存地址小的账户，再锁地址大的账户，死锁就解了。
C++11 非常贴心地提供了一个全局函数 `std::lock(m1, m2, ...)`，它使用死锁避免算法（比如退避或按地址排序），一次性安全地锁住多个 mutex。

但问题来了，`std::lock` 锁完之后，谁来负责解锁呢？用 `lock_guard` 已经晚了（它构造时又要去拿锁）。
这时我们需要 `std::unique_lock`。它比 `lock_guard` 稍微“重”一点，因为它内部维护了一个布尔值标志（自己是不是拥有锁）。它允许**延迟加锁**（创建时不加锁），也允许**提前手动解锁**，完美配合 `std::lock` 的接管（`std::adopt_lock`）。

#### 📚 老兵推荐阅读（理论补强）
1. **《C++ Concurrency in Action》 Chapter 3.2.4 (Deadlock)** & **Chapter 3.3 (Flexible locking with `std::unique_lock`)**。这两节详细阐述了死锁的原因，以及如何使用 `std::lock` 规避多锁争用。

### 🏆 学到什么水平才算通关？
能向面试官清晰解释 `lock_guard` 和 `unique_lock` 的区别与取舍（能用 `lock_guard` 就绝不用 `unique_lock`，除非你需要延迟加锁、配合条件变量、或者返回锁的所有权）。能手写出两个锁相互操作而不发生死锁的安全代码。

### 💻 详细编码实操指南

**任务 1：故意写一个死锁的转账程序**
新建 `week01/day02.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <mutex>

class Account {
public:
    Account(int balance) : balance_(balance) {}
    std::mutex mtx_;
    int balance_;
};

// 危险的转账方式
void DangerousTransfer(Account& from, Account& to, int amount) {
    std::lock_guard<std::mutex> lock1(from.mtx_);
    // 模拟一下耗时，确保死锁 100% 发生
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    std::lock_guard<std::mutex> lock2(to.mtx_);
    
    from.balance_ -= amount;
    to.balance_ += amount;
    std::cout << "Transfer complete." << std::endl;
}

int main() {
    Account a(1000);
    Account b(1000);
    
    // a转b，b转a
    std::thread t1(DangerousTransfer, std::ref(a), std::ref(b), 100);
    std::thread t2(DangerousTransfer, std::ref(b), std::ref(a), 100);
    
    t1.join();
    t2.join();
    
    std::cout << "A: " << a.balance_ << ", B: " << b.balance_ << std::endl;
    return 0;
}
```
把 `day02` 加到 `CMakeLists.txt`，编译运行。你会发现屏幕什么也不输出，程序像死了一样卡住。你造出了第一个死锁。

**任务 2：用 std::lock 安全接管**
修改 `DangerousTransfer` 函数：
```cpp
void SafeTransfer(Account& from, Account& to, int amount) {
    // 1. 一次性安全锁住两个互斥量，绝不死锁
    std::lock(from.mtx_, to.mtx_);
    
    // 2. 将已经上好锁的 mutex 交给 unique_lock 管理生命周期 (RAII)
    // std::adopt_lock 告诉 unique_lock: "锁已经拿到了，你只负责在析构时 unlock 就行"
    std::unique_lock<std::mutex> lock1(from.mtx_, std::adopt_lock);
    std::unique_lock<std::mutex> lock2(to.mtx_, std::adopt_lock);
    
    from.balance_ -= amount;
    to.balance_ += amount;
    std::cout << "Transfer complete." << std::endl;
}
```
替换 `main` 里的调用，再次运行。秒出结果，死锁解除！

---

## Day 3: 顺序容器迭代器失效 (std::vector)

### 🎯 知识点深度剖析：为什么底层的内存搬移会让你万劫不复？

在 C++ 里，`std::vector` 和 `std::string` 是最常用的容器。它们的底层是**连续的一整块内存**。
当你不断地往 `vector` 里 `push_back` 数据时，如果当前申请的内存不够用了（`size == capacity`），`vector` 会做什么？
它会在堆上**另外寻找一块更大的连续内存**（通常是原来的 1.5 倍或 2 倍），把老数据全部拷贝/移动到新内存去，然后把老内存 `delete` 掉。

这个时候，惊悚的事情发生了：如果你在扩容之前，用一个指针（或者引用、或者迭代器）指向了 `vector` 里的某个元素。一旦发生了扩容，那个老内存就被释放了，你的指针立刻变成了**野指针/悬垂引用（Dangling Reference）**！
在单线程里，这可能引发莫名其妙的数据乱码；而在多线程里，一个线程拿着元素的引用，另一个线程偷偷 push_back 触发了扩容，前一个线程去读的时候，系统会直接赏你一个 Segmentation Fault 崩溃退出。

#### 📚 老兵推荐阅读（理论补强）
1. **cppreference 官方文档**：[Iterator invalidation](https://en.cppreference.com/w/cpp/container#Iterator_invalidation)。仔细研读那张大表，这是所有高级工程师脑子里必须有的索引。重点看 `vector` 和 `deque` 发生插入操作时的行为。
2. **《Effective Modern C++》 Item 16**：看看如何通过 `std::move` 甚至 `noexcept` 的移动构造函数，让 vector 扩容时的拷贝变成高效的移动（前提是不抛异常）。

### 🏆 学到什么水平才算通关？
把 `vector` 的扩容机制刻在骨子里。只要在代码里看到“保存了一个容器内部元素的指针或引用”，立刻条件反射地去检查：“接下来有任何可能修改这个容器结构的操作吗？”。如果有，那就绝不能保存引用，老老实实保存索引（Index）。

### 💻 详细编码实操指南

**任务 1：制造一次极其隐蔽的内存踩踏**
新建 `week01/day03.cpp`：
```cpp
#include <iostream>
#include <vector>

int main() {
    std::vector<int> vec;
    vec.reserve(1); // 故意让容量极其有限
    vec.push_back(42);
    
    // 拿到第一个元素的引用。此时 capacity=1, size=1
    int& first_element_ref = vec[0];
    
    std::cout << "Before push: " << first_element_ref << std::endl;
    
    // 致命打击：再次 push_back 会触发扩容，底层内存搬家！
    vec.push_back(99); 
    
    // 此时 first_element_ref 已经指向了被释放的垃圾内存！
    // 强行打印它，有时候是 42(碰巧没被覆盖)，有时候是垃圾值，如果是对象甚至会崩溃。
    std::cout << "After push: " << first_element_ref << std::endl;
    
    return 0;
}
```

**任务 2：用 ASan 把它揪出来**
在 `CMakeLists.txt` 里加目标 `day03`，并且**务必开启 Day 2 学过的 AddressSanitizer (`-fsanitize=address`)**。
编译运行。
**屏幕现象**：ASan 会无情地打出 `ERROR: AddressSanitizer: heap-use-after-free`（使用了已经被释放的堆内存）。并精确指出在 `std::cout << first_element_ref` 这一行引发了血案。

这就是企业开发中极难排查的“迭代器失效 Bug”的缩影。规避方案：如果知道最终大小，提前 `reserve()`；或者存储索引下标（如 `int index = 0`）而不是指针/引用。

---

## Day 4: 关联容器失效与并发安全伪命题 (std::map)

### 🎯 知识点深度剖析：节点容器就安全了吗？

昨天我们知道 `vector` 插入元素会导致别的元素引用失效。
那 `std::map` 或 `std::list` 呢？它们的底层不是连续内存，而是散落在各处的节点（红黑树节点或链表节点）。
所以，向 `map` 中插入一个新节点，或者删除一个其他节点，**绝对不会**导致已存在节点的内存被搬家，因此**已存在节点的引用和迭代器永远不会失效**。

这是一个非常好的特性。但是，有些菜鸟会因此产生一个**致命的错觉**：“既然内存不搬家，那多线程下，我一个线程在读 `map[A]` 的数据，另一个线程偷偷往 `map` 里插入新数据 `map[B] = 1`，只要我没读同一个 Key，是不是就不用加锁了？”

**大错特错！**
因为 `map` 底层是红黑树！当另一个线程插入新节点时，虽然老节点的内存地址没变，但是为了维持树的平衡，它会触发树的旋转（Tree Rotation）。节点的 `left_child`、`right_child` 和 `parent` 指针会被疯狂修改。如果你此时正在遍历 `map`，你的迭代器可能会顺着一个正在被修改的指针，直接飞到了垃圾内存里，导致死循环或者立刻崩溃（Segfault）。

#### 📚 老兵推荐阅读（理论补强）
1. **CppCoreGuidelines**：[CP.2: Avoid data races](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#cp2-avoid-data-races)。理解什么是 Data Race。
2. 记住一句铁律：**STL 所有的标准容器，都不是线程安全的！**（除了 C++11 明确规定的少数例外，比如多个线程同时对 `shared_ptr` 的拷贝）。只要有哪怕**一个**线程可能对容器进行写操作（插入、删除、修改元素），所有其他线程（哪怕只是纯读）都必须加锁同步！

### 🏆 学到什么水平才算通关？
面试时，能精准回答出：“`vector` 插入会导致其他元素迭代器失效，而 `map/list` 不会”。同时能紧接着补充：“但这只针对单线程！在多线程下，对 `map` 的读写并发依然会因为底层数据结构（如树指针）的改变导致严重的数据竞争，必须加锁”。

### 💻 详细编码实操指南

**任务 1：用 TSan 抓获并发读写 map 的暴行**
新建 `week01/day04.cpp`：
```cpp
#include <iostream>
#include <map>
#include <thread>
#include <string>

std::map<int, std::string> g_map;

void ReaderThread() {
    for (int i = 0; i < 10000; ++i) {
        // 疯狂遍历读取，以为不修改就很安全
        for (const auto& kv : g_map) {
            (void)kv.second; // 假装读取
        }
    }
}

void WriterThread() {
    for (int i = 0; i < 1000; ++i) {
        // 疯狂插入新节点，触发底层红黑树旋转
        g_map[i] = "value";
    }
}

int main() {
    g_map[-1] = "init"; // 初始化一个节点
    
    std::thread t1(ReaderThread);
    std::thread t2(WriterThread);
    
    t1.join();
    t2.join();
    
    std::cout << "Done." << std::endl;
    return 0;
}
```
将目标加入 CMake，并**务必开启 ThreadSanitizer (`-fsanitize=thread`)**（记得关闭之前的 ASan）。
运行程序，TSan 会立刻报警 `WARNING: ThreadSanitizer: data race`。它抓到了你在 `ReaderThread` 遍历 `__rb_tree` 节点的同时，`WriterThread` 正在修改树节点的指针。

**任务 2：修复它**
引入 `std::mutex`，并在 `ReaderThread` 和 `WriterThread` 内部的最外层加上 `std::lock_guard`。再次运行，验证 TSan 警告消失。

---

## Day 5: 验收与“失效规则”速查表沉淀

### 🎯 知识点深度剖析：好记性不如烂笔头

今天是本周的验收日。这周我们接触了 C++ 开发中最容易导致崩溃的两大根源（无保护并发与底层内存重分配）。高级工程师之所以 Bug 少，是因为他们在写代码的瞬间，脑子里就已经浮现出了这块内存的生命周期变化。

你需要把这周学到的东西，浓缩成自己的“肌肉记忆”。

### 💻 详细编码实操指南

**任务 1：整理并背诵 STL 失效规则表**
在你的 `week01.md` 笔记的末尾，默写或整理出以下表格（面试必考，请务必理解而非死记）：

| 容器类型 | 代表容器 | 插入元素导致迭代器/引用失效的情况 | 删除元素导致迭代器/引用失效的情况 |
| :--- | :--- | :--- | :--- |
| **连续内存** | `vector`, `string` | **扩容时全部失效**。未扩容时，插入点之后的元素失效。 | 被删除点及其之后的元素全部失效。 |
| **分段连续** | `deque` | **全部失效** (极少数特例如两端插入仅迭代器失效，引用有效)。 | **全部失效** (除头尾删除的特例)。 |
| **节点容器(树)** | `map`, `set` | **绝不失效**（内存不搬家）。 | **仅被删除的那个元素失效**。 |
| **节点容器(链表)**| `list` | **绝不失效**。 | **仅被删除的那个元素失效**。 |
| **哈希容器** | `unordered_map` | **Rehash(扩容)时，迭代器全部失效**，但**引用不失效**。 | **仅被删除的那个元素失效**。 |

**任务 2：本周工程验证**
把本周所有的 `day01.cpp` 到 `day04.cpp` 代码清理干净（把引发 Bug 的代码注释放到旁边，把加了锁的安全代码作为最终执行代码）。
确保使用 `cmake --build build` 一次性无警告通过（满足 `-Werror`）。

**任务 3：提交 Git**
执行：
```bash
git add .
git commit -m "Week 01: 并发锁地基与 STL 内存失效陷阱踩坑完毕"
```

这周你干得很棒，真正理解了底层的内存搬移机制。下周，我们要在这个基础上，利用锁和“条件变量”，手写工业界最核心的基础组件：**阻塞队列（BlockingQueue）**。周末愉快！

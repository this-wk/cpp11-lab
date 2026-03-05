# Week 00：环境与训练场搭建（磨刀不误砍柴工）

> **来自老工程师的嘱托**：
> 很多新人刚学 C++，上来就抱着《C++ Primer》啃语法，或者直接打开 LeetCode 刷题。结果到了公司，拿到一个几十万行的真实项目时，连怎么把代码编译过去、怎么排查一个诡异的“段错误（Segmentation Fault）”、怎么证明自己的代码比别人的快，都毫无头绪。
> 
> 在工业界，**工程能力往往比单纯的语法知识更重要**。我们绝对不会用记事本写完代码然后敲 `g++ main.cpp` 来跑程序，也不会用 `printf("here1")` 去找内存 Bug。
> 
> 本周我们**一行具体的业务逻辑都不写**。这 5 天，我手把手带你搭建一个企业级的现代 C++ 训练场。
> 每天 2 个小时，你需要静下心来。把下面的每一段文字当成我们在工位上的 Code Review 探讨。当你走完这周，你的代码将拥有：自动化构建（CMake）、内存与线程的实时雷达（Sanitizers）、性能分析显微镜（perf）以及自动化测试防线（GTest）。这套脚手架，将是你未来 12 周甚至以后职业生涯的坚实底座。

---

## Day 1: 现代 C++ 编译体系搭建 (CMake)

### 🎯 知识点深度剖析：为什么我们要抛弃手敲 g++ 和 Makefile？

C++ 是一门编译型语言，而且它的编译模型非常古老。一个 `.cpp` 文件变成你能双击运行的程序，要经历：**预处理（展开宏和头文件） -> 编译（变成汇编） -> 汇编（变成机器码 .o 文件） -> 链接（把所有的 .o 文件和第三方库绑定在一起）**。

如果你只有一个 `main.cpp`，敲一句 `g++ main.cpp -o app` 确实很简单。但是，假设你的项目有 50 个文件，分散在不同的目录里，还引用了外部的日志库和网络库，你该怎么敲命令？
以前的老前辈们用 `Makefile`，但那东西语法极其晦涩（比如必须用 Tab 缩进而不能用空格，无数人在此折戟），而且它很难做到跨平台（在 Windows 上跑不起来）。

这就是 **CMake** 诞生的原因。CMake 不是编译器，它是一个**“构建系统的生成器”**。你用一种相对人类可读的语法写一份 `CMakeLists.txt`（相当于建筑图纸），告诉它“我有个项目叫 A，包含文件 B 和 C，需要 C++11 标准”。CMake 会根据你的操作系统，自动帮你生成复杂的 `Makefile`（Linux 下）或者 `Visual Studio 解决方案`（Windows 下）。它是目前 C++ 工业界绝对的统治者，没有任何一家大厂不用它。

同时，作为一个严谨的工程师，我必须强迫你养成一个习惯：**对编译警告怀有敬畏之心**。
千万不要觉得“只要能编译通过就行了”。很多致命的 Bug（比如变量未初始化、类型隐式截断引发的数据丢失）在编译阶段编译器就已经看出来了，只是它以“警告（Warning）”的形式输出，而很多人选择忽略。
今天我们要开启三大参数：
- `-Wall`：开启几乎所有常用的警告。
- `-Wextra`：开启 `-Wall` 漏掉的一些额外警告。
- `-Werror`：**这是区分新手和老手的试金石！** 它把所有警告直接视为编译错误。只要有一丁点不规范，直接拒绝编译生成程序，逼着你在源头把代码写好。

#### 📚 老兵推荐阅读（理论补强）
不要去背 CMake 的字典，现代 CMake (Modern CMake) 的核心思想是 **Target-Based（基于目标）**。
1. **官方教程入门**：[CMake Tutorial](https://cmake.org/cmake/help/latest/guide/tutorial/index.html)（读完 Step 1 和 Step 2 即可，理解 Target 的概念）。
2. **进阶必读博客**：[An Introduction to Modern CMake](https://cliutils.gitlab.io/modern-cmake/)（重点看 "Variables and the Cache" 和 "Targets and Properties" 章节，理解为什么我们用 `target_compile_options` 而不是全局的 `add_compile_options`）。
3. **实体书推荐**：《Professional CMake: A Practical Guide》（Craig Scott 著）。如果未来你负责工程架构，这本书是案头必备。目前阶段，知道 CMake 是如何生成构建系统的原理即可。

### 🏆 学到什么水平才算通关？
1. **认知层面**：能向别人解释清楚“源代码 -> 预处理 -> 编译 -> 链接 -> 可执行文件”的完整链路。明白 CMake 在这个过程中扮演的是“指挥官”而不是“干活的士兵”。
2. **工程层面**：深刻理解并严格执行**“源码外构建（Out-of-source build）”**。绝不允许编译产生的中间垃圾文件（如 `.o`, `.d`）污染你的源代码目录。所有的编译产物必须乖乖呆在一个独立的 `build/` 文件夹里，想要清理环境，直接 `rm -rf build` 即可。

### 💻 详细编码实操指南（请逐行敲击，不要复制粘贴）

**任务 1：创建工程骨架**
打开你的终端，进入 `cpp11-lab` 目录，创建一个新的 `main.cpp` 文件和一个 `CMakeLists.txt` 文件。

**任务 2：编写你的第一个被严格保护的 Hello World**
在 `main.cpp` 中输入：
```cpp
#include <iostream>

int main() {
    // 故意定义一个不使用的变量，看看严格模式下会发生什么
    int unused_var = 42; 
    
    std::cout << "Day 1: CMake 构建系统就绪！" << std::endl;
    return 0;
}
```

**任务 3：编写 `CMakeLists.txt` (图纸)**
打开 `CMakeLists.txt`，照着敲并理解我的注释：
```cmake
# 1. 规定 CMake 的最低版本要求（通常 Ubuntu 默认自带的都在 3.10 以上）
cmake_minimum_required(VERSION 3.10)

# 2. 定义项目的名字，并声明这主要是一个 C++ (CXX) 项目
project(Cpp11Lab CXX)

# 3. 强制要求使用 C++11 标准。
# 这是极其重要的一步！如果不加，现在的编译器默认可能会用 C++14 或 C++17。
# 作为专项训练，我们要严守 C++11 的边界。
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# 关闭特定编译器的扩展（如 gnu++11），强制使用纯粹的 ISO c++11
set(CMAKE_CXX_EXTENSIONS OFF) 

# 4. 告诉 CMake：我要把 main.cpp 编译成一个叫做 'app' 的可执行文件
add_executable(app main.cpp)

# 5. 给 'app' 这个目标加上最严苛的编译护甲
target_compile_options(app PRIVATE -Wall -Wextra -Werror)
```

**任务 4：执行构建（体验受挫与修复）**
1. 告诉 CMake 去当前目录（`.`）找图纸，把生成的东西放到 `build` 文件夹里：
   `cmake -S . -B build`
2. 让 CMake 真正开始调用底层编译器干活：
   `cmake --build build`
3. **你会被骂的！** 编译器会报错停下，并告诉你 `error: unused variable 'unused_var' [-Werror=unused-variable]`。因为我们开了 `-Werror`，一个未使用的变量直接导致编译失败。
4. **修复它**：去 `main.cpp` 里删掉或者注释掉 `unused_var`，再次执行 `cmake --build build`。
5. 运行程序：`./build/app`。看到屏幕上的输出，你的第一天就圆满完成了。

---

## Day 2: 内存与并发诊断工具接入 (Sanitizers)

### 🎯 知识点深度剖析：为什么 C++ 程序员掉头发？

如果你以前写过 Java 或 Python，你可能习惯了语言帮你管理内存（垃圾回收 GC），你甚至可以随意访问数组，如果越界了，顶多抛个大大的 Exception，告诉你第几行出错了。
但在 C++ 里，**权力越大，责任越大**。C++ 把操作底层内存的指挥棒直接交给了你。这就导致了三大经典噩梦：
1. **内存泄漏（Memory Leak）**：你 `new` 了一块内存，用完忘了 `delete`。服务器跑了三天三夜，内存被慢慢吃光，最后 OOM（Out Of Memory）被操作系统强杀。
2. **悬垂指针（Use-After-Free）**：你把一块内存 `delete` 释放了，但是你的指针还指着那块地方。过了一会儿你又去读写它。这时候那块内存可能已经被分配给了别的对象，你这一写，直接把别人的数据篡改了。这种 Bug 发作起来毫无规律可言。
3. **缓冲区溢出（Buffer Overflow）**：你申请了 10 个元素的数组，你非要往第 11 个位置写数据。在 C++ 里，这通常**不会立即报错**！它会默默地把数组后面的内存（可能是其他重要变量或者函数返回地址）给覆盖掉。直到程序运行到后面某个时刻，突然抛出一个冰冷的 `Segmentation Fault (core dumped)`，留下你在风中凌乱。

为了对抗这些幽灵 Bug，Google 的大神们开发了一套叫做 **Sanitizers（消毒剂）** 的黑科技。
它不需要你改动任何业务代码。你只需要在编译的时候加上特定的参数，编译器就会在你代码里每一个涉及内存读写的地方，悄悄插入一段“保安代码”。如果发生越界，保安代码会立刻终止程序并打印详细的堆栈。
- **AddressSanitizer (ASan)**：内存安全局。专抓内存越界、释放后使用、内存泄漏。
- **ThreadSanitizer (TSan)**：交警大队。多线程程序里，两个线程没有加锁同时写一个变量（数据竞争 Data Race），它能立刻给你揪出来。

*(老兵忠告：ASan 和 TSan 内部实现机制冲突（它们都会劫持底层的 malloc/free 钩子），所以一次编译只能开一个。在我们的学习中，并发周之前我们常开 ASan，到了并发周我们全天候开 TSan。)*

#### 📚 老兵推荐阅读（理论补强）
要深入理解 ASan 是怎么抓到你的 Bug 的（比如它是如何使用 Shadow Memory 影子内存机制的），建议阅读以下硬核资料：
1. **Google 官方开源 Wiki**：[AddressSanitizer GitHub Wiki](https://github.com/google/sanitizers/wiki/AddressSanitizer)。重点看 "Algorithm" 章节，了解红色区域（Redzones）和影子内存。
2. **架构论文（选读）**：《AddressSanitizer: A Fast Address Sanity Checker》（USENIX ATC 2012）。这是 ASan 的原版学术论文，通读一遍能让你在面试中对内存检测的底层原理侃侃而谈。

### 🏆 学到什么水平才算通关？
必须达到**条件反射**的程度。以后只要你的程序发生了哪怕一次没有任何提示的崩溃闪退，你的第一反应绝对不应该是加 `cout` 打印去慢慢猜，而是立刻去 `CMakeLists.txt` 里打开 ASan 重新编译运行。它会像精确制导导弹一样告诉你具体是哪个文件的哪一行越了界。

### 💻 详细编码实操指南

**任务 1：故意写一段极其危险的代码**
新建一个文件 `asan_test.cpp`：
```cpp
#include <iostream>

void DoDangerousThings() {
    // 危险 1：内存泄漏。借了不还。
    int* leaked_array = new int[100];
    leaked_array[0] = 99;
    
    // 危险 2：堆溢出 (Heap Buffer Overflow)。
    // 申请了 5 个整数的空间（索引 0 到 4）。
    int* buffer = new int[5];
    // 致命错误：往不存在的第 6 个位置写数据！
    // 如果没有 ASan，这里大概率不会立刻报错，而是留下隐患。
    buffer[5] = 123; 
    
    delete[] buffer;
}

int main() {
    std::cout << "准备执行危险操作..." << std::endl;
    DoDangerousThings();
    std::cout << "如果没开 ASan，这行可能还会被打印出来呢。" << std::endl;
    return 0;
}
```

**任务 2：修改 CMakeLists.txt，挂载 ASan 护甲**
在你的 `CMakeLists.txt` 文件最底部，追加以下内容：
```cmake
add_executable(asan_test asan_test.cpp)

# 核心魔法在这里：
# -fsanitize=address 开启内存检查
# -g 必须加！只有保留了调试信息，报错时才能显示出具体的代码行号，否则只是一堆十六进制地址。
target_compile_options(asan_test PRIVATE -fsanitize=address -g -Wall -Wextra)
# 链接阶段也需要加上相同的参数
target_link_options(asan_test PRIVATE -fsanitize=address)
```

**任务 3：见证神器的威力**
1. 编译：`cmake --build build`
2. 运行：`./build/asan_test`
3. **仔细阅读屏幕**：你的屏幕应该会被一大片红色的日志填满，首行赫然写着 `ERROR: AddressSanitizer: heap-buffer-overflow`（堆缓冲溢出）。
   顺着日志往下看，找到 `WRITE of size 4 at 0x...` 下面的堆栈信息。你能清晰地看到类似 `DoDangerousThings() asan_test.cpp:13` 的字样！
   这就对了！它极其精准地指出了你在第 13 行搞砸了内存。好好品味这种有神器撑腰的安全感吧。

---

## Day 3: 性能剖析工具起步 (perf)

### 🎯 知识点深度剖析：拒绝“玄学优化”，用数据说话

到了 Day 3，你的代码已经安全了。但作为后端工程师，我们常常面临另一个灵魂拷问：“你的程序为什么这么慢？”
菜鸟排查性能问题，喜欢在代码里加时间戳：`start = now(); doSomething(); print(now() - start);`。这不仅会把原本干净的代码搞得千疮百孔，而且当一个函数里又调用了十几个子函数时，你根本无从下手。

在 Linux 工业界，**perf** 是真神。
它采用的是**“采样（Sampling）”**的思想。假设你怀疑某个程序运行慢，perf 就像一个以每秒 99 次频率疯狂按快门的摄影师。程序在 CPU 上狂奔，perf 不断地打断它，看一眼 CPU 此刻正在执行哪一行代码。
跑了一段时间后，perf 洗出了几万张照片。一统计发现：竟然有 80% 的照片里，CPU 都在执行一个叫 `std::string::operator=` 的字符串拷贝函数。这就不叫玄学了，这叫铁证如山，毫无疑问字符串拷贝就是你的性能瓶颈（热点，Hotspot）。

*老兵忠告*：要让 perf 分析出人类能看懂的函数名，编译时有两个前提：
1. 必须开启编译器优化（比如 `-O2` 或 `-O3`）。如果不开优化，编译器会生成大量冗余的汇编指令，测出来的性能瓶颈是不真实的。
2. **必须保留调试符号 `-g`**。否则你拍到的照片里，全是类似 `0x4012bc` 这样的内存地址，没有函数名。另外，加上 `-fno-omit-frame-pointer` 会帮助 perf 更完美地还原函数调用链（Call Graph）。

#### 📚 老兵推荐阅读（理论补强）
在性能剖析领域，前 Netflix 的高级性能架构师 Brendan Gregg 是绝对的神。
1. **必看神贴**：[perf Examples by Brendan Gregg](https://www.brendangregg.com/perf.html)。通读这篇文章，看看大师是如何用一行行命令把系统扒光的。
2. **火焰图（Flame Graphs）**：也是由 Brendan Gregg 发明的。当你觉得 `perf report` 终端里的文本不够直观时，一定要去了解一下什么是 [Flame Graphs](https://www.brendangregg.com/flamegraphs.html)。面试时说你会用火焰图找瓶颈，面试官会觉得你非常有经验。
3. **实体书推荐**：《性能之巅：洞悉系统、企业与云计算》（Systems Performance）。工作后必看。

### 🏆 学到什么水平才算通关？
彻底摒弃靠“猜”来优化代码的恶习。能够熟练地针对一个 Release 版本的二进制文件进行 `perf record` 抓取数据，并通过 `perf report` 找出消耗 CPU 周期最多的前三个函数。

### 💻 详细编码实操指南

**任务 1：编写一个“磨洋工”的性能瓶颈代码**
新建 `perf_test.cpp`：
```cpp
#include <string>
#include <vector>
#include <iostream>

// 这是一个极其糟糕的函数设计。
// 我们在循环内部不断生成巨大的字符串，并把它推入 vector。
// 这会引发海量的内存动态分配（malloc）和字符串深度拷贝（memcpy）。
void HeavyComputation() {
    std::vector<std::string> vec;
    for (int i = 0; i < 500000; ++i) {
        // 刻意制造一个长字符串以阻断短字符串优化(SSO)
        std::string s = "Performance_Testing_String_Copy_Is_Extremely_Slow_If_Not_Careful_Or_Optimized";
        vec.push_back(s); 
    }
}

int main() {
    std::cout << "开始高负载计算，请稍候..." << std::endl;
    HeavyComputation();
    std::cout << "计算完成。" << std::endl;
    return 0;
}
```

**任务 2：在 CMake 中配置 Release 性能测试目标**
在 `CMakeLists.txt` 中添加：
```cmake
add_executable(perf_test perf_test.cpp)
# 性能测试配置：-O2 开启高级优化，-g 保留函数名符号，-fno-omit-frame-pointer 帮助 perf 更好地回溯调用栈
target_compile_options(perf_test PRIVATE -O2 -g -fno-omit-frame-pointer -Wall -Wextra)
```

**任务 3：给你的程序做一次全身体检**
1. 编译代码：`cmake --build build`
2. **开始采样**（必须在 Linux 终端下执行）：
   敲入命令：`perf record -g ./build/perf_test`
   *(注：如果此时终端提示权限不足或 `perf_event_paranoid` 报错，说明 Linux 内核限制了普通用户的性能采集权限。你可以临时执行 `sudo sysctl -w kernel.perf_event_paranoid=-1` 来开放权限，然后再跑一遍上面的命令。)*
3. 等待程序运行结束打印出“计算完成”。此时当前目录下会生成一个隐形的宝藏文件：`perf.data`。
4. **查看体检报告**：
   敲入命令：`perf report`
   终端会变成一个交互式界面（按 q 退出）。你可以按方向键上下移动。你应该能赫然看到占据绝大部分百分比的函数调用，比如 libc 的 `malloc`/`free` 或者 `std::string` 相关的操作。这就为你日后的优化指明了唯一的方向。

---

## Day 4: 单元测试框架接入 (GoogleTest)

### 🎯 知识点深度剖析：拿什么证明你的代码没改坏？

初学者验证自己写的函数对不对，习惯于在 `main` 函数里写一堆 `std::cout`，然后用肉眼比对控制台的输出结果。
等你工作了，你要写一个复杂的解析器，它有 20 种边界条件；两个月后，产品经理加了新需求，你改了底层的核心逻辑。你怎么保证这 20 种边界条件依然正确？难道你要重新跑一遍程序，用肉眼再把日志看 20 遍吗？如果你忘了测某一种情况，导致系统上线后崩溃，这个锅谁背？

**自动化单元测试（Unit Testing）**就是写代码来测试代码。每次修改完逻辑，跑一遍单测，只要全是绿灯（Passed），你就可以安心下班。这不仅是验证正确性，更是建立**对历史代码重构的自信心**。

**GoogleTest (GTest)** 是 C++ 工业界最普及的单测框架。它的核心逻辑是：
你准备好输入数据，调用你的函数拿到输出，然后用宏**断言（Assert）**输出是否等于你的期望值。
- `EXPECT_EQ(A, B)`：期望 A 等于 B。如果不等，报错，**但测试继续往下跑**。
- `ASSERT_EQ(A, B)`：期望 A 等于 B。如果不等，说明发生了极其致命的错误，比如对象都没创建成功，**立即终止当前这个测试用例**。

今天我们引入 GTest 的方式非常现代。我们不用去系统里 `apt-get install` 搞脏系统环境。我们将使用 CMake 的魔法 `FetchContent`：当你编译项目时，CMake 自动去 Github 帮你把 GTest 的源码拉下来，编译成库供你使用。这种体验极其丝滑。

#### 📚 老兵推荐阅读（理论补强）
不用看别的，只看 Google 官方的 Primer 就足够了：
1. **官方入门指南**：[GoogleTest Primer](https://google.github.io/googletest/primer.html)。熟读这篇文章，掌握 `EXPECT_*` 和 `ASSERT_*` 的区别，以及如何使用 Test Fixtures (通过继承 `::testing::Test` 来复用 Setup 和 Teardown 逻辑)。
2. **测试驱动开发思维**：可以了解一下 TDD (Test-Driven Development) 的思想：先写测试用例（此时必然运行失败），然后再写业务代码让测试变绿。

### 🏆 学到什么水平才算通关？
心中牢记测试的 **3A 原则**：
- **A**rrange（准备：初始化数据和上下文）
- **A**ct（执行：调用被测的业务函数）
- **A**ssert（断言：验证返回结果或对象状态）
彻底告别用 `main` 函数充当测试入口的土办法。

### 💻 详细编码实操指南

**任务 1：用 CMake 魔法自动下载集成 GTest**
打开 `CMakeLists.txt`，在 `project(Cpp11Lab CXX)` 的**下方**，加入这一大段魔法咒语：
```cmake
# 引入 CMake 内置的 FetchContent 模块
include(FetchContent)

# 告诉 CMake 去哪里下载 GTest（我们锁定 1.14.0 稳定版，稳定压倒一切）
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
)
# 为了避免 Windows 平台下的动态库冲突，加上这句保护
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
# 施放魔法：下载并使其可用
FetchContent_MakeAvailable(googletest)

# 启用 CMake 的 CTest 测试框架总开关
enable_testing()
```

**任务 2：编写被测业务代码（我们写个最简单的加法）**
新建文件 `math_utils.h`：
```cpp
#pragma once

// 一个极其复杂的企业级加法核心算法 (开玩笑的)
inline int Add(int a, int b) { 
    return a + b; 
}
```

**任务 3：编写单测文件**
新建文件 `test_math.cpp`。看清楚测试用例是怎么组织的：
```cpp
#include <gtest/gtest.h>
#include "math_utils.h"

// 宏 TEST(测试套件名称, 测试用例名称)
TEST(MathUtilsTest, AddPositiveNumbers) {
    // Arrange: 准备
    int a = 2, b = 3;
    
    // Act: 执行被测逻辑
    int result = Add(a, b);
    
    // Assert: 断言验证。如果不等于 5，GTest 会亮起红灯并打印详细原因。
    EXPECT_EQ(result, 5); 
}

TEST(MathUtilsTest, AddNegativeNumbers) {
    // 熟悉了之后，3A 原则可以简写在一行里
    EXPECT_EQ(Add(-1, -1), -2);
}
```

**任务 4：在 CMake 中注册你的测试**
在 `CMakeLists.txt` 最底部追加：
```cmake
# 将测试代码编译为一个独立的可执行文件
add_executable(math_tests test_math.cpp)
# 把它和 gtest 提供的主函数库链接起来（这样你都不用自己写 main 函数了！）
target_link_libraries(math_tests PRIVATE gtest_main)

# 向 CMake 注册，告诉它这是一个包含测试用例的程序
include(GoogleTest)
gtest_discover_tests(math_tests)
```

**任务 5：运行并享受绿色的喜悦**
1. 重新生成配置：`cmake -S . -B build` （因为要下载 GTest 的几兆源码，这一步可能需要十几秒，耐心等待）。
2. 编译：`cmake --build build`
3. 执行测试：进入 build 目录 `cd build`，然后执行 `ctest --output-on-failure`。
   如果一切顺利，你会看到令人极度舒适的 `100% tests passed, 0 tests failed` 的高亮绿字。你的防线建立起来了。

---

## Day 5: 基础语法避坑与总结

### 🎯 知识点深度剖析：老旧 C++ 的历史包袱，在 C++11 里如何扔掉？

在 Week 0 的最后一天，我们将修正两个新手最容易犯、也最容易在代码审查（Code Review）时被老员工喷的语法习惯。C++11 引入它们的目的，是为了把潜藏在运行时的危机，提前暴露在编译阶段。

**1. 统一初始化（列表初始化 `{}`）的“防窄化（Narrowing）”机制**
在老派 C++ 中，你可以这样写：`int x = 3.14;`。编译器会默默地把 `3.14` 截断成 `3`，这叫**隐式窄化转换**。假设这个 `3.14` 是计算出来的用户账户余额，被默默截断的后果可能是极其灾难性的，而编译器连个屁都不放。
C++11 引入了大括号初始化：`int x{3.14};`。它不仅统一了数组、结构体、类的初始化语法，最狠的是，**大括号初始化对窄化转换是零容忍的**！一旦发现可能丢失精度，直接报编译错误。它强迫你去正视并解决类型不匹配的问题。

**2. 彻底埋葬 `NULL`，拥抱 `nullptr`**
在老 C++ 的宏定义里，`#define NULL 0`。也就是说，`NULL` 在底层其实是个整数类型的 `0`。
考虑这样一种场景，你写了两个同名的重载函数：
`void doWork(int id);`
`void doWork(void* ptr);`
如果你调用 `doWork(NULL)`，你心里想的是传一个空指针进去（期望调用第二个函数）。但因为 `NULL` 本质上是整数 `0`，编译器非常聪明地帮你调用了 `doWork(int id)`！这种违背直觉的隐秘错误查起来会让人崩溃。
C++11 痛定思痛，推出了 `nullptr`。它的类型是独一无二的 `std::nullptr_t`，它是一个真正的、纯粹的指针类型，绝对不会被隐式转换为整数。它彻底消除了上面那种令人作呕的二义性。

#### 📚 老兵推荐阅读（理论补强）
现代 C++ 有一本被奉为圭臬的“圣经”，那就是 Scott Meyers 的《Effective Modern C++》。
1. **《Effective Modern C++》 Item 7**: *Distinguish between () and {} when creating objects*. （详细论述了为什么优先使用大括号初始化，以及它与 `std::initializer_list` 的爱恨情仇）。
2. **《Effective Modern C++》 Item 8**: *Prefer nullptr to 0 and NULL*. （详细论述了为什么 `nullptr` 是一项伟大的改进）。
在接下来的 12 周里，我会反复让你去阅读这本书里的特定章节。

### 🏆 学到什么水平才算通关？
从今天起，在你的代码里，**永远不再出现 `NULL` 这个词**。凡是指针判空，一律使用 `nullptr`。凡是定义基本类型变量，优先考虑使用 `{}` 进行初始化。

### 💻 详细编码实操指南

**任务 1：用代码亲身体验编译器的毒打**
新建一个 `modern_cpp_test.cpp`，照着写这段代码：
```cpp
#include <iostream>

void doWork(int) { std::cout << "调用了接收 int 的版本" << std::endl; }
void doWork(void*) { std::cout << "调用了接收 指针 的版本" << std::endl; }

int main() {
    // 实验 1：防窄化保护
    int old_style = 3.14; // 老办法：默默被截断成了 3，不报错
    std::cout << "old_style 变成了: " << old_style << std::endl;
    
    // 请尝试把下面这行代码的注释解开：
    // int new_style{3.14}; // 现代办法：直接触发编译错误！把隐患扼杀在摇篮里！
    
    // 实验 2：NULL 的陷阱
    std::cout << "传入 NULL: ";
    // 在某些严格的编译器下，这甚至会报二义性错误。如果勉强通过，往往调用的是 int 版本。
    doWork(NULL); 
    
    std::cout << "传入 nullptr: ";
    // 完美、精准、毫无争议地调用指针版本。
    doWork(nullptr); 
    
    return 0;
}
```
把这段代码加入到你的 `CMakeLists.txt` 里编译跑一下（参考前几天加可执行文件的方法），亲眼看看输出结果。

**任务 2：清理战场与代码提交 (Git)**
我们不能把编译产生的临时垃圾传到代码库里去。
1. 在项目根目录创建一个名为 `.gitignore` 的文件，填入以下内容：
   ```text
   # 忽略编译目录
   build/
   
   # 忽略 CMake 的缓存文件
   .cache/
   
   # 忽略 perf 产生的数据文件
   perf.data
   perf.data.old
   ```
2. 执行 git 魔法，把这周的心血保存下来：
   `git init`
   `git add .`
   `git commit -m "Week 0: 现代 C++ 训练场环境搭建完毕（CMake + GTest + ASan）"`

**🎉 恭喜你老弟！** 这一周你一行实际业务都没写，但你完成了菜鸟到正规军的蜕变。下周开始，我们将在这座坚不可摧的堡垒里，向 C++ 并发编程发起冲锋。周末好好休息！

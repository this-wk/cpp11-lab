# Week 03：future 与 Lambda（异步编程的现代化救赎）

> **来自老工程师的嘱托**：
> 过去两周我们一直在底层打转（锁、条件变量、队列），这些东西很强大，但写起来非常“重”。
> 
> 想象一个最常见的业务场景：你在主线程需要调用一个耗时的算法或者发起一个网络请求，你不想阻塞主线程，于是你起了一个子线程去跑。跑完之后，你**该怎么把结果拿回来**？
> 
> 在老派 C++ 里，这简直是一场灾难：你要在外面定义一个全局变量（或者传一个指针进去），配上一把 `mutex`，再配上一个 `condition_variable`。子线程算完把结果写进变量，然后 `notify`；主线程在外面 `wait`，醒了再去读。写这几十行破代码，仅仅是为了拿一个 `int` 类型的返回值！
> 
> 时代变了。C++11 引入了高级异步设施 `std::future`，配合现代 C++ 的灵魂——Lambda 表达式，我们能像写单线程代码一样，极其优雅地处理多线程的返回值和异常。
> 
> 本周的知识极其关键，因为在 Week 05 写“线程池”时，我们的线程池必须能够接收任意函数，并向用户返回一个代表未来结果的 `future`。今天，我们来打通这任督二脉。

---

## Day 1: 异步期望 (future 与 promise 的契约)

### 🎯 知识点深度剖析：单向的数据信道

把 `std::promise` 和 `std::future` 想象成一根**单向的管道**（底层称之为 Shared State 共享状态）。
- **`std::promise` 是发送端**：你把它交给干活的子线程。子线程算完后，调用 `promise.set_value(结果)`。
- **`std::future` 是接收端**：主线程自己留着。主线程调用 `future.get()`。
  - 如果这时候子线程还没算完，`get()` 会自动阻塞（就像条件变量的 wait 一样），让出 CPU。
  - 如果子线程算完了，`get()` 会立刻拿到结果并往下走。

**⚠️ 老兵血泪教训（面试必考坑点）**：
1. `future::get()` **只能调用一次**！它的底层设计是转移语义（Move），一旦你 `get()` 到了数据，这个 `future` 里的共享状态就被销毁了。如果你手贱写了两次 `get()`，第二次程序会直接抛出异常（或者产生未定义行为）。如果真的需要多个线程同时等同一个结果，请使用 `std::shared_future`。
2. `promise` 是不能拷贝的，你必须用 `std::move` 把它的所有权转移给子线程。

#### 📚 老兵推荐阅读（理论补强）
1. **《C++ Concurrency in Action》 Chapter 4.2.1-4.2.3**：系统学习 future 和 promise 的运转机制。重点看书里画的那个“通信通道”的图，理解 Shared State 在堆上是如何被 promise 和 future 共同引用的。
2. **cppreference**：查阅 `std::future_errc`，看看不正确使用 future 会抛出哪些错误（比如 `promise_already_satisfied`）。

### 🏆 学到什么水平才算通关？
彻底抛弃为了“拿子线程结果”而手写 `mutex` 和 `condition_variable` 的做法。熟练运用 `promise` 和 `future` 建立跨线程的数据桥梁。

### 💻 详细编码实操指南

**任务 1：用旧时代的土办法拿结果（反面教材）**
先在脑子里想一下，如果没有 future，你怎么拿结果？是不是得搞个共享的 `int result;` 和 `bool ready = false;`？这就需要锁。

**任务 2：用现代手法优雅地取回结果**
新建 `week03/day01.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <future>
#include <chrono>

// 子线程函数：注意这里接收的是右值引用，因为 promise 不能被拷贝
void CalculateSum(std::promise<int>&& p, int n) {
    std::cout << "[子线程] 开始埋头苦干..." << std::endl;
    int sum = 0;
    for (int i = 1; i <= n; ++i) {
        sum += i;
        // 模拟极其耗时的计算
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    std::cout << "[子线程] 算完了！通过 promise 履行契约发送结果。" << std::endl;
    // 将结果放入信道
    p.set_value(sum); 
}

int main() {
    // 1. 创建一根管道
    std::promise<int> my_promise;
    
    // 2. 从管道上拔下接收端 (future) 留在主线程
    std::future<int> my_future = my_promise.get_future();
    
    // 3. 把发送端 (promise) 强行 move 给子线程
    std::thread t(CalculateSum, std::move(my_promise), 100);
    
    std::cout << "[主线程] 任务已经交出去了，我可以干点别的事..." << std::endl;
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    
    std::cout << "[主线程] 现在我需要那个结果，调用 get() 阻塞等待..." << std::endl;
    
    // 4. 拿结果。如果子线程没算完，这里会死等。如果算完了，秒回。
    int result = my_future.get(); 
    std::cout << "[主线程] 拿到最终结果: " << result << std::endl;
    
    // 警告：这里千万不能再调一次 my_future.get()，否则立刻抛出 std::future_error！
    
    t.join();
    return 0;
}
```
把 `day01.cpp` 加入 CMake 编译并运行，体会这种解耦带来的清爽感。

---

## Day 2: 任务打包 (packaged_task 降维打击)

### 🎯 知识点深度剖析：连 promise 都不用自己写了

昨天我们发现，虽然 `promise` 很好用，但如果我们有一个已经写好的纯粹的业务函数 `int ComputeData(int a)`，为了把它放进多线程，我们还得去改这个函数的签名，让它强行塞入一个 `std::promise<int>&&` 参数，在结尾加一句 `p.set_value()`。
这种**“业务代码被多线程逻辑污染”**的做法，在架构上是丑陋的。

C++ 提供了进一步的降维打击武器：`std::packaged_task`。
它是一个极其聪明的包装器。你只要把任何一个普通函数丢给它，它在内部会自动帮你生成一个 `promise`，并且**拦截这个普通函数的 `return` 值**，自动帮你调用 `set_value()`！
也就是说，被调用的业务函数根本不知道自己在多线程环境里运行，它还是该怎么 `return` 就怎么 `return`。

#### 📚 老兵推荐阅读（理论补强）
1. **《C++ Concurrency in Action》 Chapter 4.2.4**：Saving a task for the future (使用 `std::packaged_task`)。
2. **底层原理思考**：`packaged_task` 和 `function` 很像，都是一种“类型擦除（Type Erasure）”技术。但 `packaged_task` 只能 move 不能 copy，因为内部绑定了不可拷贝的 promise 状态。

### 🏆 学到什么水平才算通关？
深刻理解 `packaged_task` 的模板签名语法 `std::packaged_task<返回类型(参数类型)>`。能熟练地把现存的普通函数包装成可提取 future 的异步任务。

### 💻 详细编码实操指南

**任务 1：用 packaged_task 包装普通函数**
新建 `week03/day02.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <future>

// 这是一个极其纯粹的业务函数，没有任何多线程和 promise 的痕迹
int PureBusinessLogic(int a, int b) {
    std::cout << "  [Task] Executing " << a << " + " << b << " in background..." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(1));
    return a + b;
}

int main() {
    // 1. 声明包装器：签名必须与被包装函数一致 (返回 int，接受两个 int)
    std::packaged_task<int(int, int)> task(PureBusinessLogic);
    
    // 2. 从任务中直接榨取出 future！
    std::future<int> fut = task.get_future();
    
    // 3. 把这个包装好的任务丢给一个新线程去跑。
    // 注意：task 必须 std::move，因为里面有 promise 状态；同时要把参数 (10, 20) 传进去
    std::thread t(std::move(task), 10, 20);
    
    std::cout << "[Main] Task submitted." << std::endl;
    
    // 4. 获取被拦截的返回值
    int res = fut.get();
    std::cout << "[Main] Result intercepted: " << res << std::endl;
    
    t.join();
    return 0;
}
```
运行观察。你发现了吗？多线程的恶心逻辑全被 `packaged_task` 吸走了，业务函数保持了极致的干净。

---

## Day 3: Lambda 与闭包陷阱（Dangling References 悬垂引用）

### 🎯 知识点深度剖析：C++ 程序员的头号杀手

C++11 引入了 Lambda 表达式，它极其方便，让我们可以把一小段逻辑直接塞给子线程。
Lambda 表达式的本质，是编译器在底层帮你生成了一个匿名的、重载了 `operator()` 的类。中括号 `[]` 里的捕获列表，其实就是这个匿名类的成员变量。

**致命陷阱来了：**
如果你写了 `[&]`（按引用捕获所有局部变量），或者 `[&name]`。
这意味着，Lambda 对象内部仅仅保存了一个底层指针，指向了当前栈帧（Stack Frame）里的那个局部变量。
如果你把这个 Lambda 扔给了一个子线程，主线程的函数立刻执行完毕返回，主线程的栈帧被销毁（Pop），局部变量随之灰飞烟灭。
而此时，子线程里的 Lambda 还在吭哧吭哧运行，当它通过引用去读取那个变量时——**恭喜你，读取了被释放的栈内存，野引用（Dangling Reference）引发段错误崩溃！**

#### 📚 老兵推荐阅读（理论补强）
1. **《Effective Modern C++》 Item 31**: *Avoid default capture modes*. （神作！极其详尽地解释了为什么 `[&]` 会导致悬垂引用，甚至连 `[=]` 都有可能因为隐式捕获了 `this` 指针而导致类被销毁后的悬垂指针，建议逐字研读）。

### 🏆 学到什么水平才算通关？
在多线程、异步回调的环境下，**严禁使用 `[&]` 捕获局部变量**。永远、始终、必须明确地按值拷贝 `[=]`，或者显式指定要拷贝的变量。如果变量太大不能拷贝，用智能指针包裹后移动捕获 `[ptr = std::move(ptr)]`（这是 C++14 的语法，C++11 可以用 bind 或结构体过渡）。

### 💻 详细编码实操指南

**任务 1：制造一场惨烈的悬垂引用崩溃**
新建 `week03/day03.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <string>
#include <chrono>

std::thread g_thread;

void FireAndForgetBadly() {
    // 这是一个位于函数局部栈上的变量
    std::string local_str = "这是一个极其重要的用户订单数据，绝对不能丢！";
    
    // 危险：使用 [&] 或者 [&local_str] 按引用捕获！
    g_thread = std::thread([&local_str]() {
        // 故意睡一会，保证外面的 FireAndForgetBadly 函数先执行完毕退出
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
        // 灾难发生：试图访问已经被销毁的栈内存！
        std::cout << "[后台线程] 尝试读取数据: " << local_str << std::endl;
    });
    
    std::cout << "[主函数] FireAndForgetBadly 执行完毕，局部变量 local_str 即将被销毁！" << std::endl;
}

int main() {
    FireAndForgetBadly();
    
    // 主线程等一会，给后台线程充分的崩溃时间
    std::this_thread::sleep_for(std::chrono::seconds(1));
    
    if(g_thread.joinable()) g_thread.join();
    std::cout << "Done." << std::endl;
    return 0;
}
```

**任务 2：用 ASan 抓捕元凶并修复**
将目标加入 CMake，并挂载 `-fsanitize=address`。
运行它！
**屏幕现象**：大概率打印出类似乱码的内容，如果你开了 ASan，会直接抛出极其恐怖的红字：`ERROR: AddressSanitizer: stack-use-after-scope`（使用了退出作用域后的栈内存）！

**修复它**：
把 `[&local_str]` 改成 `[local_str]`（按值拷贝）。
这会触发一次字符串的拷贝构造，当子线程运行时，它拥有的是自己那份独立的数据副本。再次运行，一切安好。
*（记住这个血的教训。在异步编程里，不知道如何处理生命周期时，宁可多一次拷贝，也绝对不要传引用。）*

---

## Day 4: 函数对象包装 (std::function 与 类型擦除)

### 🎯 知识点深度剖析：怎么把所有类型的函数塞进同一个队列？

回顾我们的最终目标：在 Week 05 写一个线程池。
线程池内部必须要有一个队列（我们上周写的 `BoundedBlockingQueue`）来存放外面丢进来的任务。
**问题来了：这个队列的类型 `T` 应该是什么？**

用户丢进来的任务千奇百怪：
- 可能是无参函数 `void f()`
- 可能是带参函数 `int add(int, int)`
- 可能是 Lambda 表达式
- 可能是类的成员函数

我们不可能为每一种函数签名去写一个队列。我们需要一种终极容器，能把所有“可调用的东西（Callable）”全部塞进去。这就是 **`std::function`**。
它是 C++ 提供的“类型擦除”魔术盒。通常我们把所有的任务，通过 Lambda 闭包捕获参数的方式，强制包装成统一的无参无返回值签名：`std::function<void()>`。

#### 📚 老兵推荐阅读（理论补强）
1. **《Effective Modern C++》 Item 32**: *Use init capture to move objects into closures*. （学习如何在 C++14 里用移动捕获来优化性能，虽然我们以 C++11 为主，但理念必须懂）。
2. **思考**：`std::function` 是有代价的。如果它包装的 Lambda 体积太大（比如捕获了一大堆变量），它会在底层悄悄触发一次 `new` 操作（堆内存分配）。这叫“小对象优化失败（SSO failure）”。

### 🏆 学到什么水平才算通关？
能够手写出一个泛型的包装器函数：接收任意签名的函数和任意数量的参数，通过 `std::bind` 或 Lambda 将其打包成 `std::function<void()>`，并最终返回一个 `future` 给调用者。这正是线程池 `enqueue` 函数的绝对核心。

### 💻 详细编码实操指南

**任务 1：手撕万能任务打包器**
这是本周最烧脑的一段代码，大量使用了 C++11 的可变参数模板（Variadic Templates）和完美转发（Perfect Forwarding）。
新建 `week03/day04.cpp`：
```cpp
#include <iostream>
#include <functional>
#include <future>
#include <thread>
#include <memory>

// 这个函数就是你未来线程池的 submit 接口的雏形
template<class F, class... Args>
auto WrapTask(F&& f, Args&&... args) 
    -> std::future<typename std::result_of<F(Args...)>::type> 
{
    // 1. 推导出原函数的返回值类型 (比如 int)
    using return_type = typename std::result_of<F(Args...)>::type;

    // 2. 将原函数和参数绑定成一个无参的 packaged_task
    // 注意：我们将 packaged_task 扔进了一个 shared_ptr 里。
    // 为什么？因为 std::function 要求它包装的对象必须是“可拷贝的(CopyConstructible)”。
    // 而 packaged_task 是只支持移动(Move-only)的！这是一个老 C++11 的恶心坑点。
    // 用 shared_ptr 包裹后，指针本身是可以拷贝的。
    auto task = std::make_shared<std::packaged_task<return_type()>>(
        std::bind(std::forward<F>(f), std::forward<Args>(args)...)
    );

    // 3. 从任务里榨取 future
    std::future<return_type> res = task->get_future();

    // 4. 将其包装成最终的 std::function<void()> 无参大铁盒
    std::function<void()> void_func = [task]() {
        (*task)(); // 执行真正的任务
    };

    // 5. 模拟放进队列并被工作线程执行
    std::cout << "[包装器] 任务已包装为统一签名 std::function<void()>" << std::endl;
    std::thread worker(void_func);
    worker.detach(); // 模拟后台执行

    // 6. 返回 future 给用户
    return res;
}

int MyComplexMath(int a, double b, std::string prefix) {
    std::cout << prefix << ": " << a * b << std::endl;
    return a * b;
}

int main() {
    // 我们把一个带有复杂参数的函数，极其优雅地丢了进去
    std::future<int> fut = WrapTask(MyComplexMath, 10, 3.14, "Calculate Result");
    
    // 主线程照常拿结果
    std::cout << "[主线程] Got returned future. Waiting for value..." << std::endl;
    std::cout << "[主线程] Value is: " << fut.get() << std::endl;
    
    // 防止主线程立刻退出
    std::this_thread::sleep_for(std::chrono::milliseconds(100)); 
    return 0;
}
```
**仔细啃透这段代码！** 搞懂了 `std::bind`、可变参数包展开 `...`、以及 `std::result_of`，你的现代 C++ 模板功底就上了一个大台阶。

---

## Day 5: 异常的跨线程传播与本周验收

### 🎯 知识点深度剖析：当子线程炸了，主线程怎么活下来？

假设你用 `std::thread` 开了一个子线程处理网络包。如果在这个子线程里，你的代码抛出了一个异常（比如 `std::invalid_argument`），并且你没有在子线程内部写 `try-catch`。
猜猜会发生什么？
C++ 标准规定：只要有未被捕获的异常逃逸出线程的顶层函数，程序将**立刻调用 `std::terminate()` 强杀整个进程**！
你辛辛苦苦写的服务器，因为一个不起眼的子线程抛了个异常，直接全盘崩溃。

但这周我们学了 `future`，奇迹出现了。
如果一个被 `packaged_task` 或 `promise` 管理的后台任务抛出了异常，这个异常**不会导致进程崩溃**！它会被底层的共享状态（Shared State）捕获，然后像保存普通数据一样，把这个异常保存在通道里。
当主线程调用 `future.get()` 试图获取数据时，这个被保存的异常会在 `get()` 的内部**重新抛出（Rethrow）**。这就极其优雅地把异步线程的崩溃，转化为了主线程里一个普普通通的 `try-catch`。

### 🏆 学到什么水平才算通关？
必须牢记子线程抛异常的毁灭性后果。在设计任何多线程应用时，要么在子线程的执行体最外层铺设铁桶般的 `catch(...)`，要么使用 `future` 机制将异常搬运回主线程集中处理。

### 💻 详细编码实操指南

**任务 1：体验 future 对异常的魔法搬运**
新建 `week03/day05.cpp`：
```cpp
#include <iostream>
#include <thread>
#include <future>
#include <stdexcept>

// 一个一定会抛出异常的恶劣函数
int RiskyCalculation(int a, int b) {
    std::cout << "[Worker] 开始计算..." << std::endl;
    if (b == 0) {
        // 故意抛出除零异常
        throw std::runtime_error("Fatal Error: Division by zero in worker thread!");
    }
    return a / b;
}

int main() {
    std::packaged_task<int(int, int)> task(RiskyCalculation);
    std::future<int> fut = task.get_future();
    
    // 传 0 进去，故意引爆子线程
    std::thread t(std::move(task), 10, 0);
    
    std::cout << "[Main] 子线程在干活，主线程等待结果..." << std::endl;
    
    try {
        // 见证奇迹的时刻：子线程抛出的异常，从这里的 get() 爆了出来！
        int result = fut.get();
        std::cout << "[Main] 结果是: " << result << std::endl;
    } 
    catch (const std::exception& e) {
        // 成功拦截子线程的崩溃，系统安然无恙！
        std::cerr << "[Main] 捕获到了来自子线程的异常: " << e.what() << std::endl;
    }
    
    t.join();
    std::cout << "[Main] 系统稳定退出，没有 crash。" << std::endl;
    return 0;
}
```
编译并运行。看着主线程安稳地打出错误日志而不是 `core dumped`，这就叫企业级的健壮性。

**任务 2：清理与提交 (Git)**
整理所有的代码到 CMake 中确保无警告编译。将本周核心心法整理进你的 `week03.md` 笔记顶部，然后执行：
```bash
git add .
git commit -m "Week 03: 掌握 future、packaged_task 与 Lambda 闭包生命周期坑点"
```

下周，我们将啃下 C++ 并发里另一块极难啃的骨头：多线程下的智能指针（`shared_ptr` 的爱与恨），同时给我们的项目接入高颜值的日志系统 `fmt/spdlog`。周末愉快！

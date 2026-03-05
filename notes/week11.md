# Week 11：STL 强化与现代 C++ 补漏（写出优雅的代码）

> **来自老工程师的嘱托**：
> 过去十周，我们在并发和网络的泥潭里摸爬滚打，追求的是“不死”和“快”。
> 但在企业开发中，代码是写给人看的，只是顺便让机器执行。如果你写出来的代码虽然跑得快，但满篇都是 `std::vector<std::map<std::string, int>>::const_iterator it = ...` 这种又臭又长的类型，或者几百行的原始 `for` 循环，你的同事在 Code Review 时是会抓狂的。
> 
> 这周我们不讲架构，我们来“洗代码”。
> 现代 C++（C++11/14）引入了大量能让代码变得极其优雅的特性和算法。把这周的东西掌握好，你的代码会散发出一股浓浓的“高级感”。

---

## Day 1: 类型推导的艺术与陷阱 (`auto` 与 `decltype`)

### 🎯 知识点深度剖析：`auto` 不是万能药

`auto` 是 C++11 最受欢迎的特性。它不仅能少敲键盘，更重要的是能**防止隐式的类型转换导致性能下降**。
比如 `for (const std::pair<std::string, int>& p : my_map)`，如果你的 Map 是 `std::map<std::string, int>`，你以为没问题？
错！Map 内部存的是 `std::pair<const std::string, int>`！因为你漏写了 `const`，编译器会在每次循环时，把节点里的值**深拷贝**成一个你指定的临时 `pair`，性能直接炸裂。
如果写成 `for (const auto& p : my_map)`，完美避坑。

**但 `auto` 也有致命陷阱：它默认会剥离掉“引用（Reference）”和“常量（const）”属性！**

#### 📚 老兵推荐阅读（理论补强）
1. **《Effective Modern C++》 Item 1, 2, 5, 6**: 关于模板类型推导和 `auto` 推导的规则，尤其是 Item 2 讲述 `auto` 推导大括号初始化 `{}` 的怪异行为。

### 💻 详细编码实操指南

**任务 1：体验 `auto` 丢失引用导致的灾难**
新建 `week11/day01_auto_trap.cpp`：
```cpp
#include <iostream>
#include <vector>
#include <string>

class HeavyObject {
public:
    HeavyObject() = default;
    HeavyObject(const HeavyObject&) { std::cout << "  [警告] 发生了极其昂贵的深拷贝！\n"; }
    void Modify() { data_ += "_mod"; }
    std::string data_ = "base";
};

class DataManager {
public:
    HeavyObject& GetObject(int index) { return objects_[index]; }
private:
    std::vector<HeavyObject> objects_{1}; // 存了 1 个元素
};

int main() {
    DataManager manager;

    std::cout << "--- 菜鸟写法 ---\n";
    // 致命错误 1：原本 GetObject 返回的是引用，但 auto 强行剥离了引用！
    // obj 变成了一个全新的局部变量，发生深拷贝！
    auto obj = manager.GetObject(0); 
    obj.Modify(); // 修改的是局部副本
    std::cout << "原数据是否被修改？ " << manager.GetObject(0).data_ << "\n"; // 输出依然是 "base"

    std::cout << "\n--- 老兵写法 ---\n";
    // 正确：显式加上引用符号！
    auto& ref_obj = manager.GetObject(0);
    ref_obj.Modify();
    std::cout << "原数据是否被修改？ " << manager.GetObject(0).data_ << "\n"; // 输出 "base_mod"

    return 0;
}
```
运行观察。牢记：当你想要持有对象的引用时，绝不能只写 `auto`，必须写 `auto&` 或 `const auto&`。

---

## Day 2: 移动语义的极致压榨 (`std::move` 与 `noexcept`)

### 🎯 知识点深度剖析：为什么你的 vector 扩容比别人慢？

我们在 Week 07 学过，用 `std::move` 把右值资源“偷”过来能大幅提高性能。
但你有没有想过，当你自己写了一个类（比如包含了一些指针和句柄），并且你把它放进了 `std::vector` 里。当 `vector` 满载触发扩容（重新分配内存）时，它会怎么把你的对象搬到新内存去？

编译器在搬移时，会去检查你的类的**移动构造函数**。
如果你写了移动构造函数，但**没有加上 `noexcept` 关键字**，编译器会想：“如果在移动到一半的时候，这个函数抛出了异常，那整个 `vector` 就被破坏了，无法恢复原状。太危险了！”
于是，哪怕你有移动构造函数，编译器也会**极其保守地退回到使用“拷贝构造函数”**去搬移你的对象（因为拷贝失败原对象还在，具有强异常安全保证）。

**铁律：所有的移动构造函数和移动赋值运算符，必须、绝对要加上 `noexcept`。** 告诉编译器：“我保证偷资源绝对不会抛异常，你放心大胆地用移动来扩容吧！”

#### 📚 老兵推荐阅读（理论补强）
1. **《Effective Modern C++》 Item 14**: *Declare functions `noexcept` if they won't emit exceptions*. 这极大影响容器的操作性能。

### 💻 详细编码实操指南

**任务 1：见证 noexcept 的奇迹**
新建 `week11/day02_noexcept.cpp`：
```cpp
#include <iostream>
#include <vector>
#include <string>

class BadString {
public:
    BadString() = default;
    BadString(const BadString&) { std::cout << "  Bad: 触发拷贝构造\n"; }
    // 致命：忘记写 noexcept
    BadString(BadString&&) { std::cout << "  Bad: 触发移动构造\n"; }
};

class GoodString {
public:
    GoodString() = default;
    GoodString(const GoodString&) { std::cout << "  Good: 触发拷贝构造\n"; }
    // 完美：保证不抛异常
    GoodString(GoodString&&) noexcept { std::cout << "  Good: 触发移动构造\n"; }
};

int main() {
    std::cout << "--- 测试没写 noexcept 的类在 Vector 扩容时的表现 ---\n";
    std::vector<BadString> bad_vec;
    bad_vec.push_back(BadString());
    std::cout << "准备扩容...\n";
    bad_vec.push_back(BadString()); // 触发扩容，观察输出！

    std::cout << "\n--- 测试写了 noexcept 的类 ---\n";
    std::vector<GoodString> good_vec;
    good_vec.push_back(GoodString());
    std::cout << "准备扩容...\n";
    good_vec.push_back(GoodString()); // 触发扩容，观察输出！

    return 0;
}
```
运行它。你会清楚地看到，仅仅少写了一个词，导致每次容器扩容时，底层发生了多么昂贵的降级。

---

## Day 3: STL 算法化简代码 (消除 raw for loop)

### 🎯 知识点深度剖析：循环是 Bug 的温床

在业务代码里，我们经常做这几件事：
1. 把一个数组里的元素全部乘以 2 存到另一个数组。（映射）
2. 过滤掉数组里所有小于 0 的数。（过滤）
3. 把数组里的数全加起来。（规约）

新手会写一大堆 `for` 循环，里面夹杂着各种 `if` 和计数器 `i`。如果逻辑复杂，极其容易出现索引越界或者逻辑错误。
现代 C++ 提倡**“No Raw Loops（消灭原始循环）”**。
STL 的 `<algorithm>` 库配合 C++11 的 Lambda 表达式，可以写出像函数式编程（如 Python/JS）一样优雅的代码。

### 💻 详细编码实操指南

**任务 1：用算法重构烂代码**
新建 `week11/day03_algorithm.cpp`：
```cpp
#include <iostream>
#include <vector>
#include <algorithm>
#include <numeric> // 为了 accumulate

int main() {
    std::vector<int> data = {1, -2, 3, -4, 5, 6, -7};

    // 需求 1：把所有小于 0 的数删掉
    // 菜鸟写法：容易在 erase 时导致迭代器失效，或者 O(N^2) 性能
    // 老兵写法：Erase-Remove Idiom (C++20 可以直接用 std::erase_if)
    data.erase(std::remove_if(data.begin(), data.end(), [](int x) { return x < 0; }), data.end());
    
    std::cout << "过滤后: ";
    for(int n : data) std::cout << n << " "; std::cout << "\n";

    // 需求 2：把剩下的数全部乘以 10 放到新数组
    std::vector<int> result;
    // 必须用 back_inserter，否则 result 没空间会直接段错误
    std::transform(data.begin(), data.end(), std::back_inserter(result), 
                   [](int x) { return x * 10; });
                   
    std::cout << "乘以10后: ";
    for(int n : result) std::cout << n << " "; std::cout << "\n";

    // 需求 3：求总和
    // 不要写 for 循环累加！
    int sum = std::accumulate(result.begin(), result.end(), 0);
    std::cout << "总和: " << sum << "\n";

    return 0;
}
```
把这段代码背下来。当你能在公司里用 `std::remove_if` 替代同事的四层嵌套 `for` 循环时，你就是团队的 Code Review 之神。

---

## Day 4: 征服关联容器——自定义哈希与比较器

### 🎯 知识点深度剖析：为什么不能把我的结构体塞进 unordered_map？

`std::map` 是红黑树，要求 Key 必须能比较大小（有 `operator<`）。
`std::unordered_map` 是哈希表，要求 Key 必须能算哈希值（有 `std::hash` 特化），并且哈希冲突时能判断是否相等（有 `operator==`）。

如果你定义了一个业务结构体 `struct User { std::string name; int age; };`，你直接把它当做 `unordered_map` 的 Key，编译器会爆出一大堆几百行的错误。因为标准库不知道怎么给你的 `User` 算哈希。

这是一个非常实用的工程技能，今天我们要把它拿下。

### 💻 详细编码实操指南

**任务 1：为自定义类型打通哈希表**
新建 `week11/day04_hash.cpp`：
```cpp
#include <iostream>
#include <unordered_map>
#include <string>

// 我们的业务对象
struct User {
    std::string name;
    int age;

    // 1. 必须提供相等比较运算符 (供哈希冲突时二次确认)
    bool operator==(const User& other) const {
        return name == other.name && age == other.age;
    }
};

// 2. 注入 std 命名空间，为 User 提供哈希算法特化
namespace std {
    template <>
    struct hash<User> {
        size_t operator()(const User& user) const {
            // 简单的组合哈希策略：把名字的哈希和年龄的哈希异或(XOR)并位移起来
            size_t h1 = std::hash<std::string>{}(user.name);
            size_t h2 = std::hash<int>{}(user.age);
            return h1 ^ (h2 << 1); 
        }
    };
}

int main() {
    // 现在，你的自定义类完美入驻哈希表！
    std::unordered_map<User, std::string> user_sessions;
    
    User u1{"Alice", 25};
    user_sessions[u1] = "session_token_123";
    
    std::cout << "Alice's token: " << user_sessions[u1] << "\n";
    return 0;
}
```
掌握了这个套路，你就能在复杂的业务逻辑中随心所欲地使用高效的哈希缓存。

---

## Day 5: 经验内化与本周复盘

### 🎯 知识点深度剖析：从“能跑”到“优雅”的蜕变

这周我们清洗了代码上的坏味道：
- 用 `auto&` 避免了隐藏的拷贝性能杀手。
- 加了 `noexcept` 让容器扩容如丝般顺滑。
- 用 `<algorithm>` 消灭了容易出错的原始循环。
- 打通了自定义类的哈希通道。

现在的你，写出来的业务代码已经具备了大厂高级开发者的整洁度。

### 💻 详细编码实操指南

**任务 1：全局体检**
把这几周写的 `ThreadPool.h` 和 `AsyncServer.h` 等核心组件翻出来。
检查一下：
- 移动构造函数有没有加上 `noexcept`？
- 遍历 `std::map` 或 `std::vector` 时，是不是用了 `const auto&`？
- 如果有可以改进的地方，动手改掉。

**任务 2：提交代码**
```bash
git add .
git commit -m "Week 11: 掌握 Modern C++ 进阶特性，熟练运用 auto、noexcept 与 STL 算法重构代码"
```

下周，也就是最后一周！
我们将把前面十一周所有的成果：CMake体系、GTest单测、Asio网络框架、ThreadPool线程池、spdlog日志、无锁与分段锁思想、STL优雅用法。全部熔炉重铸，写出一个能在你简历上闪闪发光的大型项目——**可观测的异步 KV 存储服务器**！好好准备迎接最终的挑战！

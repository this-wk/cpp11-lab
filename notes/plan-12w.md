# 12 周（3 个月）C++11 进阶学习计划（并发 + 日志 + 网络 + STL）

> 约束：C++11、Linux 服务器；晚间学习时间：2h/天（建议每周 5 天≈10h）。
> 主线：并发正确性 → 并发工程化（诊断/性能/可观测）→ 网络（Boost.Asio）落地。
> 贯穿：STL（复杂度、失效规则、分配、算法）每周必练。

## Assessment（现状假设）

- 你白天有 C++工作：适合把“学习输出”直接映射到真实问题（线程安全、性能、日志、可观测性）。
- 主要补强：C++11 并发（thread/lock/cv/atomic/future）、常用库（日志/网络）、STL 硬功（会用→会解释→会诊断）。

## Goals（12 周后你应该具备的能力）

1. **并发正确性**：能设计并实现 `BlockingQueue`、线程池、future 链路；明确关闭语义、所有权、异常传播。
2. **并发诊断**：能用 `TSan + gdb + 日志` 复现并定位数据竞争/死锁（至少各 1 次完整闭环）。
3. **性能闭环**：能用 `perf` 做采样分析，找热点并完成一次有数据支撑的优化（至少 1 次）。
4. **库落地**：能把 `fmt/spdlog`、`Boost.Asio` 在 CMake 工程里以“可复用方式”接入（封装层 + 示例 + 基础测试）。
5. **STL 硬功**：能解释常见容器/算法的复杂度、迭代器/引用失效规则、常见性能坑（分配/拷贝/移动/哈希/比较）。

## Weekly Rhythm（每周固定交付）

每周末验收清单（最少）：
- 有可运行代码（示例程序或单测）
- `notes/weekXX.md` 完成
- 至少跑一次工具并记录命令与结论（并发：TSan；性能：perf）

## Week 0：训练场搭建（别跳）

- 目标：把后续 12 周的输出都放进同一套可复用工程模板里（C++11 + Debug/Release + sanitizer/perf 友好）。
- 交付：完成 `notes/week00.md` 的 checklist；能在 Linux 上稳定编译/调试。

## Week 1：并发地基 + STL 失效规则（第一波硬功）

- 并发：RAII（`lock_guard/unique_lock`）、死锁规避（锁顺序、最小锁域）
- STL：迭代器/引用失效规则（vector/string/deque/list/map/unordered_map）
- 输出：写一个“带锁的计数器/缓存”小模块（含最小压力测试）；整理一张失效规则速查表到 notes

## Week 2：条件变量（写对）+ BlockingQueue（可复用组件 1）

- 并发：`condition_variable` 正确用法（while 谓词、虚假唤醒、关闭语义）
- STL：`vector` 增长与 `reserve`/`shrink_to_fit`，`emplace` vs `push`
- 输出：`BlockingQueue<T>`（支持关闭/超时）；并发单测；跑一次 `TSan` 并记录

## Week 3：原子与发布-订阅（够用模型）

- 并发：`atomic` 基础 + `acquire/release` 的最小正确用法
- STL：`unordered_map`（hash/rehash、负载因子、查找与分配）
- 输出：无锁统计/计数模块（或 SPSC 场景）；给出你选择的 memory order 理由（写进 notes）

## Week 4：future/promise（异常传播与生命周期）

- 并发：`promise/future/packaged_task`、异常从 worker 到 future 的传播
- 库（日志前置）：先引入 `fmt`（格式化输出；为后续日志统一格式）
- STL：`function/bind/lambda`（捕获生命周期、复制/移动）
- 输出：一个 `submit()->future` 的最小任务执行器（单线程也行）；写 2 个单测覆盖异常与取消/关闭策略

## Week 5：线程池 v1（可复用组件 2）+ 可观测性起步

- 并发：线程池（任务队列、关闭语义、背压/丢弃策略）
- 库（日志）：接入 `spdlog`（或先只用 `fmt + 自己的 logger`，再替换成 spdlog）
- STL：`unique_ptr/shared_ptr/weak_ptr` 在并发对象生命周期中的使用边界
- 输出：线程池 v1（提交返回 future）；关键路径打点（任务耗时、队列长度）

## Week 6：并发诊断周（刻意造 bug，练闭环）

- 并发：制造并修复
  - 1 个数据竞争（共享容器/共享标志位）
  - 1 个死锁（锁顺序错误/双锁）
- 工具：`TSan` + `gdb` + 日志
- STL：并发下“共享容器”的正确姿势（拷贝快照/读写锁策略/分段锁的取舍）
- 输出：3 份复盘（复现步骤、定位证据、修复点、如何避免）

## Week 7：性能周（perf 闭环）

- 性能：采样分析（`perf record/report`），定位热点并做一次优化
- STL：分配与拷贝成本（小对象/大对象、移动、字符串与小缓冲假设不要赌）
- 输出：对线程池/队列/日志链路做一次 perf；提交“优化前后”数据（吞吐/延迟/CPU）

## Week 8：网络入门（Boost.Asio 思维模型）

- 网络：`io_context`、handler、timer、工作线程模型（1 线程 vs N 线程）
- 工程：把网络代码也纳入你的“可复用组件”风格（清晰生命周期 + 日志 + 配置入口）
- STL：字符串/缓冲区管理（避免无意义拷贝；明确所有权）
- 输出：最小 Asio 示例（timer + 事件循环）；记录线程模型与对象生命周期图（文字也可）

## Week 9：TCP Echo（带日志、可停止、无悬挂引用）

- 网络：异步读写、连接管理、优雅停止（shutdown/close 的边界）
- 日志：连接级别上下文（conn_id、远端地址、字节数、耗时）
- STL：`shared_ptr` 管理 connection 对象，避免 handler 捕获悬挂引用
- 输出：TCP echo server（可多连接）；最小压测（并发连接/发送）

## Week 10：并发 + 网络组合（投递到线程池）

- 网络：Asio 线程模型 + 把 CPU 任务投递到线程池（避免阻塞 io 线程）
- 并发：任务队列与 backpressure（队列爆了怎么办）
- STL：`deque`/`vector` 作为缓冲队列时的取舍（失效规则 + 分配）
- 输出：echo 升级：收到数据后做一个“可控 CPU 任务”，再回写；有明确限流策略与日志

## Week 11：STL 强化周（查漏补缺 + 真实代码改造）

- STL：算法与惯用法（`transform/accumulate/partition`）、比较器/哈希器、复杂度与稳定性
- 工程：把你在工作代码/练习代码里遇到的 2 个 STL 性能坑做“改造前后对比”
- 输出：2 个“最小可复现例子”（含基准/日志/结论）

## Week 12：综合项目（收口）

推荐题目：**可观测的异步服务骨架（C++11）**
- 网络：Asio TCP server
- 并发：线程池处理任务 + backpressure
- 日志：统一格式、关键指标（QPS/延迟分位/队列长度）
- 性能：perf 报告 1 份
- 输出：可运行 demo + README（如何构建、如何运行、如何压测、如何看日志/指标）

## 资源清单（优先级从高到低）

- cppreference（并发/容器/算法/复杂度）：https://en.cppreference.com/
- 《C++ Concurrency in Action》（第一版更贴 C++11）
- Boost.Asio 文档/示例（以 io_context/async_* 模型为中心）
- fmt / spdlog 官方 README（用法与线程安全注意事项）

## 版本与标准注意事项（避免踩“库版本升级”坑）

- 你的主约束是 **C++11**：接入第三方库前先看它的 README/Release Notes 里“最低 C++ 标准”。
- 如果发行版仓库里的 `fmt/spdlog/boost` 版本与标准不匹配：优先 **固定到仍支持 C++11 的版本**（源码/vendor/子模块/FetchContent 任选一种），不要“跟着最新跑”。

## 成功指标（你每两周自检一次）

- 能用 3 句话说清：组件的所有权、关闭语义、并发模型
- 能给出“证据链”：TSan/perf 输出 + 复现步骤 + 修复 commit
- 你的公共组件（队列/线程池/logger/net）能被新项目复用（不依赖零散 copy-paste）

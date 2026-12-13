# arch/tiny_comm

不依赖第三方库的 C++17 轻量级模块与消息通信框架示例, 涵盖以下设计思想:

1. 统一应用容器与模块生命周期管理 (`Application` + `IModule`): 编译期组装模块, 统一管理初始化、启动与停止
2. 两种模块注册方式 (`EXPLICIT` 手动集中注册 / `STATIC_AUTO` 利用静态初始化自动注册)
3. 三种事件循环实现 (`REACTOR` 基于 `select` + 管道自唤醒 / `REACTOR_POLL` 基于 `poll` + 管道自唤醒 + 最小堆定时器 / `QUEUE` 基于 `mutex` + `condition_variable` 的任务队列)
4. 锁外回调 (Callbacks Outside Locks): 锁内交换队列或拷贝快照, 解锁后执行回调, 避免回调里再次操作总线或队列导致死锁
5. 发布-订阅消息总线 (`IMessageBus` 支持精确/通配符订阅与通过订阅句柄取消订阅, `TopicPublisher<T>` 仅在值变化时发送, 避免重复推送)
6. 传输层抽象解耦与纯 C 接口封装 (`ITransport` / `LoopbackTransport` + `comm_c_api.h`)
7. 演示主程序入口 + 线程安全的局部静态单例 (C++11 Meyer's Singleton)

## 文件说明

| 路径 | 说明 |
| --- | --- |
| `include/core/event_loop.hpp` | `IEventLoop` 纯虚接口与事件循环工厂声明 |
| `include/core/module.hpp` | `IModule` 插件生命周期接口 |
| `include/core/registry.hpp` | `ModuleRegistry` 与 `COMM_REGISTER_MODULE` 宏 |
| `include/core/application.hpp` | `Application` 主应用容器接口 (负责统一管理模块、总线和传输层的启停) |
| `include/bus/message_bus.hpp` | `IMessageBus` 接口与 `TopicPublisher<T>` (仅在值变化时触发发送的发布器) |
| `include/transport/transport.hpp` | `ITransport` 传输层抽象接口与内存回环实现 `LoopbackTransport` (用于本地收发测试) |
| `include/api/comm_c_api.h` | 供 C 语言或跨语言调用的纯 C 接口 (`extern "C"`) |
| `src/core/reactor_loop.cpp` | 基于 `select` 与非阻塞管道自唤醒的轻量事件循环 (用于多线程安全唤醒) |
| `src/core/reactor_poll_loop.cpp` | 基于 `poll` + 非阻塞管道自唤醒 + 最小堆定时器的轻量事件循环 |
| `src/core/queue_loop.cpp` | `mutex` + `condition_variable` 任务队列事件循环 |
| `src/core/registry.cpp` | 模块注册表实现 |
| `src/core/application.cpp` | 按顺序启动、按逆序停止模块与传输层 (对称启停) |
| `src/bus/message_bus.cpp` | 主题路由、订阅句柄管理, 以及“加锁拷贝订阅列表、解锁后执行回调”的分发逻辑 |
| `src/transport/loopback_transport.cpp` | 内存回环传输层实现 (发送的消息直接转回本地接收回调, 不走真实网络) |
| `src/api/comm_c_api.cpp` | 纯 C 接口实现, 内部拦截 C++ 异常防止越界崩溃 |
| `src/modules/echo_module.cpp` | 不绑定具体业务的纯演示模块 (回显): 订阅 `echo.in` 并回显 `echo.out` |
| `src/modules/heartbeat_module.cpp` | 不绑定具体业务的纯演示模块 (心跳): 定时发布递增心跳计数 |
| `src/modules/module_register.cpp` | `EXPLICIT` 模式下的集中注册入口 |
| `src/demo_main.cpp` | 演示程序主入口, 串联启动、完整消息流转与安全退出流程 |
| `test/test_comm.cpp` | 不依赖第三方测试框架的简易 C++ 单元测试 (基于自写 `CHECK` 宏) |
| `test/test_c_api.c` | 纯 C11 编译与链接测试 |

## 编译开关

- `COMM_REG_MODE`: `EXPLICIT` (默认) 或 `STATIC_AUTO`
- `COMM_LOOP_MODE`: `REACTOR` (默认), `REACTOR_POLL` 或 `QUEUE`

## 构建与测试

仓库根目录构建 (默认 `EXPLICIT` + `REACTOR`):

```console
$ cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
$ ctest --test-dir build --output-on-failure
```

切换编译开关示例 (`STATIC_AUTO` + `QUEUE`):

```console
$ cmake -S arch/tiny_comm -B arch/tiny_comm/build -DCMAKE_BUILD_TYPE=Release -DCOMM_REG_MODE=STATIC_AUTO -DCOMM_LOOP_MODE=QUEUE
$ cmake --build arch/tiny_comm/build -j
$ ctest --test-dir arch/tiny_comm/build --output-on-failure
```

## 预期输出

运行 `comm_demo`:

```text
[demo] reg_mode=EXPLICIT loop_mode=REACTOR
[c_api] topic=echo.out payload=echo:ping-1 count=1
[c_api] topic=sys.heartbeat payload=1 count=1
[c_api] topic=echo.out payload=echo:ping-2 count=2
...
[demo] exited ok=1 echo=2 heartbeat=<N> transport_sent=2
```

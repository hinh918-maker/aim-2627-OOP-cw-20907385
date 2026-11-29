# 运行与验收说明

本文件面向未参与开发的接手者。所有命令默认从仓库根目录开始，按顺序复制即可复现本地构建、调试程序与 ROS 2 闭环演示。

## 1. 本地构建与测试

前置条件：CMake 3.16 及以上、支持 C++17 的编译器。核心库仅使用 C++ 标准库。

配置并构建：

```bash
cmake -S . -B build
cmake --build build --parallel 4
```

运行公开测试：

```bash
./build/public_tests
```

预期输出（返回码 0）：

```text
PUBLIC 2/2
```

运行演示程序：

```bash
./build/core_demo
```

预期输出（返回码 0）：

```text
AIM OOP CW2 1.0
```

运行结构校验：

```bash
python3 tools/validate_structure.py
```

预期输出：

```text
Structure OK
```

一键检查（配置、构建、ctest 全部目标）：

```bash
tools/check.sh
```

预期末尾包含：

```text
100% tests passed, 0 tests failed out of 2
```

## 2. Q4 调试程序运行说明

构建完成后执行：

```bash
./build/debug_task
```

修复前（旧控制器先扣减库存、再判断是否足够）的初始错误输出：

```text
S1 no -1 yes 0
```

修复后的目标输出：

```text
S1 no 5 yes 0
```

五个字段依次为：O1 分配到的站点、O2 是否被接受、拒绝 O2 后 S2 的库存、O3 是否被接受、接受 O3 后 S1 的最终库存。根因与修复差异见 [DESIGN.md](DESIGN.md) 第 4 节。

## 3. ROS 2 构建与运行

环境要求：Ubuntu 24.04 + ROS 2 Jazzy（Base 版本即可），工作区位于 `ros2_ws/`，包名为 `warehouse_dispatch`。

```bash
source /opt/ros/jazzy/setup.bash
cd ros2_ws
colcon build --symlink-install
source install/setup.bash
ros2 launch warehouse_dispatch warehouse_demo.launch.py
```

`warehouse_dispatcher` 以固定初始状态实例化核心库：S1=3、S2=2，两台机器人均 idle，使用 `priority` 策略。`warehouse_simulator` 每 300 ms 发布一条事件，序列发完后两个节点在收到 `WAIT 1` 后各自退出，`ros2 launch` 自动返回命令行，不残留后台进程。

## 4. ROS 2 预期输出对照

终端与 `/dispatch_results` 应依次且仅出现以下六条（比较时会去除首尾空白）：

| 输入事件（`/warehouse_events`） | 预期输出（`/dispatch_results`） | 状态变化 |
| --- | --- | --- |
| `ORDER O1 SKU-A 1` | `ACCEPT O1 S1` | S1 库存 3→2，busy，持有 O1 |
| `ORDER O2 SKU-A 1` | `ACCEPT O2 S2` | S2 库存 2→1，busy，持有 O2 |
| `ORDER O3 SKU-A 2` | `REJECT O3` | 两台均 busy，无候选站，无状态变化 |
| `COMPLETE O1` | `COMPLETE O1` | S1 回到 idle，清空订单，库存保持 2 |
| `ORDER O4 SKU-A 3` | `REJECT O4` | S1 库存 2 < 3 且 S2 busy，无候选站 |
| `WAIT 1` | `WAITED 1` | 不修改库存与机器人状态，随后两节点退出 |

## 5. 故障排查

1. **`ros2` 或 `colcon: command not found`**
   未加载 ROS 2 环境。每个新终端都要执行 `source /opt/ros/jazzy/setup.bash`；构建后还要执行 `source install/setup.bash`，否则 `ros2 launch warehouse_dispatch ...` 找不到包。用 `echo $ROS_DISTRO` 确认输出为 `jazzy`。

2. **`colcon build` 报找不到 `rclcpp` 或 `std_msgs`**
   包依赖未安装或环境未加载。先 `source /opt/ros/jazzy/setup.bash`，再执行 `ros2 pkg prefix rclcpp` 检查是否存在；缺失时用 `sudo apt install ros-jazzy-rclcpp ros-jazzy-std-msgs` 安装后重新构建。

3. **launch 结束后终端不返回，或存在残留节点**
   先在一个新终端执行 `ros2 node list`，若仍有 `/warehouse_dispatcher` 或 `/warehouse_simulator`，说明 `WAIT 1` 未被调度节点处理。检查 `ros2 topic echo /warehouse_events` 是否发出了 `WAIT 1`，并用 `ros2 topic info /dispatch_results` 确认发布者已订阅；必要时 `pkill -f warehouse_dispatch` 清理残留进程后重跑。

4. **输出只出现前几条就中断**
   `warehouse_simulator` 启动后等待 1 s 才开始发送，订阅建立晚于发送会丢消息。确认两个节点都出现在 `ros2 node list` 中再观察 `ros2 topic echo /dispatch_results`；反复出现时提高 launch 中模拟器的启动延迟。

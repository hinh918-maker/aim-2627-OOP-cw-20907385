# 设计与调试记录

本文件说明调度核心的职责划分、策略差异、状态转换规则，以及 Q4 缺陷的复现、根因与修复证据。所有运行结果均来自本仓库实际执行，命令见 [README.md](README.md)。

## 1. 命名空间与类职责

核心库 `aim_oop_core` 由四个命名空间组成，每个命名空间只有一个职责方向。

| 命名空间 | 主要文件 | 职责 | 明确不承担 |
| --- | --- | --- | --- |
| `warehouse` | `domain.hpp` / `domain.cpp` | `Order`、`PickStation`、`RobotState`、`Inventory`；站点注册、查询、候选筛选、原子扣减与完成校验 | 不知道具体策略名称，不依赖调度层与 ROS |
| `dispatch` | `policy.hpp`、`scheduler.hpp` 及对应 `.cpp` | `DispatchPolicy` 抽象基类、`priority` / `stock` 两种实现、`Scheduler` 派单与完成流程 | 不直接暴露 `Inventory` 内部站点容器 |
| `audit` | `trace.hpp` / `trace.cpp` | `Trace` 按插入顺序保存成功事件 | 不校验订单合法性，不调用调度器 |
| `app` | `cli.hpp`、`application.hpp` 及对应 `.cpp` | `normalize_sku`、`valid_station_id`、`valid_order_id` 与命令行入口 | 不实现库存扣减或状态转换 |

依赖方向是单向的：

- `warehouse/domain.hpp` 只包含标准库头文件（`<map>`、`<optional>`、`<string>`、`<vector>`），不包含任何 `dispatch/` 或 `rclcpp` 头文件。
- `dispatch/policy.hpp` 依赖 `warehouse::Order` 与 `warehouse::PickStation`；`dispatch/scheduler.hpp` 依赖 `dispatch::DispatchPolicy`、`warehouse::Inventory` 与 `audit::Trace`。
- `audit` 不依赖 `warehouse` 与 `dispatch`，可独立编译。
- `app` 与 ROS 2 节点只通过核心库公开接口工作，节点内没有第二份库存扣减、候选筛选或状态机逻辑。

`Scheduler` 持有 `Inventory&`、`std::unique_ptr<DispatchPolicy>` 与 `audit::Trace&`，因此策略可以在不修改 `Scheduler` 代码的前提下通过 `make_policy(name)` 切换；未知策略名抛出 `std::invalid_argument`。

核心写操作（`Inventory::reserve`、`Inventory::finish`）先完成全部校验，再一次性修改库存、机器人状态与当前订单号，保证失败路径不产生任何副作用。

## 2. 策略差异对比

两种策略都只接收已按站点 ID 字典序升序排列的合格候选站，不修改任何状态。

| 策略 | 选择规则 |
| --- | --- |
| `priority` | 直接选择候选列表第一项，即站点 ID 字典序最小的合格候选站 |
| `stock` | 选择当前库存最多的候选站；库存并列时选站点 ID 字典序较小者 |

因为候选列表已按 ID 升序，`stock` 实现只需在比较中严格使用“大于”即可保留并列时的较小 ID。

同一初始状态、同一订单会选出不同站点的实例：初始 S1=1、S2=3，两台机器人均 idle，提交 `O1 SKU-A 1`。

```bash
# 用核心库直接运行两种策略的对照程序，实际输出：
priority: S1
stock: S2
```

`priority` 选字典序最小的 S1；`stock` 选库存更多的 S2。若把 S2 库存改为 1，两站库存并列，`stock` 会因严格大于的比较退回选择 S1。

## 3. 状态转换表

| 操作情形 | 库存 | 机器人状态 | 当前订单 ID | 审计轨迹 |
| --- | --- | --- | --- | --- |
| 派单成功 | 选中站点库存减去订单数量，结果 ≥ 0 | 选中站点 idle → busy | 选中站点记录该订单 ID | 追加 `DISPATCH <订单> <站点>` |
| 派单失败（非法数量、非法 ID、无候选站、预留失败） | 所有站点不变 | 所有站点不变 | 所有站点不变 | 不追加 |
| 完成成功 | 目标站点库存不变（不恢复） | 目标站点 busy → idle | 目标站点清空 | 追加 `COMPLETE <订单> <站点>` |
| 重复完成 / 错误订单完成 / 站点不存在 | 所有站点不变 | 所有站点不变 | 所有站点不变 | 不追加 |

任务完成的三个条件必须同时满足：站点存在、机器人处于 busy、当前订单 ID 与请求的订单 ID 完全一致。`Scheduler::complete` 要求调用方传入真实派单得到的站点 ID，不做回退搜索。

全局不变量：任意时刻任意站点库存 ≥ 0；同一台机器人同一时刻最多执行一张订单。

## 4. Q4 调试证据

### 4.1 复现输入

`src/debug/main.cpp` 中的旧控制器独立于核心库，初始库存 S1=3、S2=5，两台均空闲，事件序列为：

1. `submit("O1", 2)`
2. `submit("O2", 6)`
3. `complete("S1")`
4. `submit("O3", 1)`

### 4.2 错误现象

```text
$ ./build/debug_task        # 修复前
S1 no -1 yes 0
```

第 3 个字段为 -1，说明被拒绝的 O2 仍然修改了 S2 的库存，违反“失败无副作用”。

### 4.3 根因分析

旧 `submit` 在判断库存是否足够之前就执行了扣减：

```cpp
// 修复前
for (auto& item : stock_) {
    const std::string& station_id = item.first;
    if (!busy_[station_id]) {
        item.second -= quantity;          // 先扣减
        if (item.second < 0) {            // 后校验
            return {false, "", "insufficient stock"};
        }
        ...
    }
}
```

O1 使 S1 变为 busy 后，O2（数量 6）进入循环时跳过 S1、命中空闲的 S2，先执行 `5 - 6 = -1`，随后才发现不足并返回失败，此时 S2 库存已被写成 -1。后续 `submit("O3", 1)` 因此变得不可预测，同时全局不变量“库存 ≥ 0”被破坏。

### 4.4 修复说明

调整校验与修改的顺序：先校验数量合法性，再检查站点空闲，再检查库存是否足够，全部通过后才扣减并置 busy。

```cpp
// 修复后
Decision submit(const std::string& order_id, int quantity) {
    if (quantity <= 0) {
        return {false, "", "invalid quantity"};
    }
    for (const auto& item : stock_) {
        const std::string& station_id = item.first;
        if (busy_[station_id]) {
            continue;
        }
        if (item.second < quantity) {     // 先校验
            return {false, "", "insufficient stock"};
        }
        stock_[station_id] -= quantity;   // 后修改
        busy_[station_id] = true;
        orders_[station_id] = order_id;
        return {true, station_id, "accepted"};
    }
    return {false, "", "no available station"};
}
```

原控制流保持不变：仍按站点 ID 顺序找到第一个空闲站点，若该站库存不足立即拒绝，不继续扫描后续站点；类结构、公开方法签名与五个输出字段的打印格式均未改动，也没有硬编码输出。

### 4.5 修复后输出

```text
$ ./build/debug_task
S1 no 5 yes 0
```

O2 被拒绝后 S2 库存保持 5；O3 由恢复空闲的 S1 接受（库存 1 恰好满足 1），最终 S1 库存为 0。

### 4.6 修复前输出记录

```text
初始错误输出：S1 no -1 yes 0
修复目标输出：S1 no 5 yes 0
```

修复前版本未单独形成提交，初始输出由题面给出的原始 `submit` 逻辑在临时副本上重新编译运行得到，结果为 `S1 no -1 yes 0`，与题面记录一致。

## 5. 边界验证记录

以下结果均通过调用核心库的实际运行取得（`Inventory` + `Scheduler`），而非推断。

### 5.1 库存不足

- 输入：S1=1、idle，`priority`，提交 `O1 SKU-A 2`。
- 预期：拒绝；S1 库存仍为 1，机器人保持 idle，Trace 不新增。
- 实际：`accepted=0 stock=1 state=idle trace=0`。

### 5.2 库存恰好等于订单数量

- 输入：S1=2、idle，`priority`，提交 `O1 SKU-A 2`。
- 预期：接受并分配到 S1；库存变为 0，状态 busy，Trace 追加 1 条。
- 实际：`accepted=1 station=S1 stock=0 state=busy trace=1`。

### 5.3 忙碌站点被跳过

- 输入：S1=5、S2=5，均 idle，`priority`；先提交 `O1 SKU-A 1`，再提交 `O2 SKU-A 1`。
- 预期：第一单选 S1，第二单跳过 busy 的 S1 选 S2；Trace 共 2 条。
- 实际：`first=S1 second=S2 s1=busy trace=2`。

### 5.4 派单失败后继续派单

- 输入：S1=1、S2=4，均 idle，`stock`；依次提交 `O1 SKU-A 1`、`O2 SKU-A 10`、`O3 SKU-A 1`。
- 预期：O1 选库存更多的 S2；O2 因库存不足被拒绝且无副作用；O3 由空闲的 S1 接受（S1 库存 1 → 0）；Trace 仅含两次成功派单。
- 实际：`first=S2 rejected=0 s1_stock=0 after=1 S1 trace=2`。

# 状态机设计（FSM V1.0）

实现：`App/trip_fsm.c`（表驱动，`k_rows[]` 为唯一事实来源）。
测试：`Tests/unit/test_fsm.c`（合法/非法迁移、GPS 事件不改状态）。

## 1. 主状态

| 状态 | 含义 | 进入动作 | 退出动作 |
| --- | --- | --- | --- |
| `BOOT_SELFTEST` | 上电自检 | 加载配置、扫描历史、MPU 自检 | 成功→READY；关键外设失败→FAULT |
| `READY` | 主界面待开始 | 刷新历史、允许设置 | 开始→RECORDING |
| `RECORDING` | 记录有效轨迹 | 建行程、清零统计、写头 | 暂停/结束/存储故障 |
| `PAUSED` | 暂停，保留界面数据 | 停止累计活动时间 | 恢复/结束 |
| `FINISHING` | 写摘要并关闭行程 | 写 TripSummary + 回读 | 成功/失败→READY |
| `FAULT` | 关键外设不可用 | 显示错误码与提示 | 人工清除→READY |

## 2. 事件与迁移表

| 当前 | 事件 | 守卫 | 下一状态 | 动作 |
| --- | --- | --- | --- | --- |
| BOOT | `INIT_OK` | Flash 可用且 MPU 应答 | READY | 刷新历史 |
| BOOT | `INIT_FAIL` | 任一关键外设失败 | FAULT | 记录错误码 |
| READY | `START` | 无 | RECORDING | 建行程、清统计、写 TripHeader |
| RECORDING | `PAUSE` | 无 | PAUSED | `trip_stats_pause` |
| RECORDING | `STOP` | 无 | FINISHING | 写摘要 |
| RECORDING | `FLASH_ERROR` | 致命写失败 | FAULT | 置错误标志 |
| PAUSED | `RESUME` | 无 | RECORDING | 重设几何锚点 |
| PAUSED | `STOP` | 无 | FINISHING | 写摘要 |
| PAUSED | `FLASH_ERROR` | 致命写失败 | FAULT | 置错误标志 |
| FINISHING | `FINISH_DONE` | 摘要回读通过 | READY | 刷新历史、提示“已保存” |
| FINISHING | `FINISH_FAIL` | 回读失败 | READY | 提示“保存失败”，不静默 |
| FAULT | `ERROR_CLEAR` | 人工确认 | READY | 清错误显示 |
| 任意 | `GPS_LOST` | — | 原状态 | 仅置 `gps_state=STALE`，不改业务状态 |
| 任意 | `GPS_OK` | — | 原状态 | `gps_state=VALID` |

非法事件（例如 READY 收到 `PAUSE`）被拒绝并计数 `rejected`，不改变状态。

## 3. 状态图

```mermaid
stateDiagram-v2
    [*] --> BOOT_SELFTEST
    BOOT_SELFTEST --> READY: INIT_OK
    BOOT_SELFTEST --> FAULT: INIT_FAIL
    READY --> RECORDING: START
    RECORDING --> PAUSED: PAUSE
    RECORDING --> FINISHING: STOP
    RECORDING --> FAULT: FLASH_ERROR
    PAUSED --> RECORDING: RESUME
    PAUSED --> FINISHING: STOP
    PAUSED --> FAULT: FLASH_ERROR
    FINISHING --> READY: FINISH_DONE / FINISH_FAIL
    FAULT --> READY: ERROR_CLEAR
    note right of RECORDING
        GPS_LOST / GPS_OK 只改变 GPS 子状态
        主状态保持 RECORDING
    end note
```

## 4. GPS 子状态（与主 FSM 正交）

| 子状态 | 条件 | UI | 里程 |
| --- | --- | --- | --- |
| `NO_DATA` | 上电后未收到任何 RMC | 等待定位 | 不累计 |
| `INVALID` | 收到 RMC 但 status=V | 未定位 | 不累计 |
| `VALID` | status=A 且距上次有效帧 < 超时 | 已定位 | 累计 |
| `STALE` | 曾 VALID，但超过 `gps_timeout_s` 无新帧 | 过期 | 停止累计 |

迁移：`NO_DATA/INVALID/STALE --收到A帧--> VALID`；`VALID --超时--> STALE`；
`VALID/STALE --收到V帧--> INVALID`。GPS 子状态永远不把设备推进 FAULT。

## 5. 为什么 GPS 失效不进入 FAULT（答辩）

* FAULT 的语义是“关键外设不可用，需要人工干预”；GPS 在隧道/室内短时丢失是**正常退化**，
  用户仍应能看历史、改设置、结束行程。
* 里程的可信度由 `gps_state` 与点级 `valid` 共同保证：无效点不写 Flash、不累计距离；
  恢复定位后重新建立锚点，跨越丢失区间的直线距离不会被计入。
* 因此“业务状态”和“数据有效性”分离：FSM 管流程，`gps_state` 管数据可信度。

## 6. 边界规则

| 场景 | 规则 |
| --- | --- |
| READY 直接 STOP | 拒绝（`RES_BAD_STATE`） |
| RECORDING 再次 START | 拒绝，不重建行程 |
| 暂停期间收到有效点 | 不写点、不累计距离；界面保留最后值 |
| 恢复后的第一个点 | 只作为新锚点，不产生距离 |
| 结束写摘要失败 | 回 READY + 错误提示 + 事件日志；不重启、不清数据 |
| 冲击确认 | 不改变主 FSM；写事件、计数 +1，随摘要保存 |

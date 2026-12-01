# PC 通信协议（V1.0）

实现：`Services/protocol.c`（编解码/状态机）、`App/app_controller.c`（命令分发）、
`PC/bike_protocol.py`（上位机同构实现）。两个解析器独立：**NMEA 文本协议与本文二进制帧不共用代码**。

## 1. 帧格式

| 字段 | 长度 | 值/说明 |
| --- | --- | --- |
| SOF | 2 | 固定 `A5 5A` |
| Version | 1 | `0x01` |
| Cmd | 1 | 命令/响应类型 |
| Seq | 1 | 请求序号，响应原样回显 |
| Len | 2 | 载荷长度，小端，0–64 |
| Payload | 0–64 | 命令相关 |
| CRC16 | 2 | CRC-16/CCITT-FALSE，小端；范围 Version..Payload（不含 SOF 与 CRC） |

CRC 参数：poly `0x1021`，init `0xFFFF`，不反射，无最终异或。
响应命令 = 请求 Cmd `| 0x80`，`payload[0]` 恒为结果码：

| 码 | 含义 |
| --- | --- |
| 0x00 | OK |
| 0x01 | 状态不允许 |
| 0x02 | 参数错误 |
| 0x03 | 无数据 |
| 0x04 | 忙 |
| 0x05 | 内部错误 |

示例（GET_INFO，seq=1，无载荷）：

```
A5 5A 01 01 01 00 00 D9 FA
```

示例（READ_TRIP_CHUNK，slot=0，offset=0，count=3，seq=9）：

```
A5 5A 01 21 09 04 00 00 00 00 03 E4 D2
```

## 2. 命令总表

| Cmd | 名称 | 请求载荷 | 响应（去掉结果码后） |
| --- | --- | --- | --- |
| 0x01 | GET_INFO | — | 8 B 名称 `BIKE-F4\0` + 3 B 版本 + 2 B 能力位 + 1 B 槽数 + 1 B 容量(k 点) |
| 0x02 | GET_STATUS | — | 38 B 状态（见 §3） |
| 0x03 | GET_CONFIG | — | 6 B：亮度、GPS 超时、记录间隔、单位、灵敏度、标志 |
| 0x04 | SET_CONFIG | 6 B 同上 | — |
| 0x10 | START_TRIP | — | — |
| 0x11 | PAUSE_TRIP | — | — |
| 0x12 | RESUME_TRIP | — | — |
| 0x13 | STOP_TRIP | — | — |
| 0x20 | LIST_TRIPS | — | 1 B 数量 + N×14 B（N ≤ 4） |
| 0x21 | READ_TRIP_CHUNK | 1 B slot + 2 B offset(LE) + 1 B count(≤3) | 1 B slot + 2 B offset + 1 B got + got×15 B |
| 0x22 | GET_TRIP_SUMMARY | 1 B slot | 14 B 行程信息 |
| 0x82 | EVENT_REPORT（设备主动） | — | 5 B：type, severity, peak(LE16), count |

能力位（`GET_INFO`）：bit0 GPS、bit1 IMU、bit2 环境、bit3 Flash 日志、bit4 RTC、bit5 冲击、bit6 轨迹。
当前值 `0x007F`。

## 3. GET_STATUS 载荷（38 B）

| 偏移 | 类型 | 字段 |
| --- | --- | --- |
| 0 | u8 | 主状态（0 自检/1 就绪/2 记录中/3 暂停/4 完成/5 故障） |
| 1 | u8 | GPS 子状态（0 无数据/1 未定位/2 已定位/3 过期） |
| 2 | u16 | 标志位：bit0 flash、bit1 mpu、bit2 dht、bit3 记录中、bit4 降级、bit5 满、bit6 冲击待确认、bit7 rtc |
| 4 | u16 | 当前速度 ×100 km/h |
| 6 | u16 | 平均速度 ×100 |
| 8 | u16 | 最高速度 ×100 |
| 10 | u32 | 距离（m） |
| 14 | u32 | 活动时间（s） |
| 18 | u32 | UTC 秒（0 表示未知） |
| 22 | i32 | 纬度 ×1e7 |
| 26 | i32 | 经度 ×1e7 |
| 30 | i16 | 温度 ×10 ℃ |
| 32 | u8 | 湿度 % |
| 33 | u8 | 光照 % |
| 34 | u8 | 冲击计数 |
| 35 | u16 | 已写轨迹点数 |
| 37 | u8 | 当前页面 |

## 4. 历史记录结构（14 B）

| 偏移 | 类型 | 字段 |
| --- | --- | --- |
| 0 | u8 | 槽号 0–14 |
| 1 | u8 | bit0 摘要有效 |
| 2 | u32 | 开始 UTC |
| 6 | u32 | 距离 m |
| 10 | u16 | 活动时间 s（上限 65535） |
| 12 | u16 | 点数 |

## 5. 轨迹点（15 B，READ_TRIP_CHUNK）

| 偏移 | 类型 | 字段 |
| --- | --- | --- |
| 0 | u32 | 相对行程起点秒 |
| 4 | i32 | 纬度 ×1e7 |
| 8 | i32 | 经度 ×1e7 |
| 12 | u16 | 速度 ×100 km/h |
| 14 | u8 | 标志（bit0 有效） |

## 6. 解析状态机与恢复

```
SOF0 --A5--> SOF1 --5A--> VERSION --01--> CMD --> SEQ --> LEN_LO --> LEN_HI
     (非 A5 留在 SOF0)  (A5 留在 SOF1)
LEN_HI --len>64--> 丢弃并回到 SOF0（err_len++）
        --len<=64--> PAYLOAD(len) --> CRC_LO --> CRC_HI
CRC 正确 --> 回调一帧；错误 --> err_crc++，从下一个 SOF 重新同步
```

| 场景 | 行为 | 测试用例 |
| --- | --- | --- |
| 逐字节拆包 | 缓存到完整帧再回调 | `test_protocol` 单字节喂入 |
| 两帧粘包 | 顺序回调两次 | 两帧拼接 |
| 错误 CRC | 丢弃该帧，后续帧仍可解析 | 翻转 CRC 字节 |
| Len=65 | 立即拒绝，回到搜索 SOF0 | `err_len` 计数 |
| 错误 Version | 丢弃并重新搜索 | `err_version` |
| 前导噪声 / `A5 A5 5A` | 正确同步 | 噪声 + 重复 SOF |
| 半帧后停发 | 300 ms 后复位，`err_timeout++` | `proto_poll` |
| 未知命令 | 回 `RES_BAD_PARAM`，不影响后续 | 0x77 |
| 状态不允许（重复 START） | 回 `RES_BAD_STATE` | 端到端测试 |

## 7. 上位机联调建议

1. 先发 `GET_INFO`，确认 SOF/版本/名称正确。
2. `GET_STATUS` 连续 10 次，观察丢帧率与 Seq 回显。
3. 用测试脚本发送：半帧（前 5 B）、两帧连发、CRC 错、Len=65，设备应保持在线。
4. 开始→暂停→继续→结束，然后 `LIST_TRIPS` + `READ_TRIP_CHUNK` 导出 CSV 核对点数。
5. 冲击确认后，PC 应收到 `0x82` 主动帧（上位机弹窗）。

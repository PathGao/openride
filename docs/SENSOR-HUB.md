# 传感器中心（nRF54L 协处理器）

2026-12-01 定（架构 O3）。码表的所有骑行传感器（ANT+ 和 BLE）都由一颗 nRF54L 协处理器负责：它扫描、连接、解析，再经 UART 把统一格式的读数发给主控 SF32LB57X。主控的蓝牙只连手机，外加 Wi-Fi。编译开关 `OPENRIDE_BLE_SENSORS_57X` 打开时，BLE 传感器改回主控自己连，中心只跑 ANT+（FIRMWARE §8.1）。

| 位置 | 内容 |
|---|---|
| `proto/openride/hub/hub.proto` | 主控与传感器中心之间的消息（公开契约）；`firmware/tools/gen_proto.sh` 和手机链路的 proto 一起生成到 `firmware/core/proto/openride/hub/` |
| `firmware/sensor-hub/common/` | 帧格式、CRC、消息编解码，两边共用 |
| `firmware/sensor-hub/app/` | nRF54L 固件（Zephyr + sdk-ant） |
| `firmware/sensor-hub/host/` | 主控侧客户端库：解帧，把读数转成 `firmware/core` 的结构 |
| `firmware/sensor-hub/test/` | 电脑上跑的测试（也编进 `firmware/host_test`） |
| `firmware/sensor-hub/tools/` | 装工具链、编译 |
| `firmware/core/hubctl.c`、`services/svc_hub.c`、`port/sifli/hub.c` | 主控侧：配对名单和重发、`hub` 线程、串口（FIRMWARE §3.2、§8.1） |

## 1. 分工

```
          手机
           │ BLE（57X 是唯一从机，手机只看到它）
     ┌─────┴──────┐   UART 1 Mbaud, RTS/CTS    ┌──────────────────┐   ANT+ 广播：心率、功率、速度踏频、雷达、（灯）
     │ SF32LB57X  │ ─────────────────────────► │  nRF54L 传感器中心 │ ◄─────────────────────────────
     │ 主控       │ ◄───────────────────────── │  ANT 协议栈        │   BLE（中心对外设）：HRS、CPS、CSCS、
     │ 配对名单    │   读数、雷达、发现、状态     │  BLE 只当主机      │   Varia 雷达
     └────────────┘                            └──────────────────┘
       RESET 线（主控 GPIO）──────────────────────►
```

- **传感器中心只扫描、不广播**（`CONFIG_BT_PERIPHERAL=n`、`CONFIG_BT_BROADCASTER=n`）。手机只能看到 57X 一个设备。
- **配对名单只存在 57X 一处。** 传感器中心不持久保存任何东西：每次复位后发一条 `HubInfo`（`req = 0`），57X 收到后下发 ANT+ 网络密钥和完整名单（`SetSensors`），中心照名单去连。扫描时发现的设备上报给 57X，由 57X 决定要不要写进名单，再整份下发。
- 传感器读数的解析用 `firmware/core` 现成的解码器（`antp.c`、`sensor.c`、`radar.c`），中心固件直接编译这几个文件，不另写一份。合并多个来源、选哪个来源顶哪个角色（`sensors.c`）仍在主控。

## 2. 授权与密钥

| 规则 | 做法 |
|---|---|
| 仓库里不放 Garmin 的东西 | 不放 `libant.a`、sdk-ant 的头文件、ANT+ 网络密钥、评估或正式授权密钥。`firmware/sensor-hub/` 下全部是本项目的 Apache-2.0 代码 |
| 用户怎么拿到 sdk-ant | `tools/setup-ncs.sh` 用 `west init -m https://github.com/ant-nrfconnect/sdk-ant --mr v2.1.1`，从 Garmin 的公开 GitHub 仓库拉取 sdk-ant，它的 `west.yml` 再拉 nRF Connect SDK v3.2.4。拉取即接受仓库根目录的 `LICENSE.txt`（Garmin ANT 授权协议） |
| 授权密钥（库的 license key） | 本地文件 `firmware/sensor-hub/app/local.conf`，已 gitignore。从 `local.conf.example` 复制，二选一：`CONFIG_ANT_EVALUATION_KEY=y`（评估密钥）或 `CONFIG_ANT_LICENSE_KEY="..."`（正式密钥）。没有这个文件时构建直接报错并指向本节 |
| ANT+ 网络密钥 | 固件里不写死。主控在运行时用 `SetAntKey` 下发，中心只放在 RAM 里，复位就丢。主控从仓库外的本地文件读（FIRMWARE §3.2 的 `OPENRIDE_ANT_KEY_FILE`，默认 `.toolchain/ant_key.txt`） |
| 非商用 | 本项目非商用，用 Garmin 的评估密钥。sdk-ant 的集成说明写明评估密钥可用于非商用；授权协议 1(c) 的措辞是「业务开发中的内部评估」，两处不完全一致（openride-notes ant-options.md 3.2）|
| 卖成品之前 | 必须先和 Garmin 签 ANT 授权，换成正式密钥：每台 0.08 美元，每年最低 1600 美元（授权协议 6(a)）。正式密钥同样只放 `local.conf` 或 CI 私密变量 |
| 预编译固件 | 不能公开发布：hex 里链接了 `libant.a`（授权协议 2(a)(vi)）。只有随已授权、已付版税的产品出厂或升级才算合法分发。自己编译的用户各自用自己的评估密钥编 |

### 2.1 有没有官方示例可以直接用

查了 sdk-ant v2.1.1（2026-12-01）：

- 仓库里没有「UART 串口网络处理器」示例。`np/` 目录是 nRF5340 双核之间的 RPC（`ant_np_host.c`、`ant_np_remote.c`），走核间通信，不走 UART。
- sdk-ant 里所有源码（包括 `np/`、`init/`、`samples/`）的文件头都是「Use of this Software is limited and subject to the License Agreement for ANT SoftDevice」，即 Garmin 的授权协议，不是开源许可。协议 2(a)(iii)(vi) 禁止复制、分发和制作衍生作品，所以**不能把它的任何源码抄进本仓库**。
- 本项目只调用 `ant_interface.h` 的公开 API（`ant_channel_assign`、`ant_network_address_set` 等），由用户自己拉取的 sdk-ant 在构建时提供头文件和库。

## 3. 串口协议（v1）

### 3.1 帧

```
 0xA5 0x5A | type (1) | len (u16 LE) | payload (len 字节) | CRC16 (u16 LE)
                       └────────── CRC-16/CCITT-FALSE 覆盖 type、len、payload ──────────┘
```

| 字段 | 说明 |
|---|---|
| 同步 | `A5 5A` |
| type | `0x01`：payload 是一条 nanopb 编码的 `MainMsg`（主控 → 中心）或 `HubMsg`（中心 → 主控）。`0x02`：保留给 UART 引导程序（第 7 节）。不认识的 type 整帧跳过 |
| len | payload 字节数，最大 1024（`HUB_FRAME_MAX`；最长的 `MainMsg` 是 849 字节） |
| CRC | 多项式 0x1021、初值 0xFFFF，"123456789" 的校验值 0x29B1 |

收方逐字节解帧：CRC 错或长度超限丢掉整帧、计数、回到找同步。中心每 250 ms 把新增的坏帧数报一次 `Fault{FAULT_FRAME, 个数}`。

UART：8N1，1 Mbaud（提案，两边都能整除；实测再定），RTS/CTS 硬件流控。

### 3.2 为什么用 nanopb

和手机链路一样用 protobuf + nanopb（PROTOCOL §7 的理由在这里同样成立）：

- 字段只增不改、旧端跳过新字段，版本规则现成（PROTOCOL §9），不用两边手改定长结构体。
- 生成器、运行时（nanopb 0.4.9.3）和枚举（`SensorType`、`SensorTransport`、`RadarThreat`、`Side`）都已在仓库里，`hub.proto` 直接 import `openride/link` 的枚举，一个概念一个名字。
- 代价：中心固件多约 5 KB 代码。数据量很小（8 个传感器 × 4 Hz × 约 30 字节 ≈ 1 KB/s，1 Mbaud 的 1%），编码开销不是问题。

手写定长帧只在「帧头」这一层用：同步、长度、类型、CRC 不需要演进，nanopb 也没有帧的概念。

### 3.3 版本

- `HUB_PROTO_VERSION = 1`（`common/hub_frame.h`）。只有旧端无法忽略的改动才升，例如帧格式变了。日常加消息、加字段不升。
- 主控在 `GetInfo` 里报自己的版本，中心在 `HubInfo` 里报 `proto_version` 和 `min_proto_version`。主控判定：`hub.min_proto_version ≤ 主控版本` 且 `hub.proto_version ≥ 主控的最低版本` 才兼容（`hub_client.c`）。
- 新加的 body 旧中心不认识，回 `Result{UNSUPPORTED}`。

### 3.4 消息

请求带 `req`（从 1 递增），回复回显；`req = 0` 的请求不回复。推送都是 `req = 0`。

| 主控 → 中心 | 内容 | 回复 |
|---|---|---|
| `GetInfo` | 主控的协议版本 | `HubInfo` |
| `SetAntKey` | ANT+ 网络密钥，8 字节，网络 0 | `Result` |
| `ScanStart` | ANT+、BLE 各开不开；只要哪些 `SensorType`；超时秒数（0 = 直到 `ScanStop`） | `Result`，然后 `ScanState{true}`、若干 `Found`，结束时 `ScanState{false}` |
| `ScanStop` | | `Result` |
| `SetSensors` | 完整名单，最多 12 个：`SensorId`、`SensorType`、`ble_bond`（保留，v1 忽略） | `Result`，之后每个传感器的 `LinkState` |
| `LightCommand` | ANT+ 灯光：模式、亮度 | v1 回 `Result{UNSUPPORTED}`（第 9 节） |
| `SetPower` | `ACTIVE`、`IDLE`（关无线，留名单，UART 醒着）、`OFF`（System OFF，复位或 UART RX 拉低唤醒，醒来等同上电） | `Result` |

| 中心 → 主控 | 何时 | 内容 |
|---|---|---|
| `HubInfo` | 回 `GetInfo`；每次复位后主动推一次（`req = 0`） | 协议版本、固件版本、芯片、ANT 协议栈是否起来、是否已有网络密钥、名单容量、复位原因、运行时间 |
| `Result` | 回请求 | `OK`、`BAD_REQUEST`、`UNSUPPORTED`、`NO_ANT_KEY`、`TOO_MANY`、`RADIO_ERROR` |
| `Found` | 扫描中每个设备一次 | `SensorId`、`SensorType`、RSSI（dBm）、BLE 广播名 |
| `ScanState` | 扫描开始、结束 | `scanning` |
| `LinkState` | 名单里的传感器状态变了 | `SEARCHING`（ANT+ 搜索中，或 BLE 连接、重连中）、`CONNECTED`（ANT+ 跟踪上，或 BLE 已订阅）、`IDLE` |
| `Reading` | 每收到一条数据 | 来源 `SensorId`、中心时间戳 `t_ms`，以及 `antp_reading_t` 的字段：心率、功率、踏频（功率计页）、轮圈数和事件时间（1/1024 s，功率计为 1/2048 s）、曲柄圈数和事件时间。没有的字段不填 |
| `Radar` | 雷达视图变了，最多每 250 ms 一条；雷达沉默 3 s 后一条 `connected = false` | 来源、`t_ms`、最高威胁、目标列表（跟踪号、威胁、左右、距离 0.1 m、接近速度 cm/s 或不填），即 `radar_snap_t` |
| `Fault` | 出错时 | `FRAME`（坏帧数）、`ANT_STACK`、`BLE_STACK`、`OVERFLOW`（中心内部事件队列溢出的次数） |

`SensorId`：BLE 是 6 字节地址（低字节在前，同 Zephyr `bt_addr_t`）加是否随机地址；ANT+ 是设备号、设备类型、传输类型。主控侧对应 `core/sensors.h` 的 `sens_id_t`（`hub_client_from_pb`、`hub_client_to_pb`）。

### 3.5 时序

```
主控                                          中心
 │                              ◄── HubInfo{req 0, reset_reason}   复位后（上电、看门狗、引脚、唤醒）
 │ SetAntKey{key} ───────────────►
 │                              ◄── Result OK
 │ SetSensors{名单} ─────────────►
 │                              ◄── Result OK
 │                              ◄── LinkState{id, SEARCHING} × N
 │                              ◄── LinkState{id, CONNECTED}       搜到 / 连上
 │                              ◄── Reading{id, t_ms, ...}         每条数据
 │                              ◄── Radar{id, ...}                 雷达视图变化
 │ ScanStart{ant, ble, 30 s} ────►                                 配对页
 │                              ◄── Result OK, ScanState{true}
 │                              ◄── Found{id, type, rssi, name} …
 │ （用户选中，主控写进自己的名单）
 │ SetSensors{名单 + 新设备} ─────►
 │                              ◄── ScanState{false}               超时
```

- 主控收到 `HubInfo{req = 0}` 就重发密钥和名单，不管上一次是不是刚发过：中心复位后什么都不记得。
- `SetSensors` 是整份替换：留在名单里的传感器连接不动，移出的关掉，新加的开始搜。
- 没有密钥时，带 ANT+ 设备的 `SetSensors` 和开 ANT+ 的 `ScanStart` 回 `NO_ANT_KEY`，什么都不做。只有 BLE 的名单照常。
- `IDLE` 期间不能扫描（`BAD_REQUEST`）。

## 4. 中心固件结构

### 4.1 线程

```
UART RX 中断 ─► 环形缓冲 ─┐
ANT 工作队列线程 ──────────┤ port_post（只复制事件）
BT RX 线程（广播、连接、通知）┤
250 ms 定时器 ─────────────┘
                           ▼
                    hub 线程：k_msgq 取事件 ─► hub.c（全部状态只在这里改）─► uart_poll_out
```

`hub.c` 不依赖 Zephyr 和无线协议栈，只经 `hub_io_t` 发指令（开关 ANT 通道、扫描、连接、发消息），所以能在电脑上用桩测（第 8 节）。

### 4.2 每个传感器的状态

| 状态 \ 事件 | 数据到达 | 协议栈报「回到搜索」 | 协议栈关通道（搜索超时） | BLE 连上并订阅 | BLE 断开 / 连接失败 | 移出名单、`IDLE` |
|---|---|---|---|---|---|---|
| ANT+ SEARCHING | → CONNECTED，发 `Reading` | 不变 | → WAIT（10 s 后重开） | — | — | 关通道 |
| ANT+ CONNECTED | 发 `Reading` | → SEARCHING | → WAIT | — | — | 关通道 |
| ANT+ WAIT | 丢弃（不是它的通道） | — | — | — | — | 无事 |
| BLE WAIT | 丢弃 | — | — | — | — | 无事 |
| BLE CONNECTING | 丢弃 | — | — | → CONNECTED | → WAIT（5 s 后重连） | 断开（取消连接） |
| BLE CONNECTED | 发 `Reading` / `Radar` | — | — | — | → WAIT | 断开 |

守卫：

- 中心关掉的 ANT 通道在协议栈报「已关闭」之前一直占着，不分给别人。所以关闭途中晚到的数据页落不到新主人身上（测试 `late_events`）。
- 同一时刻只有一个 BLE 连接在建立（Zephyr 的限制）。
- 移出名单或 `IDLE` 之后才到的「连接成功」，中心立刻断开，不上报（测试 `late_events`）。

### 4.3 ANT+

- 15 个通道（sdk-ant 默认分配数）。名单里每个 ANT+ 设备占一个通道，按设备号、类型、传输类型精确搜索，高优先级搜索 30 s 后协议栈关通道，10 s 后重开。
- 扫描：每种要找的设备类型开一个通配通道（设备号 0）。搜到一个就上报 `Found`，把它加进这个通道的排除表（最多 4 个），关掉再开，接着找下一个。sdk-ant 不支持「后台扫描通道」（release notes），所以用这个办法。
- 广播按「带标志的扩展格式」输出（`ant_lib_config_set` 打开设备号和 RSSI），中心从扩展字段取设备号和 RSSI。
- ANT 协议栈要求 32.768 kHz 低频时钟误差 ±50 ppm 以内，只能用晶体（sdk-ant compatibility 页）。

### 4.4 BLE

- 只做中心（主机角色）。扫描用主动扫描，从广播里的服务 UUID 判断类型：0x180D 心率，0x1818 功率，0x1816 速度踏频，`6a4e3200-667b-11e3-949a-0800200c9a66` Varia 雷达。
- 连上后找对应特征（0x2A37、0x2A63、0x2A5B、`6a4e3203-…`），自动找 CCC 并订阅通知。v1 不配对、不绑定：标准心率、功率、速度踏频传感器不要求加密。
- 最多 6 个 BLE 连接（`CONFIG_BT_MAX_CONN`），扫描和发起连接可并行（`CONFIG_BT_SCAN_AND_INITIATE_IN_PARALLEL`）。

### 4.5 ANT 与 BLE 同时运行

核实结论（sdk-ant v2.1.1）：

- **支持，但 Garmin 只声明「编译过」，并发运行只在 nRF5340 的默认配置上测过。** `samples/ble_ant_app_hrm/sample.yaml` 的单核测试项列了 `nrf54l15dk/nrf54l05|nrf54l10|nrf54l15/cpuapp`，标 `build_only: true`。集成说明写「同时打开 `CONFIG_BT` 和 `CONFIG_ANT` 即可评估多协议」；release notes 2.1.0、2.1.1 的限制写「与 BLE 的多协议共存只在提供的默认示例配置（`hci_ipc`）上测过」，`hci_ipc` 是 nRF5340 网络核镜像。
- 两个协议栈都在 Nordic 的 MPSL（多协议服务层）上按时间片分无线电，这是官方支持的结构。我们的用法（ANT 最多 15 通道 + BLE 中心 6 连接 + 扫描）比示例重，**无线电时间够不够、会不会丢包要实机测**（第 9 节）。

来源：[sdk-ant compatibility](https://github.com/ant-nrfconnect/sdk-ant/blob/main/doc/compatibility.rst)、[release notes 2.1.1](https://github.com/ant-nrfconnect/sdk-ant/blob/main/doc/releases/release-notes-2.1.1.rst)、[release notes 2.1.0](https://github.com/ant-nrfconnect/sdk-ant/blob/main/doc/releases/release-notes-2.1.0.rst)、[integration notes](https://github.com/ant-nrfconnect/sdk-ant/blob/main/doc/integration_notes.rst)、[ble_ant_app_hrm/sample.yaml](https://github.com/ant-nrfconnect/sdk-ant/blob/main/samples/ble_ant_app_hrm/sample.yaml)。

## 5. 构建

工具链全部装在主 checkout 的 `.toolchain/ncs/`，只从官方源下载，可重跑：

```
bash firmware/sensor-hub/tools/setup-ncs.sh            # nrfutil（files.nordicsemi.com）→ sdk-manager 装 NCS v3.2.4 工具链
                                                       # → west init sdk-ant v2.1.1 → west update（拉 sdk-nrf v3.2.4 等）
cp firmware/sensor-hub/app/local.conf.example firmware/sensor-hub/app/local.conf   # 选评估密钥（gitignored）
bash firmware/sensor-hub/tools/build.sh <板> [模组]     # 输出 firmware/build/hub-<板>[-模组]/merged.hex
```

| 目标 | 命令参数 | 结果（2026-12-01，本机 Windows 11） | Flash | RAM |
|---|---|---|---|---|
| **E73-2G4M54LP(10)**（主选） | `nrf54l15dk/nrf54l10/cpuapp e73_2g4m54lp` | 通过，无警告 | 185,260 B / 1012 KB（17.9%） | 58,404 B / 192 KB（29.7%） |
| nRF54L15 DK 上的 nRF54L10 | `nrf54l15dk/nrf54l10/cpuapp` | 通过 | 185,276 B / 1012 KB | 58,404 B / 192 KB |
| nRF54L05 | `nrf54l15dk/nrf54l05/cpuapp` | 通过 | 185,276 B / 500 KB（36.2%） | 58,404 B / 96 KB（59.4%） |
| nRF54L15 | `nrf54l15dk/nrf54l15/cpuapp` | 通过 | 185,228 B / 1428 KB（12.7%） | 58,404 B / 188 KB（30.3%） |
| E73-2G4M08S1C（退路） | `nrf52840dk/nrf52840 e73_2g4m08s1c` | 通过 | 179,648 B / 1 MB（17.1%） | 56,580 B / 256 KB（21.6%） |
| nRF52840 DK | `nrf52840dk/nrf52840` | 通过 | 179,648 B / 1 MB | 56,580 B / 256 KB |

模组目标是「DK 板级 + `app/boards/<模组>.overlay`」，经 `EXTRA_DTC_OVERLAY_FILE` 传入（sysbuild 只把这类变量转给应用镜像）。

## 6. 模组选型

### 6.1 sdk-ant 支持哪些 nRF54L

sdk-ant v2.1.0 / v2.1.1（对应 nRF Connect SDK v3.2.4）支持 nRF54L05、nRF54L10、nRF54L15（还有 nRF54LM20），只支持安全域 `cpuapp` 目标，不支持 `/ns`。v2.0.0（NCS v2.9.2）只支持 nRF54L15。来源：sdk-ant `doc/compatibility.rst` 表格、`doc/releases/release-notes-2.1.0.rst`「Libraries and samples now support nRF54L05, nRF54L10」、根 `Kconfig` 的 `depends on … SOC_NRF54L05 || SOC_NRF54L10 || SOC_NRF54L15`。

### 6.2 内存够不够

实测（第 5 节表）：ANT 协议栈（15 通道）+ BLE 中心（6 连接）+ MPSL + 我们的固件，Flash 约 181 KB，RAM 约 57 KB。按链接映射粗算，`libant.a` 约占 35 KB Flash；BLE 控制器和主机是最大的一块。

| 芯片 | Flash | RAM | 装得下吗 |
|---|---|---|---|
| nRF54L05 | 500 KB，用 36% | 96 KB，用 59% | 装得下，但 RAM 只剩 38 KB：加 MCUboot、BLE 绑定、更多连接或日志时最先不够 |
| nRF54L10 | 1012 KB，用 18% | 192 KB，用 30% | 装得下，余量足 |
| nRF54L15 | 1428 KB 可用，用 13% | 188 KB 可用，用 30% | 装得下，比 L10 多出的内存用不上 |

以上不含引导程序（第 7 节方案 B 再加约 30~40 KB Flash）。

### 6.3 两种模组对比

| 项目 | E73-2G4M54LP(10)（主选） | E73-2G4M08S1C（退路） |
|---|---|---|
| 芯片 | nRF54L10（同系列有 (05) nRF54L05、(15) nRF54L15） | nRF52840 |
| 内核 | Cortex-M33 128 MHz（+ RISC-V 协处理器，不用） | Cortex-M4F 64 MHz |
| Flash / RAM | 1012 KB / 192 KB（(05) 500/96，(15) 1524/256） | 1 MB / 256 KB |
| 接收电流 | 约 3.4 mA（BLE 1 Mbps） | 约 7.7 mA（Ebyte 页，DC/DC 3 V，1 Mbps） |
| 发射电流 | 约 4.8 mA @ 0 dBm | 约 7.3 mA @ 0 dBm（Ebyte 页表格，列对应关系按推断） |
| 休眠 | 约 0.7 µA（System OFF） | 芯片规格书约 0.4 µA（System OFF，未逐项核对模组页） |
| 最大发射功率 | 7 dBm（(15) 8 dBm） | 8 dBm |
| ANT 支持 | sdk-ant v2.1.x，NCS v3.2.4 | sdk-ant v1.2 起，NCS v2.6 起 |
| 32.768 kHz 晶体 | **模组内置**（ANT 必需） | **模组没有**：XL1/XL2 引出到 11、13 脚，主板要加晶体 |
| 尺寸 | 12.0 × 17.2 mm，0.8 g | 13 × 18 mm |
| 封装 | 40 脚 LGA（焊盘在底部，要钢网和回流，手焊困难） | 43 脚贴片 |
| 天线 | PCB 板载 | PCB 板载 |
| 调试口 | 11 脚 SWCLK、12 脚 SWDIO、19 脚 nRESET | 39 脚 SWCLK、37 脚 SWDIO、26 脚 RST |
| 淘宝价（2026-12-01） | 系列「¥11.79 起」（搜索列表页；具体到 (10) 的价格要登录进商品页，没核实） | ¥35.63~35.93（亿佰特店，搜索列表页） |

来源：亿佰特官网 [E73-2G4M54LP(10)](https://www.ebyte.com/product/3044.html)、[E73-2G4M54LP(05)](https://www.ebyte.com/product/3046.html)、[E73-2G4M08S1C](https://www.ebyte.com/product/444.html) 的参数表和引脚表（2026-12-01 读取）；[E73-2G4M 系列选型](https://www.ebyte.com/news/5004.html)；淘宝价格来自 openride-notes ant-options.md 的搜索记录。

**推荐 E73-2G4M54LP(10)，即料号后缀 `(10)`。** 理由：

1. 装得下且有余量：见 6.2。(05) 也装得下，但 RAM 已用 59%，以后加引导程序、绑定、连接数时最先不够；(15) 多出的内存用不上。(05) 和 (10) 的差价没核实（G9），差价小就选 (10)。
2. 收发电流不到 52840 的一半，模组自带 32.768 kHz 晶体，主板少一颗晶体。
3. 体积更小。
4. 代价：LGA 封装只能贴片回流；nRF54L 的 sdk-ant 支持是 2025 年才加的，比 52840 新。

(15) 是同尺寸同引脚的直接替换，以后内存不够时换料不改板。

### 6.4 引脚（占位，待主板引脚定）

E73-2G4M54LP 的 UART 先沿用 nRF54L15 DK 的 uart20 引脚，模组都引出了：

| 信号 | 芯片脚 | 模组脚 | 接主控 |
|---|---|---|---|
| UART TX（中心发） | P1.04 | 7 | 主控 RX |
| UART RX（中心收，兼作 System OFF 唤醒） | P1.05 | 15 | 主控 TX |
| RTS（中心输出） | P1.06 | 14 | 主控 CTS |
| CTS（中心输入） | P1.07 | 16 | 主控 RTS |
| nRESET | — | 19 | 主控 GPIO 或 TCA9535（占位） |
| SWCLK / SWDIO | — | 11 / 12 | 测试焊盘 |
| VDD / GND | — | 9 / 10、30、31、37~40 | 3.3 V |

nRF54L 的 uart20/21/22 只能用 P1 口的脚，换脚时从 P1.02~P1.14 里挑。模组是否带 DC/DC 电感公开资料没写，固件先用 LDO 模式（两种情况都能工作）。E73-2G4M08S1C 的对应关系写在 `app/boards/e73_2g4m08s1c.overlay`。

## 7. 烧录和升级

### 7.1 首次烧录（SWD）

模组的 SWDIO、SWCLK、nRESET、VDD、GND 引到主板测试焊盘。工具任选：

```
# J-Link（要支持 nRF54L 的新版 J-Link 软件）或 nRF54L15 DK 的板载调试器（Debug Out 口接模组）
west flash -d firmware/build/hub-<目标>
# 或 nrfutil device（Nordic 官方，烧 merged.hex）
nrfutil device program --firmware firmware/build/hub-<目标>/merged.hex --options chip_erase_mode=ERASE_ALL
# 或 pyOCD + DAPLink（需要带 nRF54L 支持的 pyOCD 版本，未验证）
pyocd flash -t <nrf54l 目标名> firmware/build/hub-<目标>/merged.hex
```

### 7.2 以后升级：两条路

| | A：57X 用两根 GPIO 模拟 SWD 烧录 | B：nRF54L 里放 UART 引导程序（MCUboot 串口恢复模式） |
|---|---|---|
| 主控要加的东西 | SWD 位操作、ARM 调试端口（nRF54L 是 ADIv6 的 CoreSight，比老芯片复杂）、nRF54L 的 RRAM 写入流程、校验 | 复位线 + 现有 UART；SMP（mcumgr）客户端：串口帧（base64 + CRC16）+ CBOR 编码 |
| 主控引脚 | 多 2 根原生 GPIO（不能走 I2C 扩展芯片，太慢）；复位可以复用 | 不加 |
| 中心要加的东西 | 无 | MCUboot 约 30~40 KB Flash；每次复位多等几百毫秒的升级窗口 |
| 坏了能不能救 | 能：不依赖中心上的任何程序，空白芯片也能烧，工厂也可以用 | 能：MCUboot 本身不升级；复位后在等待窗口内收到 SMP 就进恢复模式，App 坏了也能重刷 |
| 风险 | ADIv6 和 RRAM 流程要逐步对照规格书实现，没有参考硬件很难调；SWD 线长、噪声 | MCUboot 和 SMP 都是 NCS 自带、量产常用的方案 |

**推荐 B。** 不占主控引脚，用的是 NCS 自带、成熟的组件，中心固件坏了也能经同一根 UART 救回来。A 留作以后的工厂烧录选项。保留 SWD 测试焊盘，首次烧录和 MCUboot 本身出问题时用。

不论哪条路，升级包里的中心 hex 链接了 `libant.a`：自制用户在本地编译、经码表固件升级带下去可以；公开发布带中心 hex 的码表固件，要先签 Garmin 授权（第 2 节）。

本轮只出方案，主控固件和中心固件都没加引导程序（第 9 节）。

## 8. 测试

```
. .toolchain/env.sh
cmake -S firmware/sensor-hub/test -B firmware/build/hub-test -G Ninja -DCMAKE_C_COMPILER=clang
cmake --build firmware/build/hub-test && ctest --test-dir firmware/build/hub-test
```

这两个测试也编进 `firmware/host_test`（名字 `hub_frame`、`hub_flow`），CI 的 `host-test` 任务跑。主控侧的名单和重发逻辑在 `host_test/test_hubctl.c`（FIRMWARE §16）。

| 测试 | 内容 |
|---|---|
| `hub_frame` | CRC 标准校验值；帧的逐字节格式；噪声、迟到的同步、坏 CRC、超长长度后能接着收下一帧；最长 `MainMsg`（12 个传感器带绑定字段）往返；主控客户端把 `Reading`、`Radar` 转成 `antp_reading_t`、`radar_snap_t`；其他 type 的帧和解不开的 payload 只计数；每个编码函数解出来是它说的那条消息 |
| `hub_flow` | `hub.c` 接桩无线电（3 个 ANT+ 设备：心率、功率、雷达；3 个 BLE 设备：心率、速度踏频、Varia 雷达），和主控客户端之间走真实帧：①上电 → 没密钥时扫描被拒 → 下发密钥 → 扫描每个设备只报一次 → 超时结束 → 名单下发 → 全部连上 → 读数值对；②中心复位后不连任何设备，主控重发密钥和名单后全部恢复；③名单缩短只关移出的，留下的不重连；没密钥时带 ANT+ 的名单被拒；④关闭途中晚到的数据页和连接成功被丢弃，移出名单或 IDLE 后晚到的连接被断开；⑤ANT+ 搜索超时 10 s 后重开，BLE 断开 5 s 后重连，IDLE 全关、ACTIVE 恢复，OFF 先回复再关机；⑥不认识的请求回 `UNSUPPORTED`，`req = 0` 不回复，没有 ANT 协议栈时密钥被拒 |

守卫都做过反证：把「关闭中的通道不复用」「每次扫描只报一次」「同时只建一个连接」「只接受连接中的连接结果」逐个改坏，对应测试都会失败。

2026-12-01 结果：`hub_frame` 49 项、`hub_flow` 536 项检查，全部通过。

## 9. 缺口

| 编号 | 缺口 | 说明 |
|---|---|---|
| G1 | 没有实机测试 | 手上没有模组和 DK。没验证：ANT 和 BLE 并发时的丢包、1 Mbaud 与 SF32 的波特率误差、RTS/CTS 接法、System OFF 由 UART RX 唤醒、复位原因映射、射频性能 |
| G2 | 并发时序 | 无线电时间片争用、协议栈线程与 hub 线程的交错只在单线程桩里测了逻辑，本轮不测 |
| G3 | 灯光控制 | `LightCommand` 已定义，v1 回 `UNSUPPORTED`。ANT+ Bike Lights 规范没读到 |
| G4 | BLE 绑定 | `ble_bond` 字段保留。v1 不配对，要求加密的传感器连不上 |
| G5 | 引导程序 | 第 7 节方案 B 没做 |
| G6 | 模组板级定义 | E73 先用「DK 板级 + overlay」：UART、复位脚是占位；没有真正的模组板级定义（等主板引脚和模组是否带 DC/DC 电感确定） |
| G7 | 电量 | BLE 电池服务、ANT+ 公共页 82 的电量没上报 |
| G8 | ANT+ 页解析 | 沿用 `firmware/core/antp.c`，它本身还没对照官方 ANT+ 规范核对（antp.h 注释） |
| G9 | 淘宝价格 | (05)/(10)/(15) 各自的价格要登录进商品页，没核实 |

## 10. 集成到主控（2026-12-01 已做）

| 文件 | 改动 |
|---|---|
| `proto/openride/hub/hub.proto` | 从 `firmware/sensor-hub/proto/` 挪过来；`firmware/tools/gen_proto.sh` 一起生成，CI 的 `proto` 任务检查没过期。中心自己的生成脚本删掉 |
| `firmware/hal/hal_hub.h`、`firmware/port/sifli/hub.c` | 替换 `hal_ant.h`、`ant.c`：UART 1 Mbaud、RTS/CTS（`hwfc = 3`）、电源和复位线；串口名是 Kconfig `OPENRIDE_HUB_UART`。引脚表 `HUB_*` 照 [旧版接线](https://github.com/PathGao/openride/blob/38c76fa/docs/PROTOTYPE.md) 3.1 给 D52M 的焊盘：TX PA24、RX PA25、CTS PA26、电源 PA32；RTS（3.1 没有空脚）和复位（3.2 在 TCA9535 P03）占位 |
| `firmware/services/svc_hub.c`、`svc.h` | 替换 `svc_ant.c`：`hub_client` 解帧，`core/hubctl` 管名单；`Reading`、`Radar`、断开转成 `MSG_SENSOR_READING`、`MSG_SENSOR_RADAR`、`MSG_SENSOR_DOWN` 给 `sensors`，每种类型的连接状态用 `MSG_HUB_LINKS` 给 `ble` |
| `firmware/core/hubctl.c/.h`（新） | 配对名单只存 57X：中心复位后先发密钥再发名单；名单进键值区之前，缺哪种类型就开扫描收第一个 |
| `firmware/services/svc_sensors.c`、`core/sensors.c/.h` | 加 `sensors_feed_reading`（原 `sensors_feed_ant` 的后半段）和 `sensors_feed_radar`；`sensors_get` 直接给 `radar_snap_t`。`sensors_feed_ant` 删掉 |
| `firmware/core/ant.c/.h`、`ant_msg.c/.h`、`host_test/test_ant.c` | 删掉；`antp` 的测试留在 `test_antp.c` |
| `firmware/core/copro.c` | `copro_hub_cfg`，探测改成 `GetInfo` |
| `firmware/host_test/CMakeLists.txt`、`.github/workflows/` | `hub_client` 和这里的测试并进去；`host-test` 按 `OPENRIDE_BLE_SENSORS_57X` 开、关各跑一遍，`sifli` 两种都编 |

和原清单不同的一处：**`port/sifli/ble_zbt.c` 的传感器扫描和 GATT 客户端没删**（用户 2026-12-01 要求）。它照旧编译，只在 `OPENRIDE_BLE_SENSORS_57X` 打开时启动；这时 `hubctl` 下发的名单只含 ANT+，扫描不开 BLE。

还没做的：

| 编号 | 缺口 |
|---|---|
| I1 | 手机的 `SensorCommand`（扫描、配对、删除）还没接到 `hubctl`；名单不进键值区，57X 重启后重新收第一个 |
| I2 | 暂停熄屏时 `SetPower{IDLE}`、关机时 `SetPower{OFF}` 没接，中心有板就一直开 |
| I3 | [主板](../hardware/mainboard/)已按 E73 预留 UART 流控和复位。真板须验证双方复位、独立断电及流控恢复 |
| I4 | 自检横幅「ANT+ 模块故障：只连接蓝牙传感器」是 D52M 时的文字，O3 下中心坏了蓝牙传感器也没了，要改 `ui/text.def` |

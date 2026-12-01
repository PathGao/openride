# 手机 ↔ 码表 BLE 协议

链路版本：`LINK_VERSION_1`（草案，2026-11-30）。消息定义的唯一来源是 `proto/openride/link/*.proto`，本文写 GATT、分片、流控、时序、状态机和错误处理。改协议要在同一个提交里改 `.proto`、本文和两端代码。

标「待核」的是查不到资料或需要在开发板上实测的地方。

## 0. 术语

| 词 | 意思 |
|---|---|
| GATT、服务、特征 | BLE 上的数据表。一个服务下挂几个特征，每个特征是一个可写或可订阅的数据槽 |
| CCCD | 特征上的订阅开关。手机写它，码表才能往这个特征发通知 |
| Write / Write Without Response | 带响应的写入要对端回一个确认，慢但知道送达；不带响应的不回确认，吞吐高 |
| Notify（通知） | 码表主动发给已订阅的手机，不回确认 |
| ATT MTU | 一次写入或通知能带的最大字节数，含 3 字节 ATT 头。连接后两端协商 |
| DLE | 数据长度扩展。把链路层单包从 27 字节放大到 251 字节 |
| PHY | 无线物理层速率。2M 比 1M 快一倍 |
| 连接间隔 | 两端约定每隔多久收发一次。越短越快，也越费电 |
| 绑定 | 配对后两端存下密钥，以后连上自动加密，不用再确认 |
| protobuf | 把消息编成字节的格式。每个字段有编号，旧代码遇到不认识的编号直接跳过，所以能加字段而不破坏旧端 |
| nanopb | protobuf 的 C 实现，不用动态内存。字符串、bytes、数组的上限写在 `.options` 文件里，超过上限的消息解码失败 |
| varint、zigzag | protobuf 的变长整数，数越小占字节越少。zigzag 先把负数映射成小正数，让 -1 也只占 1 字节 |
| 分片 | 一条消息比一次写入大时，切成几次写入或通知 |
| 窗口 | 文件传输时，发送方在收到确认前最多能多发的字节数 |

建议实现顺序：§3–§8 和 §10（能连上、能收发一条消息）→ `TimeSync`、`DeviceStatus` → §13.3 导航 → §11 传输和 §13.4 底图 → 其余。

## 1. 原则

- 一个 GATT 服务，两个特征（手机写、码表通知）。新功能是新消息加新 `Feature` 值，不加特征，手机不用重新配对或清 GATT 缓存。
- 消息用 protobuf 编码，码表用 nanopb，手机用 protoc lite。
- 链路上的坐标一律 WGS-84。GCJ-02 只在手机端高德模式内部出现，进出链路前由手机转换（AGENTS.md）。
- 小包优先：控制消息（含路线、转向）永远排在底图块前面，底图块排在后台文件块前面。
- 码表断开手机后照常工作：保留最后的路线和底图，用自己的 GNSS 继续算进度。

## 2. 角色与安全

| 项 | 约定 |
|---|---|
| 角色 | 码表对手机是外设（peripheral），对心率、功率等传感器是中心（central）。SF32LB52 支持两者同时工作（docs/research/sf32lb52.md §8） |
| 手机连接数 | v1 只接受一个手机连接，第二个手机连上后码表回 `DeviceHello{code: BUSY}` 并断开。码表同时还连心率、功率、速度踏频等传感器，总连接数约 4 个；SDK 例程按 8 个连接分配，控制器实际上限待核（T12） |
| 配对 | LE Secure Connections + 数字比较：码表声明 IO 能力 DisplayYesNo，码表屏和手机系统弹窗显示同一个 6 位数，两边都要按确认。码表只在用户打开「配对手机」菜单时接受新绑定。SiFli 主机栈是否支持 LE Secure Connections 和数字比较，本地资料（SiFli-Bluetooth Kconfig）里没找到相关选项，待核（T11） |
| 权限 | RX 写入和 TX 的 CCCD 都要求加密且经过认证（MITM）。未加密时码表忽略 RX、不发 TX |
| 广播 | 广播包带 128 位服务 UUID，扫描响应带名称 `OpenRide XXXX`（序列号后 4 位） |

注意：Android 的绑定是系统级的，同一台手机上任何有蓝牙权限的 App 都能连上已绑定的码表并写 RX。所以插件消息里的 `source_id` 只是标签，不是安全边界。码表靠限频（§13.10）防止刷屏。

## 3. GATT

UUID 基：`4f52xxxx-c367-439f-af2a-d3a7fb4d538b`

| 项 | UUID | 属性 |
|---|---|---|
| openride 服务 | `4f520001-c367-439f-af2a-d3a7fb4d538b` | 主服务 |
| RX（手机 → 码表） | `4f520002-c367-439f-af2a-d3a7fb4d538b` | Write、Write Without Response；加密 + 认证 |
| TX（码表 → 手机） | `4f520003-c367-439f-af2a-d3a7fb4d538b` | Notify；CCCD 加密 + 认证 |
| Device Information | `0x180A` | 标准服务：厂商、型号、固件版本，给通用工具看 |
| Battery | `0x180F` | 标准服务：电量 |

码表每次固件升级后发一次 Service Changed，让手机丢掉旧的 GATT 缓存。

## 4. 链路参数

| 项 | 约定 | 说明 |
|---|---|---|
| ATT MTU | 码表在 MTU 交换里回复自己支持的值，目标 247 | 247 + 4 字节 L2CAP 头正好装进一个 251 字节的 LL 包。Android 14 起，不管 `requestMtu` 传什么值，系统都向对端请求 517，之后的请求被忽略（Android 14 行为变更说明），所以实际 MTU 由码表的回复决定，取 min(517, 码表值)。iOS 由系统协商。两端一律按 `onMtuChanged` 或协商结果算块大小（§6），不假设 247。码表栈支持的最大 MTU 待核（T1） |
| 数据长度扩展（DLE） | 251 | 码表连接后主动发起；多数 Android 栈也会自动发起 |
| PHY | 优先 2M，不支持退回 1M | 手机连接后调 `setPreferredPhy(2M, 2M)`，码表也可主动发起。SF32LB52 规格书写了 1M/2M，没写 Coded PHY |
| 连接间隔 | 传输时短，骑行中约 200 ms，熄屏待机约 1 s | 传文件、推底图前手机调 `requestConnectionPriority(HIGH)`，传完调回 `BALANCED`。码表在传输结束 10 s 后请求约 200 ms，熄屏（ui.md 3.2）后请求约 1 s，亮屏后请求回 200 ms。这两个值和 PROTOTYPE.md「功耗」的估算前提一致，具体值以耗电实测为准（T10） |
| 写入方式 | `Hello` 用 Write（带响应），其余用 Write Without Response | 链路没加密或认证不够时，带响应的写入会收到 ATT 错误，手机知道没送达；不带响应的写入（Write Command）没有回复，码表直接丢掉，手机不知道 |

Android 同一时刻只允许一个未完成的 GATT 操作，Write Without Response 也要等上一次的 `onCharacteristicWrite` 回调（Android 13 起 `writeCharacteristic` 返回 `ERROR_GATT_WRITE_REQUEST_BUSY` 时稍后重试）才能发下一包，这就是手机侧的流控。iOS 要先查 `canSendWriteWithoutResponse`，为 false 时等 `peripheralIsReady(toSendWriteWithoutResponse:)`。码表侧发通知时，协议栈缓冲满就等发送完成事件再发（SiFli 主机栈的具体接口待核，T1）。

## 5. 分片与重组

一条 protobuf 消息（手机发 `PhoneMsg`，码表发 `DeviceMsg`）切成若干分片，每个分片是一次 ATT 写入或一次通知：

```
字节 0      头：bit7 START，bit6 END，bit5..0 序号（每个方向各自 0..63 循环）
字节 1..    消息字节，最多 MTU - 3 - 1 字节
```

- 一条消息 = 从 START 分片到 END 分片。只有一片的消息 START 和 END 同时置位。
- 发送方不交错两条消息。一条消息的所有分片连续发出，优先级只在消息之间起作用（§6）。
- 接收方遇到序号跳号、消息中途出现 START、没有 START 的续片，丢掉半条消息、计数并记日志，等下一个 START 重新开始。链路层保证送达和顺序，所以序号只用来查实现错误，不用于重传。跳号的那一片本身是 START 时，丢掉的是之前的半条，从这一片重新开始收。每个连接的第一片不检查序号：App 重启而链路没断时（§10.2），码表的发送序号不会归零（2026-12-01 随 App 实现补）。
- 重组后的消息超过本端 `max_message` 时，丢弃。
- `max_message`：码表必须不小于 nanopb 生成的 `openride_link_PhoneMsg_size`（当前 6159 字节，最大的是带海拔的 `RoutePart`），建议 8192。手机不小于 `openride_link_DeviceMsg_size`（当前 2236 字节）。改 `.proto` 或 `.options` 后要重新核对这两个数（2026-11-30 `Settings` 加字段后、2026-12-01 加语音片段、雷达、配件事件、换挡建议后，都用 nanopb 0.4.9.3 重新生成核对过，两个数没变）。

## 6. 发送队列与优先级

每端只有一个发送者，按三个队列严格优先：

```
CONTROL    除 TransferChunk 外的所有消息（Hello、Result、NavState、RoutePart、Alert、VoiceClip、TransferAck ...）
MAP_FRAME  TRANSFER_MAP_FRAME 的 TransferChunk
FILE       其他传输的 TransferChunk（矢量包、FIT、OTA、布局、样式、路书）
```

- 每发完一条消息，从最高的非空队列取下一条。
- `TransferEnd` 和本传输的块走同一个队列（底图帧在 MAP_FRAME，其余在 FILE），不进 CONTROL。否则严格优先会让它越过还在排队的块，接收方收到 End 时数据不全（2026-12-01 App 的假码表测试发现）。
- `TransferChunk` 的大小按「编码后整条消息正好装进一个分片」来取，所以控制消息最多等一个分片。块数据长度：

  `data 长度 = MTU - 3（ATT 头） - 1（分片头） - 14（信封和块字段开销）`

  14 字节在 `xfer_id < 128`、`offset` 任意 32 位值时成立（已用 protoc 编码实测：MTU 185/247/517 时块数据分别为 167/229/499 字节，整条消息正好 MTU − 4；MTU 23 时只有 5 字节，整条消息 17 字节（varint 变短，比 MTU − 4 还少 2 字节），装得下但吞吐极低。2026-12-01 用 nanopb 0.4.9.3 编码复核，`firmware/host_test/test_link.c`）。`xfer_id` 在 1–127 内循环分配。
- 偏航重算时，新路线和转向在 CONTROL 队列，自然先于底图块。手机还要取消正在传的旧底图帧（§13.4）。
- `VoiceClip` 在 CONTROL 队列（语音晚了就没用，要排在底图前）。它的 `data` 长度和 `TransferChunk` 一样按一个分片取，所以别的控制消息最多等一个分片（§13.13）。

## 7. 编码

| 方案 | 结论 |
|---|---|
| protobuf + nanopb / protoc lite | 采用。字段可增不可改的演进规则现成，两端从同一份 `.proto` 生成，未知字段自动跳过。nanopb 静态分配，许可证 zlib；protobuf-javalite 许可证 BSD-3，都与 Apache-2.0 兼容 |
| 手写二进制结构体 | 不用。每加一个字段都要两端手改解析，版本兼容全靠人记 |
| CBOR / MessagePack | 不用。没有 schema，字段名或键号的约定还是要另写一份，等于第三处真值 |

生成：

```
码表   nanopb_generator -I proto -D <固件生成目录> proto/openride/link/*.proto
       （上限在同目录的 *.options 里，改字符串、bytes、repeated 字段时同步改）
手机   protobuf Gradle 插件，java { option "lite" }，可加 kotlin { option "lite" }
```

2026-11-30 用 nanopb 0.4.9.3（C）和 grpcio-tools 自带的 protoc（Python 输出）生成过，无错误。固件的 nanopb 运行时用同一版本 0.4.9.3，不用 SiFli SDK 自带的 0.4.6（FIRMWARE §6）。Kotlin/Java lite 已于 2026-12-01 用 protobuf Gradle 插件 0.10.1 + protoc 4.36.2 生成并编译通过（`android/core`）。手机和 nanopb 的字节一致性靠 `proto/testdata` 的共享向量（ANDROID 第 16 节「协议一致性」）。

**长度上限**：字符串、bytes、数组的上限只写在 `.options` 里（字符串上限含结尾 0，所以能放的字节数是上限减 1）。码表 nanopb 遇到超长的字段整条消息解码失败，按 §8 丢弃，不会回 `BAD_REQUEST`。所以发送方必须自己截断：手机发文本前按 UTF-8 字符边界截到上限以内。protoc 生成的 Kotlin 代码不知道这些上限，建议 App 子项写一个小脚本从 `.options` 生成 Kotlin 常量，不手抄第二份。

## 8. 请求与回复

- 手机发的请求带 `req`：本连接内从 1 递增。不需要回复的消息（`PhoneLocation`、`NavState`、`RoutePart`、`MapProviderStatus`、`CustomFields` 等）填 0。
- 码表的回复回显 `req`。主动推送填 0，包括请求引发的后续推送（如订阅后的 `LiveData`）。码表发的 `NavControl`、`RouteRequest`、`MapViewRequest` 也是推送，手机不回复，用后续的 `NavState`、`RoutePart`、底图帧作答。
- 文件传输消息按 `xfer_id` 对应，不按 `req`。只有手机发的 `TransferBegin` 和 `DownloadRequest` 带 `req`，以便拒绝时用 `Result` 回显，码表回 `DownloadRequest` 的那条 `TransferBegin` 也回显它；其余 `Transfer*` 填 0，超时和重发按 §11，不按本节的 5 s。
- `PhoneMsg.result` 在 v1 不用：手机不接受码表发起的 `TransferBegin`（下载）时回 `TransferCancel{原因}`。
- 没有专门回复消息的请求，回 `Result`。
- 码表收到能解码但 `body` 不认识（新版手机发的新消息）时，`req ≠ 0` 回 `Result{UNSUPPORTED}`，`req = 0` 忽略。解码失败时丢弃并记日志，请求方超时。
- 手机最多同时有 4 个未回复的请求。码表接收队列至少能放 8 条消息。
- 超时：默认 5 s（`Hello` 例外，见 §10.2）。超时后重试一次，再失败报错给用户。协议里的请求都可以安全重试：查询类无副作用；`Alert`、`Notification` 同 id 再发是替换；删除第二次回 `NOT_FOUND` 视为成功；`SetSettings` 带 `base_revision`，第一次其实已生效而回复丢了时，重试会收到 `CONFLICT`，紧跟的 `Settings` 已含本次改动，手机以它为准。

| 请求 | 回复 |
|---|---|
| `Hello` | `DeviceHello` |
| `TimeSync`、`LiveSubscribe`、`Alert`、`AlertDismiss`、`Notification`、`NotificationDismiss`、`DeleteRide`、`DeleteVectorPack`、`PutLayout`、`SensorCommand(SCAN_START/STOP)` | `Result` |
| `GetSettings`、`SetSettings` | `Settings`（全部字段，回显 `req`）；冲突时回 `Result{CONFLICT}`（回显 `req`），紧接着推一条 `Settings`（`req = 0`） |
| `GetLayoutInfo` | `LayoutInfo` |
| `ListRides` | `RideList`（一页） |
| `ListVectorPacks` | `VectorPackList`（一页） |
| `SensorCommand(LIST/PAIR/FORGET)` | `SensorList` |
| `DownloadRequest` | `TransferBegin` 或 `Result` 错误 |
| `TransferBegin`（手机发起） | `TransferReady` 或 `Result` 错误 |
| `OtaApply` | `OtaStatus` |

## 9. 版本与兼容

三层，各管一件事：

1. **功能**（`Feature`）：日常演进都在这一层。新消息、新字段配一个新 `Feature` 值，对端在 `Hello`/`DeviceHello` 里声明了才用。App 的界面入口按功能开关，不按固件版本号判断。
2. **字段**：proto3 规则。字段号和枚举值不改号、不复用，删除写 `reserved`。新加的字段旧端会跳过，所以新字段的默认值（0、空）必须表示「旧行为」。
3. **链路版本**（`LinkVersion`）：只有旧端无法忽略的改动才升，例如分片格式变了。目标是永远不升。

AGENTS.md 要求「改协议要同步改版本号」，在本协议里指的是加 `Feature` 值，必要时才升 `LinkVersion`。不另设整体版本号：只有一个数时，App 只能按「固件 ≥ x.y」判断能力，第三方固件或回退的固件就会判断错。

兼容判定（码表做）：

```
手机 link_version < 码表 min_link_version  →  DeviceHello{code: INCOMPATIBLE}
手机 link_version > 码表 link_version      →  按码表版本工作（手机必须向下兼容）
```

`INCOMPATIBLE` 时码表只处理升级需要的消息，App 提示升级固件或 App。

**OTA 通道冻结**：`Hello`、`DeviceHello`、`Result`、`Transfer*`、`OtaApply`、`OtaStatus` 和分片格式在任何链路版本下都不做不兼容改动。这样新 App 总能给老固件升级。

## 10. 会话建立

### 10.1 时序

```
手机                                              码表
 |-- 连接 ---------------------------------------->|
 |<========== 加密（首次为配对，码表上确认） =====>|
 |-- MTU 交换 / 2M PHY / DLE 251 ----------------->|
 |-- 发现服务，写 TX 的 CCCD ---------------------->|
 |-- Hello{link_version, features, max_message} -->|   Write（带响应）
 |<- DeviceHello{fw, features, max_message, code} -|
 |<- DeviceStatus ---------------------------------|   主动推送
 |<- OtaStatus（仅当上次升级有结果）---------------|
 |<- RouteRequest{route_id，没有路线为 0} ---------|
 |-- TimeSync ------------------------------------>|
 |-- LiveSubscribe ------------------------------->|
 |-- NavState / RoutePart（回应 RouteRequest）---->|   §13.3
 |-- MapProviderStatus（高德模式）---------------->|
 |   ... READY ...
```

写 CCCD 后 2 s 内没收到订阅确认，照样发 `Hello`：收到回复就证明订阅成功。

### 10.2 手机侧会话状态机

「—」表示这个状态下不会发生（不可达），实现里断言并记日志。

| 状态 \ 事件 | 连接成功 | 加密完成 | 加密失败 | 订阅完成 | DeviceHello OK | DeviceHello INCOMPATIBLE | DeviceHello BUSY | Hello 超时（3 s） | 断开 |
|---|---|---|---|---|---|---|---|---|---|
| DISCONNECTED | → SECURING | — | — | — | — | — | — | — | 无动作 |
| SECURING | — | → SUBSCRIBING | 断开 → NEED_PAIRING | — | — | — | — | — | → DISCONNECTED |
| SUBSCRIBING | — | — | — | 发 Hello → HELLO_SENT | — | — | — | — | → DISCONNECTED |
| HELLO_SENT | — | — | — | — | → READY | → OTA_ONLY | 断开 → DISCONNECTED，提示「码表已连着另一部手机」 | 重发，第 3 次超时断开 → DISCONNECTED | → DISCONNECTED |
| READY | — | — | — | — | — | — | — | — | → DISCONNECTED |
| OTA_ONLY | — | — | — | — | — | — | — | — | → DISCONNECTED |
| NEED_PAIRING | 不自动连接 | — | — | — | — | — | — | — | 无动作 |

- Hello 超时取 3 s、最多 3 次，和 §8 的默认 5 s 不同：Hello 没回复说明链路或码表有问题，要尽快断开重来。
- DISCONNECTED 按 1 s、2 s、4 s … 最长 30 s 退避重连。被 BUSY 断开的直接按 30 s 重试。
- 加密失败多是一端删了绑定（手机清了蓝牙配对或码表恢复出厂）。这时自动重连只会反复失败，所以进 NEED_PAIRING，App 提示「在码表上打开『配对手机』，再点重新配对」，用户点了才回到 DISCONNECTED 开始连接。
- App 重启而链路没断时，新进程从 DISCONNECTED 开始，连接和加密会立即完成，照常发 `Hello`。

### 10.3 码表侧会话状态机

码表同时只接一部手机。连上一部后停止可连接广播；若栈仍接受了第二个连接，对它的 `Hello` 回 `DeviceHello{code: BUSY}` 并断开，不影响已连接的那一部。

| 状态 \ 事件 | 连接建立 | 收到配对请求 | 用户在码表上确认 | 用户取消或 30 s 未确认 | 加密完成 | 加密失败 | 收到 Hello | 断开 |
|---|---|---|---|---|---|---|---|---|
| ADVERTISING | → LINKED，停止可连接广播 | — | — | — | — | — | — | 无动作 |
| LINKED（未加密，忽略 RX） | — | 「配对手机」菜单开着 → PAIRING；否则拒绝配对 | — | — | → SECURED | 断开 → ADVERTISING | 忽略 | → ADVERTISING |
| PAIRING（屏上显示 6 位数） | — | 忽略 | 等加密完成 | 拒绝配对，断开 → ADVERTISING | 存绑定 → SECURED | 断开 → ADVERTISING | 忽略 | → ADVERTISING |
| SECURED | — | 忽略 | — | — | — | — | 兼容：回 OK、推初始状态 → READY。不兼容：回 INCOMPATIBLE → INCOMPATIBLE | → ADVERTISING |
| READY | — | 忽略 | — | — | — | — | 回 OK，重推初始状态（App 重启） | 按 §10.4 清连接状态 → ADVERTISING |
| INCOMPATIBLE | — | 忽略 | — | — | — | — | 重新判定 | → ADVERTISING |

界面「手机连接」（ui.md 3.1）由它投影：没有绑定 = 未配对，PAIRING = 配对中，ADVERTISING 且有绑定 = 断开（重连中），READY = 已连接，INCOMPATIBLE = 版本不兼容。

### 10.4 每个连接独有的状态

断开时清掉：实时数据订阅、进行中的 `TRANSFER_MAP_FRAME`、`req` 计数、分片序号。`xfer_id` 也只在本连接内有意义：断开后接收方忘掉旧号，新连接上同号的 `TransferBegin` 按新传输处理，不当作旧传输的重发（2026-12-01 加）。

断开时保留：码表上的路线和最后一帧底图、可续传传输的已收部分（§11.6）、设置和布局。同一连接上再收到 `Hello`（App 重启）是合法的，码表重新回复并重新推送初始状态。

## 11. 文件传输通道

`transfer.proto`。底图帧、矢量包、样式、布局、FIT、OTA、路书共用一套。

### 11.1 种类

| 种类 | 方向 | 落到哪 | 可续传 | 完整性校验 | 并发 |
|---|---|---|---|---|---|
| `MAP_FRAME` | 手机 → 码表 | PSRAM | 否 | CRC-32 | 同时只有 1 个，新帧隐式取消旧帧 |
| `VECTOR_PACK` | 手机 → 码表 | 数据盘 `/maps/<pack_id>.map` | 是 | SHA-256 | 与 MAP_FRAME 之外的种类共用 1 个名额 |
| `MAP_STYLE` | 手机 → 码表 | 数据盘 `/styles/default.style` | 否（小文件，重传） | SHA-256 | 同上 |
| `LAYOUT` | 双向 | 数据盘 `/config/layout.json` | 否 | SHA-256 | 同上 |
| `ROUTE_FILE` | 手机 → 码表 | 数据盘 `/routes/<name>` | 否 | SHA-256 | 同上 |
| `RIDE_FIT` | 码表 → 手机 | 手机存储。码表上是 `/activities/<ride_id>.fit` | 是 | SHA-256 | 同上 |
| `FIRMWARE` | 手机 → 码表 | SD NAND 原始分区里的升级暂存区，不在数据盘上（自定方案，SDK 没有，见 §13.12） | 是 | SHA-256 + 签名（待定） | 同上 |

「数据盘」是码表 SD NAND 上的 FAT32 分区，目录以 FIRMWARE.md §9.1 为唯一定义，上表只是摘录。

`TransferBegin.name` 的含义：`VECTOR_PACK` 填 `pack_id`，`RIDE_FIT` 填 `ride_id`，`ROUTE_FILE` 填不带目录的文件名，`MAP_STYLE`、`LAYOUT` 在 v1 各只有一个文件，填空。目录由码表定，链路上不出现路径，防止手机写到别的目录。

每个方向最多同时 1 个 `MAP_FRAME` 加 1 个其他传输，其他传输超出时回 `Result{BUSY}`（`MAP_FRAME` 不回 BUSY，新帧取代旧帧）。`xfer_id` 由发起 `TransferBegin` 的一方分配，手机用奇数，码表用偶数，避免撞号。在 1–127 内按顺序循环（§6），一个号的上一次传输进入终态后才能再用；按顺序循环时，再用到同一个号前已经过了 63 次传输，迟到的旧消息早已到达并被丢弃。

### 11.2 消息流

```
发送方                                   接收方
 |-- TransferBegin{id, kind, size, sha256, meta} -->|
 |<-------- TransferReady{id, start_offset, window} |   或 Result 错误
 |-- Chunk{id, offset, data} ---------------------->|
 |-- Chunk ... （未确认字节 ≤ window） ------------->|
 |<-------------- TransferAck{id, offset, window} --|
 |-- Chunk ... ------------------------------------>|
 |-- TransferEnd{id} ------------------------------>|
 |<------------------- TransferDone{id, code} ------|   校验后
```

下载（码表 → 手机）先由手机发 `DownloadRequest`，码表回 `TransferBegin`，之后角色对调，手机回 `TransferReady` 并确认。

### 11.3 流控、确认与重传

BLE 链路层已经保证连接存活时不丢不乱，应用层的确认解决的是另外三件事：接收方处理慢（写 SD NAND）时让发送方停下、断线后知道哪些字节已经落盘、端到端校验重组和存储环节。

- **窗口**：接收方在 `TransferReady` 和每个 `TransferAck` 里给 `window`（字节）。发送方保证 `已发 - 已确认 ≤ window`。窗口为 0 时发送方暂停，等下一个 Ack。
- **窗口取多大**：吞吐上限约等于「窗口 ÷ 一次确认往返的时间」。往返按 2 个连接间隔算，高速传输时连接间隔约 15 ms，4 KB 窗口最多约 130 KB/s（推算）。建议接收方给自己的接收缓冲大小，不小于 8 KB。
- **确认时机**：接收方在以下任一情况发 Ack：未确认字节达到窗口一半；收到块后 200 ms 内没有新块；发现跳号。
- **确认的含义**：`offset` 是已连续收到并已持久保存的字节数。落盘类传输只确认已经写入并同步（sync）的字节，所以断线后可以从这里续传。
- **跳号**：收到的块 `offset ≠ 期望值` 时丢弃，回 `Ack{offset: 期望值, gap: true}`。发送方从这个 offset 重发（回退 N）。块越过窗口或越过 `total_size` 同样处理。重复块（offset 小于期望值）丢弃，不回 gap。
- **超时**：有未确认字节且 2 s 没有 Ack 进展，发送方从最后确认的 offset 重发。连续 3 次没进展，发 `TransferCancel{TIMEOUT}`，进入 FAILED。接收方 15 s 收不到块，释放状态（可续传的保留已收部分）。

### 11.4 发送方状态机

| 状态 \ 事件 | Ready | Ack 有进展 | Ack gap | Result 错误 | 2 s 无进展 | 发完数据 | Done OK | Done 错误 | 本地取消 | 对端 Cancel | 断开 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| BEGIN_SENT | 从 start_offset 发 → STREAMING | 忽略 | 忽略 | → FAILED | 重发 Begin，3 次 → FAILED | — | 忽略 | 忽略 | 发 Cancel → CANCELLED | → CANCELLED | → FAILED（可续传的记下 sha256） |
| STREAMING | 忽略 | 推进窗口 | 回退到 offset | → FAILED | 回退重发，3 次 → FAILED | 发 End → END_SENT | 拒绝（协议错误，→ FAILED） | → FAILED | 发 Cancel → CANCELLED | → CANCELLED | → FAILED（同上） |
| END_SENT | 忽略 | 忽略 | 回退到 offset → STREAMING | → FAILED | 重发 End，30 s 总超时 → FAILED | — | → DONE | → FAILED | 发 Cancel → CANCELLED | → CANCELLED | → FAILED（同上） |

DONE、FAILED、CANCELLED 是终态，之后到达的同 `xfer_id` 消息丢弃。

`END_SENT` 的总超时给 30 s，因为接收方可能要在数据盘上做最后的校验和改名。建议接收方边收边算 SHA-256，不在结尾重读文件。

### 11.5 接收方状态机

| 状态 \ 事件 | Begin | Chunk（offset = 期望） | Chunk（offset ≠ 期望或越窗） | End | 本地取消（U 盘模式、低电关机等） | 对端 Cancel | 15 s 无块 | 断开 |
|---|---|---|---|---|---|---|---|---|
| （无） | 查种类、空间、名额：通过 → 回 Ready → RECEIVING；否则回 `Result` 错误 | 丢弃 | 丢弃 | 回 `Done{BAD_REQUEST}` | — | 丢弃 | — | — |
| RECEIVING | 同 `xfer_id`：重回 Ready（Begin 重发）。不同 `xfer_id`、同为 MAP_FRAME：取消旧帧，按新 Begin 处理 | 写入，按 §11.3 回 Ack | 丢弃，回 `Ack{gap}`；重复块丢弃不回 | 已收齐：校验 → VERIFYING。没收齐：回 `Ack{offset: 期望值, gap: true}`，留在 RECEIVING（发送方在 END_SENT 收到 gap 回到 STREAMING） | 回 `Cancel{原因}` → 终态，可续传的保留 `.part` | → 终态，同左 | → 终态，同左 | → 终态，同左 |
| VERIFYING | 同 `xfer_id`：忽略 | 丢弃 | 丢弃 | 忽略（重发） | 等校验完再按结果处理 | 等校验完，丢弃结果 | — | 校验完照常落盘。下次同 `sha256` 的 Begin 回 `Ready{start_offset = total_size}`，发送方直接发 End |
| 终态 | 同 `xfer_id` 且未复用：丢弃 | 丢弃 | 丢弃 | 丢弃 | — | 丢弃 | — | — |

VERIFYING 结束回 `Done`：通过回 OK（落盘类已持久保存，矢量包见 §13.5）；失败时删 `.part`，回检查得出的错误码：校验不符 `CHECKSUM`，样式解析失败 `BAD_REQUEST`，地图或样式 major 不支持 `INCOMPATIBLE`（§13.5）。

「回 `Result` 错误」只适用于码表当接收方。手机当接收方（下载）不接受时回 `TransferCancel{原因}`（§8）。

### 11.6 续传

- 可续传的种类以 `sha256` 识别同一文件，不以文件名或 `xfer_id`。
- 码表把数据盘上未完成的文件存为 `/.incoming/<sha256 十六进制>.part`，旁边存一份进度文件（已同步的字节数，建议同时存 SHA-256 的中间状态，续传时不必重算前面的部分）。`FIRMWARE` 写升级暂存区，进度也存在原始分区（§13.12）。
- 发送方重新发 `TransferBegin`（新 `xfer_id`，同 `sha256`），接收方在 `TransferReady.start_offset` 给出已有字节数。
- 校验通过后，接收方把 `.part` 改名到正式位置（矢量包先改成 `.ready` 再安装，见 §13.5）。校验失败删掉 `.part`，回 `Done{CHECKSUM}`，发送方从 0 重来一次，再失败报错。
- 码表进入 U 盘模式时，对进行中的落数据盘传输发 `TransferCancel{STORAGE_BUSY}`，`.part` 保留。手机看到 `DeviceStatus.storage` 回到 `STORAGE_OK` 或 `STORAGE_FULL` 后续传。`FIRMWARE` 写原始分区，不受 U 盘模式影响。
- 数据盘识别不到或读写出错（`STORAGE_NO_CARD`、`STORAGE_UNREADABLE`）：同样取消，原因填 `NO_STORAGE`。数据盘恢复后 `.part` 还在就续传，不在就从 0 开始。

## 12. 消息清单

方向：P = 手机 → 码表，D = 码表 → 手机。队列见 §6。

| 功能 | 消息 | 方向 | 何时发 | Feature |
|---|---|---|---|---|
| 会话、设备信息 | `Hello` / `DeviceHello` | P / D | 订阅后 | — |
| 时间同步 | `TimeSync` | P | 会话就绪、每小时、手机时区变化 | TIME_SYNC |
| 电量与状态 | `DeviceStatus` | D | 就绪后一次，之后变化时 | — |
| 导航路线 | `RoutePart` | P | 开始导航、重算后；回应 `RouteRequest` | NAV |
| 导航状态 | `NavState` | P | 导航中每秒，状态变化立即 | NAV |
| 导航控制 | `NavControl`、`RouteRequest` | D | 用户在码表上操作；就绪后一次、缺段或路线代号对不上时（§13.3） | NAV / PHONE_NAV_CONTROL |
| 栅格底图 | `TransferBegin{MAP_FRAME}` + 块 | P | 手机决定出图时（只在 `map_visible` 时） | MAP_RASTER |
| 出图能力 | `MapProviderStatus` | P | 就绪后一次（高德模式），出图方式变化时 | MAP_RASTER |
| 出图请求 | `MapViewRequest` | D | 缩放、切朝向、近边缘、偏角过大 | MAP_RASTER / PHONE_MAP_PROVIDER |
| 帧结果 | `MapFrameStatus` | D | 每帧显示或丢弃后 | MAP_RASTER |
| 矢量包 | `TransferBegin{VECTOR_PACK}`、`ListVectorPacks`、`DeleteVectorPack` | P | 用户在 App 里下载、删除 | MAP_VECTOR |
| 样式 | `TransferBegin{MAP_STYLE}` | P | 用户改样式 | MAP_VECTOR |
| 手机位置注入 | `PhoneLocation` | P | 码表未定位时每秒（§13.6） | PHONE_LOCATION |
| 码表位置上报 | `DeviceLocation` | D | 订阅后按频率 | DEVICE_LOCATION |
| 实时数据 | `LiveData` | D | 订阅后按频率 | LIVE_DATA |
| 订阅 | `LiveSubscribe` | P | 就绪后、界面切换时 | — |
| 传感器管理 | `SensorCommand` / `SensorList` | P / D | 用户在 App 里管理传感器 | SENSORS |
| 骑行记录 | `ListRides`、`DeleteRide`、`DownloadRequest{RIDE_FIT}` | P | 同步记录 | RIDES |
| 设置 | `GetSettings`、`SetSettings` / `Settings` | P / D | 就绪后、改设置；码表菜单改动后主动推 `Settings` | SETTINGS |
| 数据页布局 | `GetLayoutInfo`、`PutLayout`、`TRANSFER_LAYOUT` / `LayoutInfo` | 双向 | 编辑布局 | LAYOUT |
| 自定义数据格 | `CustomFields` | P | 插件数据更新 | CUSTOM_FIELDS |
| 提醒 | `Alert`、`AlertDismiss` | P | 插件触发 | ALERTS |
| 通知 | `Notification`、`NotificationDismiss` | P | 手机收到、清除通知 | NOTIFICATIONS |
| 固件 OTA | `TRANSFER_FIRMWARE`、`OtaApply` / `OtaStatus` | P / D | 用户在 App 里升级 | OTA |
| 离线路书 | `TRANSFER_ROUTE_FILE` | P | 用户发送路书 | ROUTE_FILE |
| 导航语音 | `VoiceClip` | P | 高德导航 SDK 给出播报文字、手机合成后 | VOICE_CLIP |
| 雷达 | `RadarData` | D | 订阅后目标变化时 | RADAR |
| 配件联动事件 | `RideEvent` | D | 订阅后事件发生时；同一条也发给配件（§13.14） | RIDE_EVENTS |
| 换挡建议 | `LiveData.shift`、`Settings.drivetrain` | D / P | 随 `LiveData`；用户在 App 填齿比 | SHIFT_ADVICE |
| 光边规则 | `Settings.light_data`、`light_alerts_only`、`light_zone_colors` | P | 用户在 App 设置页改 | LIGHT_EDGE |

## 13. 各功能细则

### 13.1 时间同步

手机发 UTC 毫秒和当前时区偏移。码表 GNSS 授时后以 GNSS 为准，只采用时区。不做往返延迟补偿：BLE 单程延迟在一个连接间隔量级，对码表显示和 FIT 时间戳（秒）够用。

### 13.2 设备信息与电量

`DeviceHello` 带固件版本、硬件版本、序列号、屏幕尺寸（手机据此定底图边长，§13.4）、单帧底图上限。`DeviceStatus` 带电量（1% 步进才推送）、充电状态（含低温或过热暂停充电）、记录状态、存储状态（一个枚举：正常、U 盘模式、识别不到、无法读取、已满）、存储空间、GNSS 是否定位、地图页是否在显示。标准 Battery 服务同步提供电量。

`DeviceHello` 还带矢量地图文件和样式文件的 major 版本（MAPFORMAT.md 第 9 节），App 下发地图前据此判断，不必等传完才收到 `INCOMPATIBLE`。

**当前配色**（2026-12-01 加）：`DeviceStatus.color_scheme_now` 是码表此刻用的配色，只报 `DAY` 或 `NIGHT`，切换时推送。设置为「自动」时由码表按 GNSS 位置算日出日落（ui.md 13.2），手机据此出白天或夜间样式的高德图，两边不各算一份。收到 `AUTO`（0）说明是没有这个字段的固件，手机按 `Settings.color_scheme` 出图，它也是自动时出白天图（ANDROID 7.1）。固件还没有发布过，没有要兼容的旧固件，所以手机不另算日出日落（2026-12-01 改，原写「手机自己按日出日落算」，和 ANDROID 7.1 不一致）。

### 13.3 导航

**路线**：`RoutePart` 带折线和落在该段内的转向。折线用 WGS-84 度 × 1e6（约 0.1 m），每段第一个点存绝对值，之后存相邻点差分，zigzag 变长编码。点间距 10 m 左右时每点约 4 字节（推测）。

**海拔**：爬坡页（ui.md 第 9 节）要路线的海拔剖面。`RoutePart` 可选带每点海拔（0.1 m，差分），有 `first_ele_dm` 才算带。高德骑行路线结果是否带海拔查不到；不带时手机可从 DEM 补，补不了就不填，码表按 ui.md「没有路书时爬坡页不进页面环」处理。

**分段**：每段最多 257 个点（1 个绝对点加 256 个差分）、16 个转向，编码后不超过码表的 `max_message`。第一段从骑行者当前位置开始，后面的段依次发。

**路线代号**：`route_id` 由手机每条新路线（含偏航重算）随机取一个非 0 的 32 位数。不用递增计数：App 被杀重启后计数从 1 开始，可能正好等于码表还持有的旧路线代号，新路线就会被当成旧路线。

**替换规则**：`route_id` 与码表当前不同且 `part_index = 0` 的段替换整条路线；不同且 `part_index > 0` 的段丢弃。链路保序，所以用「不同」判断，不比大小。

**状态**：`NavState` 每秒一次，状态变化立即发。手机的导航 SDK 是偏航和重算的唯一判断者，码表只显示。

```
            开始导航               偏航                  开始重算
 NAV_IDLE ----------> NAV_ACTIVE ------> NAV_OFF_ROUTE --------> NAV_REROUTING
     ^                 ^ ^ |  ^  |  回到路线上 |                     |      ^ |
     |   停止          | | |  |  +<-----------+                     |      | | 失败
     +-----------------+ | |  +------- 新路线 part 0 到达 ---------+      | v
     |                   | | 到达                              NAV_REROUTE_FAILED
     +---- NAV_ARRIVED <-+-+                                    （码表沿用旧路线，
                         |                                       手机稍后自动重试 → REROUTING）
     NAV_PAUSED <--------+ 暂停 / 继续（码表 NavControl 或 App 上操作）
```

任何状态下手机停止导航都发 `NavState{IDLE, route_id = 当前路线}`。

**码表侧导航状态**（ui.md 3.1「导航状态」的来源）。码表持有一条路线（或没有）加一个显示状态。手机连着且 `NavState` 新鲜时，显示状态直接取 `NavState.status`；否则码表自己匹配：

| 状态 \ 事件 | 新 route_id 的 part 0 | `NavState`（route_id = 持有的） | `NavState{IDLE, route_id = 持有的}` | `NavState{IDLE, 0}` | `NavState`（route_id 非 0 且 ≠ 持有的） | 5 s 没有 `NavState` 或断开 | 自己匹配：偏离 / 回到路线 / 到终点 | 用户在码表上停止导航 |
|---|---|---|---|---|---|---|---|---|
| 无路书 | 存路线 → 跟手机 | — | 无动作 | 无动作 | 发 `RouteRequest{0}` | 无动作 | — | — |
| 跟手机（显示 `NavState.status`） | 换路线 | 更新显示 | 清路线 → 无路书 | → 自行跟随 | 发 `RouteRequest{持有的}` | → 自行跟随 | 忽略（手机说了算） | 发 `NavControl{STOP}`，清路线 → 无路书 |
| 自行跟随 / 已偏航（手机未连接） | 换路线 → 跟手机 | → 跟手机 | 清路线 → 无路书 | 保持 | 发 `RouteRequest{持有的}` | 保持 | 在两者之间切换；到终点 → 已到达 | 清路线 → 无路书；连着时发 `NavControl{STOP}` |

- 「5 s 没有 `NavState`」覆盖 App 被冻结、被杀但链路还没断、手机导航 SDK 卡住这几种情况：码表不再显示一个过期的手机状态，改为自己跟随。
- `NavState{IDLE, 0}` 表示手机现在没有导航（典型是 App 被杀后重启），不是用户要停止，码表保留路线自行跟随，用户可在码表上停止。
- 收到 route_id 对不上的 `NavState` 时，每个 route_id 只发一次 `RouteRequest`，避免每秒发一次。

**偏航重算时序**（路线小包先走）：

```
手机                                                    码表
 |-- NavState{OFF_ROUTE} ------------------------------->|  CONTROL
 |-- NavState{REROUTING} ------------------------------->|  CONTROL
 |   （此时正在传旧帧 #41 的块）                          |
 |-- TransferCancel{旧帧 xfer, CANCELLED} --------------->|  CONTROL
 |-- RoutePart{route_id=B, part 0, 转向} --------------->|  CONTROL：码表丢掉路线 A，立刻画 B
 |-- NavState{ACTIVE, route_id=B} ---------------------->|  CONTROL
 |-- RoutePart{B, part 1..n} --------------------------->|  CONTROL
 |-- TransferBegin{MAP_FRAME #42} + 块 ----------------->|  MAP_FRAME，排在上面所有消息之后
```

**断开后**：码表保留路线和最后一帧，用自己的 GNSS 匹配进度，显示剩余距离和下一个转向。偏离时只提示「已偏航，手机未连接」，不能重算。重连后码表发 `RouteRequest{route_id}`（没有路线填 0）。手机的回应：

| 手机 \ 码表持有 | 同一条路线 | 别的路线或没有 |
|---|---|---|
| 正在导航 | 回 `NavState` | 发新路线（part 0 起），再发 `NavState` |
| 没有导航 | 回 `NavState{IDLE, 0}`，码表保留路线自行跟随 | 同左 |

**转向类型**：`ManeuverType` 是协议自己的枚举。高德骑行导航的图标类型到它的映射表放在 App 里，映射是否完整待核。

### 13.4 高德栅格底图

**格式**：`MapFrameMeta` + 数据流。

| 项 | 约定 |
|---|---|
| 投影 | Web Mercator |
| 像素 | `RGB565` 小端（默认）；`INDEXED8` 加调色板（可选，需码表声明 MAP_INDEXED8） |
| 压缩 | 按行切条带，每条独立压缩，`strip_sizes` 列出各条压缩后长度。条带让码表边收边解，不必等整帧，也不必放两份整帧的压缩数据 |
| 压缩算法 | `LZ4_BLOCK`（默认）或 `DEFLATE` |
| 尺寸 | 按码表的屏定（2026-12-01）：正方形，边长 = ceil(√(宽² + 高²) × 1.1) 向上取到 16 的倍数，宽高取 `DeviceHello.display_width`、`display_height`。2.8 寸 240×320 → 448，3.5 寸 320×480 → 640。码表要任意角度旋转，帧至少要盖住屏幕对角线，再留 10% 平移余量。`map_frame_max_bytes` 报边长² × 2，手机算出的边长超过它时按 16 递减到放得下。两端同一公式：固件 `core/link.c` 的 `link_map_frame_side`，App `core/map/FrameSize.kt`，测试用同一组数。没报屏幕尺寸（0）的码表按 240×320。ePicasso 一次旋转混叠的输出范围上限 512×512，但只算落在输出区内的部分（hal_epic.md「坐标范围」），输出是屏，所以 640 的源图不受限（推测，未实测） |
| 位置 | `center` 是图像中心像素的 WGS-84 坐标，`mm_per_pixel` 是中心处每像素对应的地面毫米数，`bearing_x10` 是图像向上方向的方位角 |
| 完整性 | 整帧压缩数据的 CRC-32 放在 `TransferBegin.crc32` |

**码表把自己的位置换算到帧上**（帧内范围几百米，用局部近似）：

```
dx_px =  (lon - lon0) · π/180 · R · cos(lat0) / (mm_per_pixel / 1000)
dy_px = -(merc(lat) - merc(lat0)) · R · cos(lat0) / (mm_per_pixel / 1000)
merc(φ) = ln(tan(π/4 + φ/2))，R = 6378137 m
再按 -bearing 旋转到图像坐标。
```

**GCJ-02 的处理**：高德出的图是在 GCJ-02 坐标下画的。手机把图像中心的 GCJ-02 坐标换算成 WGS-84 填进 `center`。在一帧的范围内，GCJ-02 相对 WGS-84 的偏移近似为常量平移，所以码表用 WGS-84 的位置和路线叠在这张图上，误差只剩偏移量在帧内的变化。按网上流传的 GCJ-02 近似公式在全国范围随机取点估算，相距 500 m 的两点偏移量之差最大约 4 m；448 像素、约 1 m/像素的帧，角点离中心约 320 m，误差最大约 2–3 m。公式本身是近似，实际值待实测（T8）。

**出图时机**：由手机决定，码表的 `MapViewRequest` 是提示。手机在这些情况出新帧：码表快骑出当前帧、转弯超过约 30°（让文字摆正）、用户在码表上缩放或切朝向、每隔几秒。码表平时用 ePicasso 硬件平移、旋转当前帧。

`DeviceStatus.map_visible = false`（码表熄屏或不在地图页）时手机不主动出帧，两端都省电。变回 true 时，当前帧过期或骑出范围的话码表发 `MapViewRequest`，手机照常出帧。翻到地图页后要等一帧（1–4 s，§15），这期间显示旧帧。

**新帧取代旧帧**：同一时刻只有一个 MAP_FRAME 传输。手机发新帧的 `TransferBegin` 前先 `TransferCancel` 旧帧；码表收到新的 `TransferBegin{MAP_FRAME}` 时也隐式取消旧帧。码表双缓冲：新帧收齐、CRC 通过、解压完才切换，之前一直显示旧帧。

```
手机                                                      码表
 |-- TransferBegin{MAP_FRAME, frame #42, crc32, meta} -->|  分配 PSRAM 缓冲
 |<-- TransferReady{start_offset 0, window 8192} --------|
 |-- Chunk × n（每块一个分片）------------------------->|  边收边按条带解压
 |<-- TransferAck{offset, window} ----------------------|
 |-- ... ----------------------------------------------->|
 |-- TransferEnd --------------------------------------->|
 |<-- TransferDone{OK} ---------------------------------|  CRC 通过
 |<-- MapFrameStatus{#42, OK, decode_ms} ---------------|  切换显示
```

**降级**：

| 手机出图方式 | `source` | 朝向 |
|---|---|---|
| SDK 画在 VirtualDisplay | `AMAP_SDK` | 可车头朝上，`bearing_x10` = 出图朝向 |
| SDK 失败，改用静态地图 API | `AMAP_STATIC` | 恒为正北，`bearing_x10 = 0`，码表自己旋转 |
| 都失败（含手机没网、静态图也取不到） | 发 `MapProviderStatus{UNSPECIFIED}`，不再发帧 | 码表显示「沿用底图」，在最后一帧上继续平移，叠加路线和箭头 |

码表的底图来源角标取当前显示那一帧的 `source`（ui.md 3.1），`MapProviderStatus` 只用来区分「手机还在出图，新帧在路上」和「手机已放弃」。码表显示「沿用底图」的条件以 ui.md 第 7 节为准：手机断开；收到 `MapProviderStatus{UNSPECIFIED}`；或连着但当前帧超过 30 s 没更新（提案）。所以手机静止时也要定时重发整帧（ANDROID 7.1，每 20 s）。协议不加「旧帧仍有效」这类轻量消息（2026-11-30 定）。

静态地图 API（`restapi.amap.com/v3/staticmap`）的限制：`size` 最大 1024×1024，`zoom` 取 1–17，`scale=2` 出高清图（宽高各加倍）。官方页面没写返回图片的格式，手机按实际响应解码，再同样转成 RGB565 条带发出，码表只认一种格式。所以静态图降级时最高只到 17 级，比 SDK 出图粗。

**条带数**：`strip_sizes` 最多 32 项（map.options），所以 `strip_rows` ≥ 高度 ÷ 32 向上取整，448 行时每条至少 14 行，640 行时至少 20 行。

**码表硬件解压**：SF32LB52 的 EZIP 模块在 AHB 模式下能解压，hal_ezip.md 原文是「AHB模式下支持LZ4和GZIP4的解压」，源和目的地址要 4 字节对齐。「GZIP4」指什么、是否兼容标准 LZ4 block 和 raw deflate 查不到，待核（T3）。不兼容就用软件解压，LZ4 软件解压开销很小。

### 13.5 OSM 矢量地图包

- 走 `TRANSFER_VECTOR_PACK`，带 `VectorPackMeta`（包 id、矢量格式版本、范围、缩放级别、数据日期）和 SHA-256，可续传（§11.6）。
- 包就是公开的 Mapsforge `.map` 文件（MAPFORMAT.md 第 2、3 节），不在本协议内。App 下发前先看 `DeviceHello.map_format_major`：文件版本高于它（或它是 0）就提示升级固件，App 读不了的版本提示升级 App，都不开始传。码表收完后以文件头为准，版本不在固件支持的范围回 `Done{INCOMPATIBLE}`（MAPFORMAT.md 第 9 节）。
- 收包写 `/.incoming/<sha256>.part`，SHA-256 核对后改成 `/.incoming/<pack_id>.map.ready`，此时回 `Done{OK}`，不等安装。安装（释放同名旧文件、删旧、改名到 `/maps/`、挂载检查）由码表在后台做，掉电后开机补完（MAPFORMAT.md 8.4）。App 用 `ListVectorPacks` 看 `VectorPackInfo.state` 知道装好没有、有没有损坏。
- 样式文件（`TRANSFER_MAP_STYLE`）先写临时文件，解析通过再替换。解析失败回 `Done{BAD_REQUEST}`，major 不支持回 `Done{INCOMPATIBLE}`，当前样式不变（MAPFORMAT.md 第 5 节）。v1 只有一个样式文件，`Settings` 里没有「当前样式」字段。
- 省级包几十 MB。按 BLE 吞吐估算（§15）要传几分钟到半小时，App 应同时提供「用 U 盘拷贝」的说明。
- 断点续传时序：

```
手机                                                        码表
 |-- TransferBegin{VECTOR_PACK, sha256=S, size 48 MB} ----->|
 |<-- TransferReady{start_offset 0, window 4096} -----------|
 |-- Chunk ... ---------------------------------------------->|  写 /.incoming/S.part
 |<-- TransferAck{offset 12 MB}（只确认已 sync 的字节）-----|
 |   ×× 断开 ××                                              |  保留 S.part 和进度
 |-- 重连、Hello ... ---------------------------------------->|
 |-- TransferBegin{新 xfer_id, sha256=S} -------------------->|
 |<-- TransferReady{start_offset 12 MB} --------------------|
 |-- Chunk{offset 12 MB} ... -------------------------------->|
 |-- TransferEnd -------------------------------------------->|
 |<-- TransferDone{OK} -------------------------------------|  校验通过，改名为 .ready，后台安装
```

### 13.6 位置

| 方向 | 消息 | 用途 |
|---|---|---|
| 手机 → 码表 | `PhoneLocation` | 码表 GNSS 尚未定位时，用手机位置先出图、先显示；码表 GNSS 精度更好后忽略 |
| 码表 → 手机 | `DeviceLocation` | 高德模式下手机把码表位置（隧道里是航位推算）注入导航 SDK。链路上是 WGS-84，转不转 GCJ-02 由 App 按 SDK 接口定（ANDROID 6.5：`setExtraGPSData` type 1 直接收 WGS-84）。SDK 骑行模式是否接受外部位置待实测（T7） |

坐标一律 WGS-84。`source` 字段说明来源（GNSS、航位推算、融合、手机），`h_accuracy_dm` 给精度，接收方据此决定用谁。手机只在 `DeviceStatus.gnss_fix = false` 或码表精度更差时发 `PhoneLocation`，每秒最多一次。哪一端自己也没有位置就不发，不用 0 坐标占位。

### 13.7 传感器数据

- `LiveSubscribe{topics, interval_ms}` 整体替换订阅，空列表为取消。最小间隔 250 ms。App 进后台时降到 1 s 或取消。
- `LiveData` 的字段全是 proto3 `optional`，传感器没连上的字段不填，和「值为 0」区分开。
- 传感器配对在码表上进行（码表是中心），App 通过 `SensorCommand` 远程操作：扫描期间码表推送 `SensorList{scanning: true}`。
- ANT+ 传感器（2026-12-01 加，码表经 D52M 模组收）：`Sensor.transport = ANT`，以（`ant_device_number`、`type`、`ant_transmission_type`）识别，`address` 留空。`SensorCommand` 配对、删除 ANT 设备时填这三项。同一个设备同时广播 BLE 和 ANT+ 时在列表里出现两次，用户选一个（research/ant-plus.md 5.3 节）。
- **雷达**：`LiveSubscribe` 加 `LIVE_TOPIC_RADAR` 后，码表在目标变化时推 `RadarData`，最多每 250 ms 一条；雷达断开时推一条 `connected = false`。ANT+ Bike Radar 和 Garmin Varia BLE V1 两种来源统一成同一格式：距离 0.1 m（ANT+ 分辨率 3.125 m），接近速度没有时不填，左右只有 ANT+ 给。高德云端的来车预警不进这条消息，由手机自己播报（research/radar.md 5.4）。

### 13.8 骑行记录与 FIT 下载

- `ListRides{before_utc_ms, limit}` 按开始时间从新到旧分页，`RideList.more` 表示还有。正在记录的那次不在列表里。
- 下载：`DownloadRequest{RIDE_FIT, ride_id}` → 码表 `TransferBegin`（含 SHA-256）→ 手机 `TransferReady{start_offset}` → 块 → `TransferDone`。手机以 `ride_id + sha256` 续传。
- 删除：`DeleteRide`。码表上的 CSV 跟着 FIT 一起删。
- 数据盘不可用时按 `DeviceStatus.storage` 回错误：U 盘模式回 `STORAGE_BUSY`，识别不到或读不了回 `NO_STORAGE`。写满不影响列表、下载和删除。

### 13.9 设置与数据页布局

**设置**：码表持有唯一真值，`revision` 由码表在每次变更时加 1 并持久保存。

```
手机                                         码表
 |-- SetSettings{base_revision 7, 只带改动} -->|
 |<-- Settings{revision 8, 全部字段} ---------|   7 是最新：应用
 或
 |<-- Result{CONFLICT}（回显 req）------------|   码表菜单刚改过，现在是 9
 |<-- Settings{revision 9, 全部字段, req 0} --|   手机刷新界面，用户重新操作
```

码表菜单改了设置，主动推一条 `Settings`（`req = 0`）。

2026-11-30 加了三个字段，对应 ui.md 设置页：`color_scheme`（配色：自动 / 白天 / 夜间）、`auto_lap_m`（自动计圈距离，0 = 关）、`start_prompt`（开始提示）。开始提示按 ui.md Q10 的 O2：速度超过阈值时横幅提示「开始记录？」，不自动开始，默认开。

2026-12-01 加：`sound`（提示音总开关，原名 `beep`，编号不变）、`volume_percent`（扬声器音量）、`voice_prompts`（导航语音）、`drivetrain`（齿比，§13.15）、`key5_short`、`key5_double`、`key5_long`（自定义键 K5 的短按、双击、长按各分配一个 `KeyAction`，ui.md 第 4 节）。`drivetrain` 是消息字段，有值即整体替换，没带表示不改。

2026-12-01 加光边规则（码表声明 `FEATURE_LIGHT_EDGE` 才用）：`light_data`（中区数据色：不显示、心率区间、功率区间、目标功率，design/light.md 5.5）、`light_alerts_only`（只在提醒时亮：data、ambient 层不画）、`light_zone_colors`（心率、功率各区间的颜色，0xRRGGBB，空表示用 `light-animations.json` 的默认色）。`light_zone_colors` 和 `drivetrain` 一样有值即整体替换，所以手机改一种区间的颜色时要把另一种的自定义色原样带上。

**布局**：真值是码表数据盘上的 `/config/layout.json`（FIRMWARE.md §9.1）。协议只整文件传输，不在协议里再定义一遍布局字段：布局格式由固件子项定，App 和固件共用那一份定义。`LayoutInfo.revision` 在每次布局文件变化时加 1，包括电脑通过 U 盘改了文件、码表重新挂载后；变化时码表主动推一条 `LayoutInfo`（`req = 0`），和设置的做法一致。手机上传前先 `PutLayout{base_revision}`，回 OK 后发 `TRANSFER_LAYOUT`；回 `CONFLICT` 就先 `DownloadRequest{LAYOUT}` 下载最新的，让用户在新版本上重做。

### 13.10 插件消息

手机端插件（第一版）：任何手机程序经 openride App 转发，App 填 `source_id`（Android 包名）。码表只显示。

- **自定义数据格**：`CustomFields` 批量发 `(source_id, key)` 的当前值。用户在布局里把格子绑定到 `plugin:<source_id>/<key>`。超过 `ttl_s` 没更新显示 `--`。
- **提醒**：`Alert` 显示文字并按 `sound` 从扬声器放预录的提示音（原名 `beep`，2026-12-01 蜂鸣器换成扬声器后改名，编号不变），同 `(source_id, alert_id)` 再发为替换。`URGENT` 停留到用户按键。
- **限频**：每个 `source_id` 的数据格每秒最多 2 批，超了丢弃并计数（`CustomFields` 是 `req = 0` 的消息，没有回复）。提醒每个 `source_id` 每 5 s 最多 1 条，超了回 `Result{RATE_LIMITED}`，不显示。这个数以本文为准，ui.md 第 11 节引用本文。码表最多保存 32 个插件数据格，满了淘汰最久未更新的。
- App 被杀或被系统冻结后不再转发（有前台服务时进后台照常转发，ANDROID 第 11 节），各数据格到 `ttl_s` 显示 `--`（ui.md 3.2），码表不需要另外的「插件离线」消息。
- 第三方程序如何把数据交给 App 由 ANDROID.md 第 11 节定义（绑定服务），不在本协议内。`source_id` 超过 63 字节时的缩短规则见 ANDROID U14。
- 码表端 WASM 插件（后续）跑在码表内部，不经过 BLE，不在本协议内。

### 13.11 通知

手机用系统通知读取接口拿到通知，按用户在 App 里选的应用转发 `Notification`。同 `notification_id` 再发为更新，`NotificationDismiss` 清除。iOS 后续可改由码表直接订阅系统的 ANCS（Apple Notification Center Service），那时不走本协议。

### 13.12 固件 OTA

```
手机                                                        码表
 |-- TransferBegin{FIRMWARE, sha256, FirmwareMeta} -------->|  检查 hw_compat、电量、存储
 |<-- TransferReady{start_offset, window} ------------------|  或 Result{INCOMPATIBLE / LOW_BATTERY}
 |-- Chunk ... （可续传）------------------------------------>|  写升级暂存区
 |-- TransferEnd -------------------------------------------->|
 |<-- TransferDone{OK} -------------------------------------|  SHA-256（和签名）通过
 |-- OtaApply{sha256} --------------------------------------->|
 |<-- OtaStatus{WAITING_USER} ------------------------------|  码表屏上问「现在升级？」
 |<-- OtaStatus{REBOOTING} ---------------------------------|  用户确认
 |   ×× 断开，码表重启 ××                                     |
 |   新固件启动，各线程正常运行 60 s 后自确认，清暂存区   |
 |-- 重连、Hello -------------------------------------------->|
 |<-- DeviceHello{fw_version 新} ---------------------------|
 或
 |<-- OtaStatus{ROLLED_BACK} -------------------------------|  新固件没起来，回到旧版（需自写，v1 不做，见下）
```

自确认不以连上手机为条件（U 盘升级时可能没有手机），规则见 FIRMWARE.md 第 14 节。U 盘升级包（数据盘 `/firmware/`）被发现并拷进暂存区后，走同一张表的 VERIFIED → WAITING_USER。

`OtaApply` 的回复一律是 `OtaStatus`（§8），拒绝时 `phase` 是当前阶段，`code` 写原因。`OtaApply` 用 `sha256` 指定要应用的包，不用 `xfer_id`：校验通过的包在断开后仍留在暂存区，重连后 `xfer_id` 已经换了一套，只有 `sha256` 跨连接不变。`sha256` 和暂存区的包不一致时回 `NOT_FOUND`。

| 码表 OTA 状态 \ 事件 | `TransferBegin{FIRMWARE}` | 传输失败、取消或断开 | 传输完成且校验通过 | `OtaApply` | 用户确认 | 用户取消或 60 s 未答 | 新固件自确认 | 新固件启动失败 |
|---|---|---|---|---|---|---|---|---|
| IDLE | 查 `hw_compat`、电量 → RECEIVING（同 `sha256` 从暂存区已有字节续传） | — | — | `code = NOT_FOUND` | — | — | — | — |
| RECEIVING | 同 `xfer_id`：重回 Ready（§11.5）。否则回 `Result{BUSY}` | → IDLE，暂存区已收部分保留 | → VERIFIED | `code = BUSY` | — | — | — | — |
| VERIFIED | 同 `sha256`：回 `Ready{start_offset = total_size}`。新包：丢弃暂存的旧包 → RECEIVING | — | — | 记录状态不是 `RECORDING_STOPPED`（含界面上的保存中）回 `code = RECORDING`；电量低回 `LOW_BATTERY`；否则 → WAITING_USER | — | — | — | — |
| WAITING_USER | 回 `Result{BUSY}` | 断开：无动作，屏上照常等用户 | — | 重复请求：回 `OtaStatus{WAITING_USER}` | → REBOOTING | → VERIFIED，推 `OtaStatus{VERIFIED, REJECTED_BY_USER}` | — | — |
| REBOOTING（ui.md 的「升级中」） | — | — | — | — | — | — | 清暂存区 → IDLE | → ROLLED_BACK（v1 不实现回滚，见下） |
| ROLLED_BACK | 同 IDLE | — | — | 同 IDLE | — | — | — | — |

ROLLED_BACK 在下一个连接上报一次 `OtaStatus` 后回到 IDLE。

升级中码表不能被打断（ui.md 4 节：升级中长按也不关机）。提案：REBOOTING 期间低电量 3% 关机倒计时（ui.md 第 10 节）也推迟到升级结束，所以 `OtaApply` 的电量门槛要留够一次升级的电量（阈值待定，T6）。

**和 SiFli SDK 的关系**（SiFli-SDK main 的 `docs/source/zh_CN/middleware/dfu_v2.md`，2026-11-30 查）：

- SDK 的 DFU V2 由 bootloader、用户固件、独立的升级子程序（`DFU_V2_LOADER` 分区，即 OTA manager）三部分组成。升级 HCPU 自身时，用户固件写触发标志并重启，由升级子程序接收数据。
- 它把镜像**直接写进目标分区**，没有暂存区，也没有 A/B 分区和回滚。校验用 CRC32，下载进度存在 FlashDB 里，按 `(总长度, 总包数, 文件 CRC)` 匹配续传。
- 它的 BLE 通道是 SiFli 自己的 GATT 服务和旧版 BLE DFU 协议，不走本协议。
- 拉取类传输是一张 `open/read/close` 函数表，目前只有蓝牙 PAN 上的 HTTP 下载。

所以上面的流程（经本协议传到暂存区、用户在码表上确认、启动失败回滚）**SDK 不直接提供**，要自己做。一个可行方案（推测，未验证）：用户固件在运行中把升级包经 `TRANSFER_FIRMWARE` 写进 SD NAND 原始分区里专门划出的暂存分区（分区表见 FIRMWARE.md 第 10.1 节），`OtaApply` 确认后写触发标志重启；升级子程序里自写一个读本地暂存分区的拉取类传输，交给 DFU V2 引擎写入目标分区。暂存分区里的包在新固件自确认前保留，新固件起不来时由升级子程序从暂存区重刷或等手机重发。真正的「回滚到旧版本」要再存一份旧镜像，v1 不做。`OTA_ROLLED_BACK` 保留在协议里，v1 固件不会上报。

替代方案：直接用 SiFli 的 BLE DFU 服务和协议，App 另接一套。缺点是两套传输、两套续传，且该协议的公开文档查不到。暂存区布局、触发标志写法、签名（SDK 有 `middleware/dfu/dfu_sec.c`，内容未核）待核（T6）。

### 13.13 语音片段

2026-12-01 定（DESIGN）：App 内嵌的高德导航 SDK 给出播报文字，手机系统 TTS 合成成短音频，压缩后经本协议发给码表的扬声器播放。不走经典蓝牙音频。车铃、提示音、倒计时数字是码表存储里的预录片段（FIRMWARE §10.1 的「提示音」分区），不经链路。

**编码**：码表在 `DeviceHello.audio_codecs` 里按偏好列出能放的编码，手机取第一种自己也能编的。

| 编码 | 参数 | 码率 | 10 s 多大 | 取舍 |
|---|---|---|---|---|
| `AUDIO_OPUS`（推荐） | 16 kHz 单声道，每帧 20 ms | 16 kbit/s | 约 20 KB | 语音清楚、包小。libopus 是 BSD-3 许可，和 Apache-2.0 兼容。码表要跑 Opus 解码，SF32 上的 CPU 占用没测（T14） |
| `AUDIO_IMA_ADPCM`（备用） | 16 kHz 单声道，4 bit | 64 kbit/s | 约 80 KB | 解码只有几行整数运算；包是 Opus 的 4 倍，BLE 50 KB/s 时 10 s 要传约 1.6 s |

`data` 的格式：Opus 是一串「1 字节长度 + Opus 包」（16 kbit/s、20 ms 一帧约 40 字节，不会超过 255）；IMA ADPCM 按 256 字节一块，每块前 4 字节是初值（int16 小端）、步长索引、0。块内布局和 WAV 的 IMA ADPCM（微软格式）单声道块相同：块头的初值就是这块的第 1 个样本，其后每字节两个样本、低 4 位在前，整块 505 个样本；最后一块可以不满（4 + ⌈(样本数 − 1) / 2⌉ 字节）。参考实现是 App 的 `core/voice/ImaAdpcm.kt`（编码和解码），固件照它写解码器（2026-12-01 补）。

**分片**：一个片段切成若干条 `VoiceClip`（`req = 0`），`seq` 从 0 连续递增，最后一条 `last = true`。`codec`、`purpose`、`duration_ms` 只在 `seq 0` 填。每条整条消息装进一个分片，`data` 长度和 `TransferChunk` 相同（§6）。上限：一个片段最长 10 s、最大 24 KB。一段播报只发一个片段：码表上新的导航语音取代旧的，同一段播报拆成两个片段发时后一个会打断前一个，所以超限的部分手机直接截掉。IMA ADPCM 受 24 KB 限制，一个片段最长约 3 s（2026-12-01 补）。

**码表侧规则**（每连接一个接收槽，断开时清掉，§10.4）：

| 状态 \ 事件 | `seq 0`（新 `clip_id`） | 期望的下一条 | `seq` 跳号或 `clip_id` 不对 | `last` | 超过 10 s 或 24 KB | 断开 |
|---|---|---|---|---|---|---|
| 空闲 | 开始收 → 接收中 | 丢弃 | 丢弃 | — | — | — |
| 接收中 | 丢掉正在收的，开始收新的 | 追加 | 丢掉整个片段 → 空闲 | 交给播放队列 → 空闲 | 丢掉整个片段 → 空闲 | 丢掉 → 空闲 |

播放队列：导航语音（`VOICE_NAV`）收齐后立即播，取代正在播或排队的旧导航语音；插件语音（`VOICE_PLUGIN`）排在导航后面，不打断导航。正在放预录提示音时，导航语音等它放完（提示音都短于 1 s）。`Settings.voice_prompts = false` 或音量为 0 时收下丢弃。码表不回复，手机不重发：晚到的导航语音没有意义。

**时延估算**（推测）：3 s 的 Opus 片段约 6 KB，按 50 KB/s 约 0.12 s 传完。合成和压缩在手机上的耗时要在 App 里量。

### 13.14 配件联动事件

2026-12-01 定（DESIGN、ROADMAP 配件联动开放协议）：码表把骑行事件广播出去，尾灯、把堵、头盔灯和第三方设备都能按公开规范接入。

**事件**：`RideEvent`（`event.proto`）。转向（方向、距离）、偏航、来车（方向、最近一辆的距离、威胁等级）、刹车（IMU 检测到明显减速）、训练区间变化、换挡建议、记录状态。持续类事件（转向、偏航、来车、刹车）发一条 `active = true` 开始、一条 `active = false` 结束，码表保证结束的那条一定发（断开重连后补发当前状态）。`seq` 每条加 1，各接收方共用一个计数，配件按它丢重复和乱序。

**两条通路，同一种编码**：

1. 手机和手机上的第三方程序：`LiveSubscribe` 加 `LIVE_TOPIC_RIDE_EVENTS`，码表推 `DeviceMsg.ride_event`。
2. 配件：配件是 BLE 外设，提供「openride 配件服务」`4f520010-c367-439f-af2a-d3a7fb4d538b`，里面一个特征「事件」`4f520011-c367-439f-af2a-d3a7fb4d538b`（Write Without Response）。码表作为中心连上配件后，把 `RideEvent` 的 protobuf 字节原样写进去，不加分片头。`RideEvent` 编码后最大 26 字节，配件要支持 ATT MTU ≥ 29。配件连接数算进码表的中心连接预算（T12）。配件怎么亮灯、震动由配件自己定，码表只给事件。

**配件声明要哪些事件**（2026-12-01 定，原 D5）：配件服务里另有一个只读特征「订阅」`4f520012-c367-439f-af2a-d3a7fb4d538b`（Read），值是配件要的 `RideEventType` 编号，每个一字节，例如尾灯填 `01 03 04`（转向、来车、刹车）。码表连上配件后读一次，只把这些类型的 `RideEvent` 写给它，用户不在码表上逐个设置。没有这个特征或值为空的配件收全部事件。值里有码表不认识的编号（新配件配旧码表）时跳过那个字节。读这个特征失败（ATT 错误或超时）和「没有这个特征」不是一回事：码表断开这个配件，下次连上再读，不按收全部处理。`seq` 仍是全局计数，配件看到的 `seq` 会跳号，配件只用它判断重复和乱序，不把跳号当丢包。固件还没写配件 GATT 客户端（FIRMWARE 第 3.2 节）。

### 13.15 换挡建议

2026-12-01 定（DESIGN，归入「骑行模型」）：码表端实时算，确定性公式，不是 AI。`LiveData.shift` 随 `LiveData` 推给手机，`RideEvent{SHIFT}` 发给配件；码表自己用光边两肩对称流动（向上流＝换重档，向下流＝换轻档）和屏幕提示。

- 输入：功率计的功率和踏频、速度、前方路线坡度、用户的历史踏频习惯。
- 档位来源（`ShiftAdvice.source`）：电子变速经 ANT+ 或 BLE 广播档位时直接读（`GEAR_ELECTRONIC`）；机械变速按用户在 App 填的 `Settings.drivetrain`（牙盘、飞轮齿数），由速度和踏频的比值推算（`GEAR_ESTIMATED`）；都没有时 `GEAR_UNKNOWN`，只给方向不给档位。
- 防抖：同一建议不反复跳；冲刺、下坡、停车时 `direction = SHIFT_NONE`。阈值由固件定（FIRMWARE `model`）。

## 14. 错误处理汇总

| 情况 | 处理 |
|---|---|
| 分片跳号、缺 START | 丢弃半条消息，记日志，请求方靠超时重试 |
| 消息超过 `max_message` 或解码失败 | 丢弃，记日志 |
| 认识信封但不认识 `body` | `req ≠ 0` 回 `Result{UNSUPPORTED}` |
| 对端没声明的功能 | 发送方不发；收到了回 `UNSUPPORTED` |
| 请求 5 s 无回复 | 重试一次，再失败报错给用户 |
| 数值越界、缺必填字段 | `Result{BAD_REQUEST}` |
| 字符串、bytes、数组超过 `.options` 上限 | nanopb 解码失败，整条丢弃，不回复（§7「长度上限」）。发送方负责截断 |
| 码表在 U 盘模式 | 文件类请求回 `STORAGE_BUSY`，进行中的落数据盘传输 `TransferCancel{STORAGE_BUSY}`，`.part` 保留。固件传输写升级暂存区，不受影响 |
| 数据盘识别不到或读写出错 | 文件类请求回 `NO_STORAGE`，进行中的落数据盘传输 `TransferCancel{NO_STORAGE}` |
| 加密失败（一端删了绑定） | 手机进 NEED_PAIRING，不自动重连，提示在码表上重新配对（§10.2） |
| 第二部手机连上 | `DeviceHello{BUSY}` 后断开它，已连的那部不受影响（§10.3） |
| 传输跳号 | `TransferAck{gap: true}`，发送方回退重发 |
| 传输无进展 | 2 s 回退重发，3 次后取消（§11.3） |
| 校验失败 | `TransferDone{CHECKSUM}`，删 `.part`，从 0 重来一次 |
| 断线 | MAP_FRAME 丢弃；可续传的保留已确认部分；码表保留路线和最后一帧 |
| 设置或布局版本冲突 | `Result{CONFLICT}` 加当前值 |
| 插件超频 | 提醒回 `Result{RATE_LIMITED}`；数据格丢弃并计数，不回复（§13.10） |
| 链路版本不兼容 | `DeviceHello{INCOMPATIBLE}`，只开放 OTA |

下表按场景列出两端的行为，没写的部分按上面的规则。

| 场景 | 码表 | 手机 |
|---|---|---|
| 手机 App 被系统杀、链路断开 | 同「断线」：自行跟随，沿用底图，插件格到期显示 `--` | 重启后从 §10.2 DISCONNECTED 开始；路线回应见 §13.3 |
| App 被冻结或导航 SDK 卡住，链路还在 | 5 s 没有 `NavState` 就自行跟随（§13.3）。底图停在旧帧，角标不变 | 恢复后照常发 `NavState`，码表回到跟手机 |
| 手机熄屏、Doze | 无变化 | App 要用前台服务保持 BLE 和出图（r4-probe 在模拟器上验证了私有 VirtualDisplay 和 MapLibre 熄屏能出图，Activity 里的高德地图截图熄屏不行，ANDROID 第 0 节；真机待验证）。被系统收回 VirtualDisplay 时降级到静态图并发 `MapProviderStatus` |
| 手机没网 | 无变化 | 重算失败发 `NAV_REROUTE_FAILED`，稍后重试。静态图取不到时发 `MapProviderStatus{UNSPECIFIED}` |
| 码表没 GNSS 信号 | 用手机注入的位置或航位推算。完全没位置时不发 `DeviceLocation` | 码表 `gnss_fix = false` 时发 `PhoneLocation`（§13.6） |
| 码表熄屏 | BLE 保持，连接间隔放到约 1 s（§4），`map_visible = false` | 停止出栅格帧，`LiveSubscribe` 照旧 |
| 码表低电 | 3% 倒计时关机前不另发消息，链路断开即可。进行中的可续传传输下次续传，MAP_FRAME 丢弃。OTA 见 §13.12 | 看到断开，按断线处理 |
| 码表低温 | 停充时 `charge = CHARGE_PAUSED_TEMPERATURE`。电池电压下降可能让电量跳变，`DeviceStatus` 照常推 | 显示停充原因 |
| 码表重启（死机、看门狗、升级） | 底图帧在 PSRAM，重启后丢失。路线备份在数据盘 `/routes/.active`（FIRMWARE Q9，提案），恢复了就发 `RouteRequest{route_id}`，没有就发 `RouteRequest{0}` | 正在导航就重发路线（§13.3 表） |

## 15. 吞吐估算（推测，待实测）

- MTU 247、2M PHY、DLE 251 时，每个分片带 229 字节块数据。实际吞吐受手机系统和连接间隔限制，Android 上常见几十到一两百 KB/s，SF32LB52 上没有实测数据。
- 一帧 448×448 RGB565 未压缩 401 KB。地图图像的 LZ4 压缩率没有实测数据。按压到 100–200 KB、吞吐 50–100 KB/s 估算，一帧 1–4 s。
- 3.5 寸的 640×640 帧未压缩 819 KB，是 448 的 2.04 倍。按同样的压缩率（压到 1/4~1/2）和吞吐，一帧 2–8 s（推算）。手机静止时每 20 s 重发一帧（ANDROID 7.1），平均占 BLE 带宽 10–40%。太慢时依次：用 `INDEXED8` 先减半；降低出图频率；缩小边长（按屏算出的是上限，手机可以出更小的帧，码表按 `mm_per_pixel` 放大，画面变糊但能用）。
- 50 MB 矢量包按 30–100 KB/s 估算要 8–28 分钟。USB 全速 U 盘拷贝约 0.8–1 MB/s（docs/research/sf32lb52.md §5，推测）。

开发板到手后第一件事：用 `TRANSFER_MAP_FRAME` 测 2M PHY 下的实际吞吐和码表耗电。

## 16. 待核与待定

| 编号 | 内容 | 类型 |
|---|---|---|
| T1 | SF32LB52 主机栈支持的最大 ATT MTU、DLE、通知发送队列接口。Android 14 起手机固定请求 517，码表回复多少就是多少 | 待核（开发板） |
| T2 | 2M PHY 下手机 → 码表、码表 → 手机的实际吞吐 | 待核（开发板） |
| T3 | EZIP AHB 模式「LZ4 和 GZIP4」解压的数据格式要求 | 待核（SDK 源码或原厂） |
| T4 | ePicasso 的 L8 输入（52X 支持）是否带调色板，决定 `INDEXED8` 能否硬件直用 | 待核 |
| T5 | 地图图像的 LZ4 压缩率 | 待核（用 r4-probe 出的图离线测） |
| T6 | OTA：SDK DFU V2 直写目标分区、无暂存和回滚。要核：自写本地暂存拉取传输是否可行、分区表怎么划、触发标志写法、`dfu_sec.c` 的签名能力 | 待核（SDK 源码） |
| T7 | 高德骑行导航 SDK 是否接受外部注入位置 | 待核（ROADMAP「隧道航位推算」） |
| T8 | 帧内 GCJ-02 偏移的变化量。按近似公式估算帧角最大 2–3 m，要用真实高德图实测 | 待核 |
| T9 | 高德转向图标到 `ManeuverType` 的映射是否完整 | 待核 |
| T10 | 连接间隔对码表耗电的影响，定平时的间隔 | 待核 |
| T11 | SiFli 主机栈（默认闭源库或 ZBT）是否支持 LE Secure Connections 数字比较 | 待核（SDK 源码、开发板） |
| T12 | 控制器同时连接数上限（1 部手机 + 3–4 个传感器） | 待核（原厂） |
| T13 | 高德骑行路线结果是否带海拔；不带时手机从哪里取 DEM | 待核（高德 SDK 文档、App 子项） |
| T14 | SF32LB52 上 Opus 16 kbit/s 解码的 CPU 占用和内存；不够时只声明 `AUDIO_IMA_ADPCM` | 待核（开发板） |
| T15 | 高德导航 SDK 的播报文字回调在 App 后台、熄屏时是否照常给出 | 待核（App 子项） |
| D1 | OTA 是否强制签名。建议：官方固件签名；自编译固件不签名也能刷，但码表上要用户额外确认一次。签名算法随之定 | 待用户决定 |
| D2 | 手机端插件的数据格是否写进 FIT 开发者字段。建议写，只写数值型（文字值不写）：FIT 的开发者字段在每个文件内自己声明字段号、名称、单位，码表按 `(source_id, key)` 首次出现的顺序分配字段号，名称取 `label`，单位取 `unit`，协议不用改。FIRMWARE.md §6 已按「写」设计（1 Hz 记录最近值） | 待用户决定 |
| D3 | 是否保留 BLE 传矢量包。建议保留：骑行途中没有电脑也能补下载；大包在 App 里同时给出 U 盘拷贝的入口（§15：50 MB 走 BLE 约 8–28 分钟） | 待用户决定 |
| D4 | v1 只允许一部手机连接。建议确认：两部手机同时连要定谁的导航和底图说了算，日常骑行用不到 | 待用户确认 |
| D5 | 配件要哪些事件由谁定 | 2026-12-01 定：配件用「订阅」特征声明，见 §13.14 |

## 17. 参考

- OpenTrailPaper（Apache-2.0）的 `docs/ble-link.md`、`proto/link.proto`：参考了单服务双特征、按功能列表协商、块大小按单分片取的思路，代码和定义自己写。
- Garmin、Wahoo、iGPSPORT 的手机协议：查不到公开文档，未参考。

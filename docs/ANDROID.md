# 安卓 App 架构

草案，2026-11-30。Kotlin、Jetpack Compose，minSdk 26，targetSdk 35。代码在 `android/`，M0–M2 已实现（2026-12-01，见 1.2）。

依据：`experiments/r4-probe`（已在模拟器上验证熄屏出图）、PROTOCOL.md 与 `proto/openride/link/*.proto`、MAPFORMAT.md、FIRMWARE.md、ui.md。标「待核」的是查不到或要实测的，编号见第 18 节。

怎么读：实现者先看第 1 节（决定）和 1.1（实现顺序），再按当前步骤读对应章节。第 3 节是协议消息到组件的总表，第 4.7 节是异常场景总表，第 16 节是每步的验收测试。协议细节以 PROTOCOL.md 和 `.proto` 为准，本文只写 App 怎么做。

## 0. 已验证的前提（R4）

r4-probe 在 Android 14 x86_64 模拟器上测（结果目录 `experiments/r4-probe/results/20261130-214029`，被 `.gitignore` 排除，只在主 checkout `D:\Code_Projects\openride` 本机有；亮屏 1 分钟后熄屏 10 分钟，每 5 s 出一张）：

| 出图方式 | 熄屏结果 | 用在哪 |
|---|---|---|
| Activity 里的高德 `TextureMapView` 截图 | 0/119 按时，亮屏后才补发旧帧 | 不用 |
| 服务自建私有 `VirtualDisplay`（`VIRTUAL_DISPLAY_FLAG_OWN_CONTENT_ONLY`）+ `Presentation` 上的高德地图，`getMapScreenShot` 或 `ImageReader` 取帧 | 119/119 按时，随位置变化 | 高德主路 |
| 高德静态地图 HTTP（`restapi.amap.com/v3/staticmap`） | 119/119，返回 `image/png`，400×400 约 25 KB | 高德降级 |
| MapLibre `MapSnapshotter` | 119/119 | OSM 栅格 |

没验证的：真机（国产系统会不会关虚拟屏、杀 GL、Doze 断网）、耗电发热（虚拟屏熄屏时仍约 3.6 帧/秒，要改成按需渲染，第 7.3 节）、高德 SDK 11.x（probe 用的是 `3dmap:latest.release`，Maven Central 上解析成 10.0.600）。

probe 用的前台服务类型是 `dataSync`。App 不能沿用：Android 15 起面向 35 的 App，`dataSync` 每 24 小时合计最多 6 小时。见第 4.5 节。

## 1. 关键决定

| 编号 | 决定 | 理由 |
|---|---|---|
| K1 | 3 个 Gradle 模块：`:core`（纯 JVM）、`:plugin-api`（AIDL，单独发布给第三方）、`:app`。功能按包分，不按模块分 | 模块只在需要单独构建目标时才拆：纯 JVM 能在 PC 上快测、插件接口要单独发布。其余拆模块只加层次 |
| K2 | 两个产品变体：`full`（含高德）和 `foss`（只有 OSM，没有闭源依赖） | 高德 SDK 是闭源二进制，`foss` 可上 F-Droid，也让不想申请高德 Key 的用户能用。待用户确认（U1） |
| K3 | 链路由一个前台服务 `LinkService` 独占，它是 BLE 连接、发送队列、会话状态的唯一写者。界面和其他功能只经它的接口读写 | AGENTS 工作区「L1 状态只存一份」。同一部手机只有一条链路 |
| K4 | 协议层（分片、三队列、请求与超时、传输状态机、会话状态机）全部写在 `:core`，不碰 Android API。BLE 只是 `:app` 里的一个传输实现 | 状态机逐格测试在 JVM 上跑。PROTOCOL 的表格可直接变成测试表 |
| K5 | 高德依赖固定版本，不写 `latest.release` | 6.1 |
| K6 | 底图上不画路线，`MapFrameMeta.route_id` 恒为 0 | 码表自己在底图上叠加 WGS-84 路线（ARCHITECTURE「底图」）。手机图上再画一份会因 GCJ-02 误差出现两条错开的线 |
| K7 | 外部位置注入直接给 WGS-84（`setExtraGPSData` 的 type 1），由 SDK 转换 | 6.5。骑行模式是否生效要实测（A1） |
| K8 | 坐标转换只在 `core/geo` 一处，静态检查禁止别处出现 | 第 14 节。缺陷形状 ①：同一个转换抄 N 份 |
| K9 | OSM 算路用 BRouter（MIT）核心库嵌进 App，离线算路。GraphHopper 不进 v1 | 第 8.2 节 |
| K10 | 不转换 OSM 数据：离线地图直接下载公开的 Mapsforge `.map` 下发（2026-12-01，D2，原 `:mapconv` 已删） | MAPFORMAT 第 2 节：现成按省文件，省掉转换器的维护 |
| K11 | 第三方插件经绑定服务（AIDL）接入。`source_id` 由 App 用调用方的 UID 查包名填，不信任调用方自报 | 第 11 节 |
| K12 | 手机录的回放数据用一个 zip：`meta.json` + 每路数据一个 CSV + 手机原始 NMEA + BLE 传感器原始通知字节 | 第 13 节，格式见 RECORDING.md。原始字节让固件的 NMEA 解析器和传感器解析器在 PC 上吃真实输入 |

### 1.1 实现顺序（提案，U11）

每步做完，第 16 节对应行的测试通过才算完成。前一步没完成不开下一步，同一步内可以并行。

| 步 | 做什么 | 读哪几节 | 完成标准 | 需要什么 |
|---|---|---|---|---|
| M0 | `android/` 四个模块、`libs.versions.toml`、protobuf 生成、`.options` 常量生成、CI 第 1–3 步 | 2、17 | CI 在不带 Key 时通过 | 无 |
| M1 | 录数据：`RecorderService` + 导出 zip，只用 `:app` 和 `core/recording`，不碰链路 | 13 | 骑一段导出的 zip 能被 `core/recording` 读回，时基检查通过（A19） | 一部安卓手机。固件算法现在就缺真实数据，所以排在链路之前 |
| M2 | `:core` 协议层：分片、三队列、请求表、会话与传输状态机、`FakeDevice` | 3、4.3、16 | §16 的 `core/link`、会话、传输、假码表行通过 | 无硬件 |
| M3 | BLE 传输、CDM 配对、`LinkService`（`connectedDevice`） | 4 | 连上无屏开发板，`Hello`/`DeviceHello` 往返；测出 T1、T2 | 开发板跑起最小固件（固件子项） |
| M4 | `core/geo`、高德 `NavEngine`（先用 `startNavi(2)` 模拟导航）、`RoutePart`/`NavState` | 6、14 | 导航、坐标测试行通过；`FakeDevice` 跑完连接—导航—偏航—断开—重连；做 A1 实验 | 用户自己申请的高德 Key（U6 定包名后） |
| M5 | `core/frame` 编码器、`MapPipeline`、虚拟屏按需渲染、静态图降级 | 7 | 出图测试行通过；用 probe 截图离线测 T5；A7 有结论 | 同上 |
| M6 | MapLibre 界面、BRouter、OSM `NavEngine`、离线地图下载（第 9 节） | 8、9 | OSM 模式跑通 M4 同一组测试 | MAPFORMAT 定稿 |
| M7 | `RideSync`、GPX、同步、插件、教练、通知转发 | 10–12 | 各自测试行通过 | U3、U4、U5、U7 |

### 1.2 实现进度

2026-12-01：

| 步 | 状态 | 说明 |
|---|---|---|
| M0 | 完成 | 四个模块；`gradle/libs.versions.toml`；protobuf lite 生成（插件 0.10.1、protoc 4.36.2）；`core` 的 `genLimits` 每次构建从 `.options` 生成 `Limits`；`.github/workflows/android.yml`（第 4 步等固件 CI）；静态检查任务 `checkConventions`（含 `:app:checkFossDependencies`） |
| M1 | 模拟器上完成，真机待骑 | `RecorderService`、录制页、导出与分享。模拟器上录到定位、NMEA、六路惯性（约 100 Hz）、气压，App 内用 `core/recording` 读回并通过时基检查。蓝牙传感器录制只在模拟器上扫过，没连过真传感器 |
| M2 | 完成 | `core/link`（分片、三队列、请求表、`Session`、`PhoneLink`）、`core/xfer`（`Sender`、`Receiver`），`core` 的 testFixtures 里有 `FakeDevice`；共享测试向量在 `proto/testdata`。另有 M3 的骨架：`app` 的 `GattQueue`（有测试）和 `BleTransport`（没在开发板上跑过） |
| M3 部分 | 会话上层完成，BLE 没上板 | `core/link/LinkClient`：就绪序列（`TimeSync` → `LiveSubscribe` → `GetSettings` → 传感器列表）、设置读写与冲突、传感器遥控、语音片段、`RideEvent` 转发。testFixtures 的 `FakeTransport` 是内存里的 GATT，`LinkClientTest` 用它对 `FakeDevice` 跑完整流程。`app` 的 `hub/LinkHub` 是进程内唯一的持有者，`BleTransport` 改成 `LinkClient.Transport`。CDM 配对、`LinkService` 没做 |
| 6.7 语音 | 完成到演示码表 | `core/voice`（IMA ADPCM、切片、WAV 读回、`VoiceRelay`），`app` 的 `AndroidTts`、`OpusEncoder`，full 的 `nav/AmapVoice`。模拟器（Android 14，Google TTS）上：试听一句约 3.3 s 的中文，Opus 6324 字节，演示码表收齐 |
| 界面（2026-12-01，提案） | 主要页面完成，多数用演示数据 | 按 design/app.md 方向 1：四个标签（骑行、路线、记录、码表）、App 设置、插件、手机码表模式。规划、配对、离线地图、插件、手机码表模式的界面状态是 `core` 里的五个状态机（`nav/RoutePlan`、`sensor/Pairing`、`map/MapDownload`、`plugin/PluginState`、`ride/PhoneRide`，共用 `state/Step`），每个有逐格拒绝和交错测试。算路、下载、安装、手机记录是假的驱动（`app/hub/UiHubs.kt`），记录、骑行面板、AI 教练是 `hub/DemoData.kt` 的演示数据，页面上标「演示数据」。码表设置、传感器列表接演示码表的真协议 |
| 设置页 | 完成到演示码表 | 导航语音、音量、光边规则、自定义键、齿比与电子变速、雷达。debug 包有「连接演示码表」（内存里的 `FakeDevice`），模拟器上逐项改过，以码表回的 `Settings` 为准 |

和本文的出入：

- 地图出图按 K1 放在 `app/src/full/.../map`（`VirtualDisplayAmap`，由 r4-probe 整理），不单独成模块。`foss` 的 `createAmapRaster` 返回 null。还没接 `MapPipeline`（M5），按需渲染等 A7。
- 13.2 的音量键标记只在录制页打开时有效。锁屏时安卓只把音量键交给正在放音频的 App 的媒体会话（模拟器上试过远程音量的 `MediaSession`，收不到），不为此放无声音频。锁屏时用通知里的「标记」按钮。
- Compose BOM 用 2024.12.01、activity 1.9.3、core-ktx 1.15.0、lifecycle 2.8.7：AGP 8.7.3 + compileSdk 35 下能用的最后一组，更新的要求 compileSdk 36 和 AGP 8.9 以上。
- 录数据服务一律用 `startService` 启动（只从前台的录制页和录制中的通知发），不用 `startForegroundService`：后者要求服务必须调 `startForeground`，前置检查（权限、GPS、存储）没过就退出时系统会让 App 崩溃。录制页回到前台时发一次「导出被中断的录制」，失败的下次再试。
- 定位回调写成完整的 `LocationListener` 对象，不写 lambda：API 29 及以下 `onStatusChanged`、`onProviderDisabled` 等没有默认实现，lambda 只实现了 `onLocationChanged`，系统一调就 `AbstractMethodError`。
- 链路在 `OTA_ONLY` 下只放行升级要的消息（`TransferBegin{FIRMWARE}`、块、`TransferEnd`、`TransferCancel`、`OtaApply`），上层发别的直接拒绝（§9「OTA 通道冻结」）。
- 模拟器上停止录制时，system_server 退订 NMEA 和 GNSS HAL 互相等锁卡死过一次（2026-12-01），App 主线程跟着卡成 ANR，系统定位要重启模拟器才恢复。App 改在传感器线程退订定位，主线程和导出不受影响。系统侧的卡死 App 修不了，真机上会不会出现待观察。
- `full` 调试包约 200 MB，主要是高德导航 SDK 两个 ABI 的 `.so`（各 50–70 MB）。发版时按 ABI 拆包。
- 演示码表只进 debug 包：`debugImplementation(testFixtures(project(":core")))`，release 的 `createDemo` 返回 null。
- 约定的验收命令 `./gradlew assembleDebug testDebugUnitTest`：`:app` 有两个变体，没有同名任务，所以 `app/build.gradle.kts` 注册了一个 `testDebugUnitTest`，依赖两个变体的单测和 `:core:test`。

## 2. 模块与包

```
android/
  core/          纯 JVM（Kotlin），无 Android 依赖
    link/          分片、三队列发送、请求表与超时、会话状态机（PROTOCOL §5–§10）
    xfer/          传输发送方、接收方状态机（§11.4、§11.5）、续传记录
    nav/           NavState 生成、路线分段与简化、RouteRequest 回应表（§13.3）
    frame/         底图帧编码：RGB565/INDEXED8、条带、LZ4/deflate、CRC-32（§13.4）
    geo/           WGS-84 ↔ GCJ-02、墨卡托、距离、折线投影
    gpx/ fit/      GPX 解析、FIT 读（教练用）
    coach/         CP/W'、FTP、CTL/ATL/TSB 计算
    recording/     回放文件格式的读写
    voice/         导航语音：IMA ADPCM、VoiceClip 切片、WAV 读回、VoiceRelay（6.7）
    state/ sensor/ plugin/ ride/  界面状态机（design/app.md）：Step、传感器配对、插件生命周期、手机码表模式；规划在 nav/，离线地图下载在 map/
    light/ settings/ map/  光边定义读取、齿比输入、高德图日夜（7.1）、Mapsforge 文件头（第 9 节）
    generated/     protoc lite 生成代码 + 从 .options 生成的长度上限常量
  plugin-api/    AIDL 接口与几个 Parcelable，单独发 AAR
  app/
    src/main/      所有变体共用：LinkService、BLE、MapLibre、BRouter、记录、同步、插件、教练、界面
    src/full/      高德：导航引擎、VirtualDisplay 出图、静态图
    src/foss/      高德接口的空实现（界面不显示高德入口）
```

运行时的写者：

```
        界面（Compose，只读 StateFlow，发命令）
            │
   ┌────────┴──────── LinkService（前台服务，进程内单例）─────────┐
   │  Session（§10.2 状态机）  TxQueue（CONTROL > MAP_FRAME > FILE） │
   │  Transfers（§11）         BleTransport（GATT 队列）            │
   └──┬───────────┬───────────┬───────────┬───────────┬───────────┘
      │           │           │           │           │
   NavEngine   MapPipeline  RideSync    PluginHub   NotifyForwarder
  （高德/BRouter（出图状态机）（FIT 下载） （AIDL）   （通知监听）
   /GPX）
```

- 每个功能各有一份自己的状态，只有它自己写。跨功能只经 `LinkService` 收发消息，不互相改状态。
- 持久数据（设置缓存、已下载 FIT、路书、插件授权、同步令牌）用 Room 一个数据库。同步令牌、API Key、用户填的高德 Key 用 Android Keystore 的密钥加密后再存，不进备份（10.3）。
- 码表持有设置和布局的唯一真值（PROTOCOL §13.9）。App 只缓存最后一次 `Settings` 用来显示，改动一律发 `SetSettings{base_revision}`，以回复为准。

## 3. 协议消息与 App 组件

每条消息只有一个负责的组件。

| 消息 | 方向 | App 里谁负责 | 说明 |
|---|---|---|---|
| `Hello` / `DeviceHello` | P / D | `Session` | §10.2 状态机。`features` 列出 App 实现了的全部功能（PROTOCOL §9、§14：对端没声明的功能不发，漏声明 `FEATURE_NAV` 码表就不会发 `RouteRequest`），不只 64、65 两个手机专用值。`PHONE_MAP_PROVIDER` 按发 `Hello` 那一刻能不能出图填，不按变体：高德可用（6.6 的可用性状态为 `OK`）或做了 7.6 的 OSM 栅格时才填。可用性变了（用户填了 Key、撤回隐私同意）在同一连接上重发 `Hello`（§10.4 允许）。`max_message` 填 8192（不小于 `DeviceMsg_size` 2236，§5）。`DeviceHello.code = INCOMPATIBLE` 进 `OTA_ONLY`，界面只留固件升级入口 |
| `Result` | D | 请求表 | 按 `req` 回给发起者。同时未回复的请求不超过 4 个（§8），超出的在请求表里排队 |
| `TimeSync` | P | `Session` | 就绪后、每小时、`ACTION_TIMEZONE_CHANGED` |
| `DeviceStatus` | D | `LinkService` 发布为 StateFlow | `map_visible` 给 MapPipeline，`storage` 给传输和 `RideSync`，`gnss_fix` 给 `LocationBridge` 决定发不发 `PhoneLocation`，`color_scheme_now` 给 MapPipeline 定日夜（7.1） |
| `Settings` | D | `LinkService` 持有最后一份，发布为 StateFlow | 就绪后 `GetSettings` 一次，之后靠码表主动推。MapPipeline 读 `map_mode`、`map_heading_up`、`map_zoom_x100`、`color_scheme`；设置页只发 `SetSettings` |
| `RoutePart` / `NavState` | P | `NavEngine` | 第 6.4 节 |
| `RouteRequest` / `NavControl` | D | `NavEngine` | §13.3 回应表 |
| `TransferBegin{MAP_FRAME}` + 块 | P | `MapPipeline` → `Transfers` | 第 7 节 |
| `MapProviderStatus` | P | `MapPipeline` | 就绪后一次（高德模式），出图方式变化时（§12） |
| `MapViewRequest` / `MapFrameStatus` | D | `MapPipeline` | 触发出图；统计解码耗时 |
| `TransferBegin{VECTOR_PACK}`、`ListVectorPacks`、`DeleteVectorPack` | P | 离线地图页 → `Transfers` | 传前比对 `DeviceHello.map_format_major` |
| `TransferBegin{MAP_STYLE}` | P | 样式编辑 | 比对 `map_style_major` |
| `PhoneLocation` | P | `LocationBridge` | `gnss_fix = false` 或码表精度更差时，每秒最多一次。只在 App 能定位时发：前台，或服务已带 `location` 类型（4.5）。后台且没有该类型时不发 |
| `DeviceLocation` / `LiveData` / `LiveSubscribe` | D / D / P | `LocationBridge`、仪表界面 | 订阅由 `LinkService` 一处算出：仪表界面在前台要 `LIVE_TOPIC_DATA`，导航中要 `LIVE_TOPIC_LOCATION`。后台时降到 1 s（§13.7），但导航中不取消位置订阅，否则位置注入断（6.5）。断开会清订阅（§10.4），每次就绪重发 |
| `RideList`、`VectorPackList` | D | 发请求的 `RideSync`、离线地图页 | 分页回复，`more` 为真继续拉 |
| `SensorCommand` / `SensorList` | P / D | 传感器页 | 码表是中心，App 只遥控 |
| `ListRides`、`DeleteRide`、`DownloadRequest{RIDE_FIT}` | P | `RideSync` | 第 10.2 节 |
| `SetSettings` | P | 设置页 | 带 `base_revision`，冲突按 §13.9；结果以码表推回的 `Settings` 为准（上面 `Settings` 行） |
| `GetLayoutInfo`、`PutLayout`、`TRANSFER_LAYOUT` / `LayoutInfo` | 双向 | 布局编辑 | 字段键表以 ui.md 6.2「布局键」列为准，是公开契约，只加不改（2026-11-30 定，DESIGN.md） |
| `CustomFields`、`Alert`、`AlertDismiss` | P | `PluginHub` | 第 11 节 |
| `Notification`、`NotificationDismiss` | P | `NotifyForwarder`（`NotificationListenerService`） | 用户选应用，§13.11 |
| `TRANSFER_FIRMWARE`、`OtaApply` / `OtaStatus` | P / D | 固件升级页 | §13.12 |
| `TRANSFER_ROUTE_FILE` | P | 路书页 | 第 10.1 节 |
| `VoiceClip` | P | `VoiceRelay` | 第 6.7 节。只在 `DeviceHello.audio_codecs` 非空、声明了 `VOICE_CLIP` 时发 |
| `RadarData` | D | 仪表界面 | 订阅 `LIVE_TOPIC_RADAR`，手机界面显示后车；高德云端预警不和它合并（PROTOCOL §13.7） |
| `RideEvent` | D | `PluginHub` | 订阅 `LIVE_TOPIC_RIDE_EVENTS`，经插件监听器转给第三方 App（第 11 节） |
| `Settings.drivetrain`、`key5_*`、`volume_percent`、`voice_prompts`、`sound` | P | 设置页 | 齿比（机械变速推算档位，PROTOCOL §13.15）、自定义键的短按/双击/长按、音量、导航语音、提示音开关 |
| `Settings.light_*` | P | 设置页 | 光边中区数据色、只在提醒时亮、区间颜色（码表声明 `FEATURE_LIGHT_EDGE` 才显示）。颜色选项和默认色读 `docs/design/light-animations.json`，构建时拷进 assets |
| `SensorCommand` 的雷达、电子变速 | P | 设置页 | 雷达来源（ANT+ 或 Varia 蓝牙）和电子变速都是码表配对的传感器，设置页只遥控 |

文本字段发送前按 `.options` 上限在 UTF-8 字符边界截断（PROTOCOL §7）。上限常量由构建脚本从 `.options` 生成到 `core/generated`，不手抄。截断只用于显示文字；作标识用的字段（`CustomField.key`、`source_id`、`pack_id`、`ride_id`）截断会改变身份，超限时拒绝或按第 11 节处理，不截断。

会话进 `READY` 后 `LinkService` 依次做（PROTOCOL §10.1）：`TimeSync` → `LiveSubscribe` → `GetSettings` → `NavEngine` 回应 `RouteRequest` → 高德模式下 `MapProviderStatus` → 有中断的可续传传输则重发 `TransferBegin`（同 `sha256`）。手机发起的传输 `xfer_id` 取 1–127 的奇数，按顺序循环（§11.1）。

## 4. BLE 中心

### 4.1 连接与参数

按 PROTOCOL §4、§10.1 的顺序：`connectGatt(transport = LE)` → 首次 `createBond()`（系统弹数字比较框）→ `requestMtu(517)` → `setPreferredPhy(2M, 2M)` → `discoverServices()` → 写 TX 的 CCCD → `Hello`（Write with response）。块大小一律按 `onMtuChanged` 的实际值算（§6 公式），不假设 247。

传文件、推底图前 `requestConnectionPriority(HIGH)`，传完 10 s 后回 `BALANCED`。

### 4.2 GATT 队列

Android 同一时刻只允许一个未完成的 GATT 操作。`BleTransport` 内部一个协程加一个 Channel 串行执行所有操作，每个操作带超时：

```
TxQueue 取下一条消息 → 分片 → 每片一个 GattOp.Write
GattOp 队列（单消费者）
  发出 writeCharacteristic(char, value, WRITE_TYPE_NO_RESPONSE)   API 33+ 的新签名
    返回 ERROR_GATT_WRITE_REQUEST_BUSY → 退避 5 ms 重试
  等 onCharacteristicWrite（超时 2 s → 断开重连，按链路异常处理）
  取下一个
```

- 读写回调都在 Binder 线程，回调里只把结果投进 Channel，不在回调里做事。
- `Hello` 用带响应写，其余用不带响应写（§4）。
- minSdk 26 到 32 用旧的 `characteristic.value = …` 签名，包一层。

### 4.3 重连

会话状态机照 PROTOCOL §10.2 逐格实现，`Session` 在 `:core`，`BleTransport` 只上报事件（连接成功、加密完成或失败、订阅完成、断开）。

安卓没有直接的「加密完成」回调，事件要由 `BleTransport` 从下面几处合成（推测，按 Android 的 BLE 行为推断，没实测，A23）：

| §10.2 事件 | 安卓上的来源 |
|---|---|
| 加密完成 | 首次：`ACTION_BOND_STATE_CHANGED` 变为 `BOND_BONDED`。已绑定：写 TX 的 CCCD 成功（CCCD 要求加密 + 认证，写成功说明链路已加密） |
| 加密失败 | `BOND_BONDING` 后回到 `BOND_NONE`；或已绑定时写 CCCD 返回认证或加密不足的错误 |
| 订阅完成 | 写 CCCD 的 `onDescriptorWrite` 成功。所以已绑定时「加密完成」和「订阅完成」是同一个回调，先后各报一次 |
| 断开 | `onConnectionStateChange(STATE_DISCONNECTED)`；蓝牙被关（`BluetoothAdapter.ACTION_STATE_CHANGED` 变 `STATE_OFF`）也按断开报 |

- 断开后的「重连」动作：先用 `connectGatt(autoConnect = true)` 挂一个后台连接请求，由系统在码表出现时连上，不靠我们轮询扫描。遇到 status 133 等错误时 `close()` 掉这个 `BluetoothGatt`，按 §10.2 的 1、2、4 … 30 s 退避再挂。
- 加密失败进 `NEED_PAIRING`，不自动重连（§10.2）。
- 被 `BUSY` 断开按 30 s 重试。
- 连接请求本身失败（这个 `BluetoothGatt` 从没连上就报断开或 133）不是 §10.2 的「断开」（DISCONNECTED 下断开无动作，会停在那里不再重连），`BleTransport` 报 `Session` 的 `CONNECT_FAILED`，在 DISCONNECTED 里按同一退避再挂，NEED_PAIRING 下无动作（2026-12-01 加）。
- 连接成功后会话不在 SECURING（NEED_PAIRING 下被系统连上）时，不发起配对、不订阅，等会话的断开动作生效。
- 蓝牙关着时不挂连接请求、不退避，等 `STATE_ON` 再从 `DISCONNECTED` 开始。

### 4.4 配套设备（CompanionDeviceManager）

首次添加码表走 `CompanionDeviceManager.associate()`（过滤服务 UUID `4f520001-…`），不走 App 自己的扫描页。好处（Android 官方文档所述的豁免，具体以各版本文档为准）：

- 关联后、并在 manifest 声明 `REQUEST_COMPANION_START_FOREGROUND_SERVICES_FROM_BACKGROUND`（官方建议优先用它，而不是 `REQUEST_COMPANION_RUN_IN_BACKGROUND`）时，可以从后台启动前台服务，不受 Android 12 起的后台启动限制。
- Android 12 起 `startObservingDevicePresence()`：码表出现在附近时系统唤起 App 的 `CompanionDeviceService`，App 再启动 `LinkService`。App 被杀后也能自己回来。
- `connectedDevice` 类型的运行时前提由 `BLUETOOTH_CONNECT` 满足。官方前提列表里没有「CDM 关联」这一项。
- 这个豁免只管 `connectedDevice`。`location` 类型受「使用期间权限」限制，CDM 不在其豁免列表里，见 4.5。

minSdk 26 的设备（Android 8–11）没有 presence 回调，退回「App 在前台时连接，`LinkService` 常驻」。

### 4.5 前台服务类型

| 场景 | 服务 | `foregroundServiceType` | 权限 |
|---|---|---|---|
| 码表连着（不论是否导航） | `LinkService` | `connectedDevice` | `FOREGROUND_SERVICE_CONNECTED_DEVICE` + `BLUETOOTH_CONNECT` |
| 导航中、手机定位、高德出图 | 同一个 `LinkService` 加类型 | `connectedDevice \| location` | 再加 `FOREGROUND_SERVICE_LOCATION` + 精确定位 |
| 离线地图等大文件下载 | WorkManager 长任务 `setForeground` | `dataSync` | `FOREGROUND_SERVICE_DATA_SYNC`。受 6 小时上限 |
| 手机录骑行数据（第 13 节） | `RecorderService` | `location \| connectedDevice` | 同上 |

- `location` 类型必须在 App 有可见界面时启动（用户在手机上点「开始导航」），不申请后台定位权限。Android 14 起后台创建带 `location` 类型的服务直接抛 `SecurityException`。豁免只有系统组件启动、点通知、点小部件等几种，CDM 不算（官方「while-in-use」豁免列表，2026-11-30 读）。
- 由此产生的限制：手机在后台时，码表发起的导航（`RouteRequest` / `NavControl`）无法给服务加上 `location`。可行做法：O1 `LinkService` 发一条带「开始导航」按钮的通知，用户点通知（在豁免内）后加类型；O2 这种情况下手机不定位，只用码表位置注入（第 6.5 节），但 `startNavi(1)`「会自动打开手机卫星定位」，没有 `location` 类型时能否导航要实测（A22）。建议 O1，待用户定（U12）。O1 依赖通知：用户拒了 `POST_NOTIFICATIONS`（Android 13+）时通知不显示，前台服务照常跑，但这条路走不通，只剩「打开 App 再开始」。
- 虚拟屏出图不需要单独的类型，它跑在 `LinkService` 里。私有 `VirtualDisplay` 不需要录屏授权，r4-probe 已证明。

### 4.6 后台保活的边界

- 手机熄屏、Doze：前台服务 + 系统允许的网络访问。导航进行中额外持一个 `PARTIAL_WAKE_LOCK`，导航停止即释放（probe 是常持 1 小时，App 不这么做）。
- 导航之外只连着码表时，不持 wake lock，靠 BLE 回调唤醒。
- 码表侧已经处理 App 被冻结或被杀（PROTOCOL §14 场景表：5 s 无 `NavState` 自行跟随，插件格到期显示 `--`），App 不为此另发消息。

### 4.7 边界场景

各组件在异常情况下的反应集中在这里，对应 PROTOCOL §14 场景表的手机一列。没写的组件无变化。

| 场景 | `Session` / `LinkService` | `NavEngine` | `MapPipeline` | 其他 |
|---|---|---|---|---|
| 链路断开（码表走远、关机、低电） | §10.2 → `DISCONNECTED`，挂后台重连（4.3） | 继续导航，状态不变；`LocationBridge` 回 `PHONE_GNSS`。重连后按 §13.3 回应表补发 | → `STOPPED`，在传的帧作废 | 可续传传输记下 `sha256`，重连后续传；插件接口 `alert` 回 `UNSUPPORTED` |
| App 进程被系统杀 | 内存状态全丢。Android 12+ 由 CDM presence 拉起，8–11 等用户打开 | 回 `IDLE`。重连后对 `RouteRequest` 回 `NavState{IDLE, 0}`，码表自行跟随（§13.3）。是否自动恢复被杀前的导航待定（U10） | 从 `IDLE` 重新开始 | 心跳检测弹保活引导（第 5 节）；FIT 下载按 `ride_id + sha256` 续传；录数据：已写的部分在下次打开 App 时导出（RECORDING.md 第 3 节） |
| 用户在最近任务里划掉、国产系统「强制停止」 | 同上，但强制停止后 App 收不到广播，CDM 回调是否还来没核（A24） | 同上 | 同上 | — |
| 手机熄屏、Doze | 前台服务保持，无变化 | 导航中持 wake lock（4.6） | 照常，SDK 失败时降级（7.2） | — |
| App 冻结（链路在，进程不跑） | 无动作 | 码表 5 s 没 `NavState` 自行跟随，恢复后照常 | 恢复后码表若要图会发 `MapViewRequest` | — |
| 没网 | 无变化 | 首次算路失败回 `IDLE` 并提示；重算失败进 `REROUTE_FAILED`，等网络恢复再试（6.3）。OSM 模式 BRouter 离线不受影响 | 静态图失败 → `NONE`；SDK 可能画出空白瓦片（7.3） | 同步任务等网络（WorkManager 约束）；MapLibre 只显示缓存瓦片 |
| 高德 Key 失效、没填、没同意隐私 | 下次 `Hello` 不声明 `PHONE_MAP_PROVIDER`（第 3 节） | 高德算路不可用，界面提示，只能走 OSM 模式 | SDK 失败 → `STATIC`；Web Key 也失效 → `NONE` | 6.6 的可用性状态是唯一判断处 |
| 定位权限被拒或撤回 | 无变化 | 不能开始高德导航（高德要自己定位；外部注入能否顶替见 A1）；OSM 模式可只用码表位置跟随 | 无变化 | 不发 `PhoneLocation`；录数据功能不可用 |
| 手机存储写满或不可用 | 无变化 | 无变化 | 无变化 | 录数据：开始前查到就不开始；录制中写入失败则停止录制，已写的部分留着，空出空间后下次打开 App 导出（RECORDING.md 第 3 节「中断后导出」） |
| 蓝牙权限（`BLUETOOTH_CONNECT`）被撤回 | Android 撤回运行时权限会结束 App 进程，按「被杀」处理；重启后停在「需要授权」，不连 | — | — | — |
| 通知权限被拒 | 前台服务照常（通知只在任务管理器里可见） | 4.5 的 O1 走不通 | — | 被杀后的保活引导改在下次打开 App 时显示 |
| 码表 U 盘模式 | 无变化 | 无变化 | 无变化 | 文件类传输被 `TransferCancel{STORAGE_BUSY}`，等 `DeviceStatus.storage` 回到 `OK` 或 `FULL` 再续传；`RideSync` 同样等 |

## 5. 国产系统保活引导

原生 Android 上前台服务够用，国产系统还会按自己的规则杀后台。做法是引导用户手动放行，不用双进程互拉、无声音乐这类手段。

| 厂商（`Build.MANUFACTURER`） | 要用户打开的项 |
|---|---|
| Xiaomi / Redmi（HyperOS、MIUI） | 自启动、省电策略「无限制」、最近任务里锁定 |
| Huawei / Honor | 应用启动管理改「手动管理」三项全开、电池优化「不允许」 |
| OPPO / OnePlus / realme（ColorOS） | 自启动、后台耗电「允许」、关联启动 |
| vivo / iQOO（OriginOS） | 后台高耗电「允许」、自启动 |
| 其他 | 系统电池优化白名单（`ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS`） |

- 每项一个按钮，用 `Intent` 跳到对应设置页；厂商页面的组件名随系统版本变，跳不过去时退到 App 详情页，并显示文字步骤。组件名表放一个数据文件，不散在代码里。项名和路径以 dontkillmyapp.com 和各机型实测为准，上表是常见叫法（待核 A3）。
- 检测被杀：导航中每 10 s 写一次心跳时间。下次启动发现上次导航中心跳中断超过 60 s、且不是用户停止的，弹一次引导。
- 华为 HarmonyOS NEXT（5.0 起）不运行安卓 APK，不在支持范围。

## 6. 高德骑行导航（`full` 变体）

### 6.1 依赖与版本

2026-11-30 查：

| 来源 | 最新 |
|---|---|
| 高德官网更新日志 | V11.3.300（2026-11-24，含「安全合规改造升级」）。上一版 V11.3.100（2026-09-22） |
| Maven Central `com.amap.api:navi-3dmap-location-search` | 两个 11.3.100：`…_loc11.3.000_sea9.8.1`（2026-09-23 发布）和 `…_loc11.3.101_sea9.8.1`（2026-10-19 发布，较新）。`maven-metadata.xml` 的 `<latest>`/`<release>` 却指向 loc11.3.000，所以写 `latest.release` 会拿到旧的 |
| Maven Central `com.amap.api:navi-3dmap`（不含定位、搜索） | `10.0.800_3dmap10.0.800`（2024-08-15 之后不再更新） |
| Maven Central `com.amap.api:3dmap`（r4-probe 用的） | `10.0.600`（2024-03-18 之后不再更新） |

- 用 `navi-3dmap-location-search`，固定 `11.3.100_3dmap11.3.100_loc11.3.101_sea9.8.1`。官网的 11.3.300 还没上 Maven Central，上了再升。
- 11.2.000 去掉了 32 位支持，11.3.100 又恢复（更新日志原话「恢复支持32位操作系统」，没写 ABI 名）。`abiFilters` 保留 `arm64-v8a`、`armeabi-v7a`，不带 x86：r4-probe 已发现不过滤时 x86_64 模拟器会因高德没有 x86 库而加载失败。模拟器用 arm64 镜像或只测非高德部分。
- 有第三方说 10.1.600 之后的 11.x 离线地图下载要单独开通权限，官方没查到（待核 A4）。离线地图包不是 v1 必需。
- r4-probe 的结论是在 10.0.600 上得到的，换 11.3.100 后要重跑一次（M5 开工前）。

### 6.2 骑行算路与导航

`AMapNavi`（官方 Javadoc，`a.amap.com/lbs/static/unzip/Android_Navi_Doc/`）：

| 用途 | 接口 | 备注 |
|---|---|---|
| 自行车算路 | `calculateRideRoute(to)`（起点为当前位置）、`calculateRideRoute(from, to)`、`calculateRideRoute(fromPoi, toPoi, strategy)` | 带途经点的重载 `(fromPoi, wayPoints, toPoi, strategy)` 标「当前接口为收费接口」，要走商务工单，v1 不用 |
| 电动车算路 | `calculateEleBikeRoute(…)` | 不用。11.2.100 起电动车算路支持途经点（更新日志），收费与否没查 |
| 开始、停止 | `startNavi(1)`（1 实时，2 模拟）、`stopNavi()` | 模拟导航用于开发调试，速度 `setEmulatorNaviSpeed`，骑行 10–50 km/h |
| 重算 | `reCalculateRoute(0)` | 「骑步行忽略此参数，传0即可」 |
| 路线 | `getNaviPath()` | 驾车、骑行、步行共用 `AMapNaviPath` |

回调 `AMapNaviListener`（主线程）里骑行可用的：`onCalculateRouteSuccess/Failure(AMapCalcRouteResult)`（含重算）、`onReCalculateRouteForYaw()`（偏航后、重算前）、`onNaviInfoUpdate(NaviInfo)`、`onLocationChange(AMapNaviLocation)`、`onArriveDestination()`、`onGpsSignalWeak(boolean)`。标「仅驾车」的（车道、路口放大图、拥堵重算、电子眼等）不用。

`NavControl` 对应：`STOP` → `stopNavi()`；`REROUTE` → `reCalculateRoute(0)`。`PAUSE` / `RESUME` 不能映射到 `pauseNavi()` / `resumeNavi()`：Javadoc 写明两者「仅支持模拟导航」。实时导航的暂停做成 `NavEngine` 自己的 `PAUSED` 状态：高德继续跑，App 丢弃这期间的偏航和算路回调，每秒照常发 `NavState{PAUSED, 当前 route_id}`（不发的话码表 5 s 后转自行跟随，PROTOCOL §13.3）；`RESUME` 后 `reCalculateRoute(0)` 从当前位置接回（提案）。暂停期间高德可能已自行换了内部路线，所以恢复时一律重算，不沿用。

### 6.7 导航语音（`VoiceRelay`）

2026-12-01 定（DESIGN）：高德导航 SDK 给播报文字，手机 TTS 合成，压缩后经 BLE 发码表的扬声器播放（PROTOCOL §13.13），不走经典蓝牙音频。2026-12-01 实现（1.2）。

```
高德 onGetNavigationText ─┐
设置页「试听导航语音」 ───┴─> LinkHub.navText ─> VoiceRelay ─┬─ 码表能收：AndroidTts 合成 ─> 编码 ─> 切片 ─> CONTROL 队列
                                                              └─ 没连码表或码表不收语音：手机 TTS 直接念
```

1. 播报文字：`AMapNaviListener.onGetNavigationText(int, String)`，用 `SimpleNaviListener` 只覆盖这一个；`AMapNavi.setUseInnerVoice(false, true)` 关 SDK 自带的语音。两个名字已在 11.3.100 的 jar 里用 javap 核对（2026-12-01），`setUseInnerVoice` 两个参数的含义（jar 里没有参数名）和骑行导航是否给文字还要模拟导航实测（A26）。代码在 full 的 `nav/AmapVoice.kt`，M4 的 `NavEngine` 调它。jar 里还有 `AMapNaviPcmListener`（内置语音的 PCM 回调），没用。
2. 合成：`TextToSpeech.synthesizeToFile` 写 WAV，`core/voice/Wav` 读回、混成单声道、线性插值重采样到 16 kHz。引擎没就绪或不支持中文时算合成失败，退到手机自己念。国产系统的默认引擎没核（A27）。
3. 压缩：按码表 `audio_codecs` 的顺序取第一种手机能编的。Opus 用系统的 `MediaCodec`（API 29 起，模拟器上是 `c2.android.opus.encoder`），16 kbit/s，每包 20 ms；IMA ADPCM 是 `core` 自写的，纯 JVM。
4. 发送：`LinkClient.sendVoice` 切成 `VoiceClip`，每条一个分片，`clip_id` 本连接内从 1 递增。还在队列里的旧片段先撤回（`PhoneLink.replaceVoice`），码表收到新 `clip_id` 的 `seq 0` 会丢掉收了一半的旧片段。
5. 一段播报只发一个片段，超过 10 s 或 24 KB 的部分截掉，不拆段：码表上新的导航语音取代旧的，拆成两段发时后一段会打断前一段（2026-12-01 改，原写「按句号拆成几段」）。IMA ADPCM 因此最长约 3 s（U16）。
6. 新播报取代旧播报：`VoiceRelay` 只记最新播报的代号，合成结果回来时代号不是最新的就丢（L3），合成期间码表断开或关了语音时按回来那一刻的状态重判。交错用例在 `VoiceRelayTest`。
7. `Settings.voice_prompts = false` 时不合成、不发，手机也不念。没连过码表时按开着算。

装了把堵扩展件时转发给对应一侧，属于 ROADMAP「把堵扩展件」，v1 不做。

### 6.3 偏航重算时序

高德的回调到协议消息（PROTOCOL §13.3 时序）：

```
高德                         NavEngine                          LinkService
onReCalculateRouteForYaw ──> NavState{OFF_ROUTE}，紧接 REROUTING ─> CONTROL
                             通知 MapPipeline：取消在传的帧 ──────> TransferCancel（CONTROL）
onCalculateRouteSuccess ───> 新 route_id（随机非 0）
                             getNaviPath → GCJ→WGS → 简化 → 分段
                             RoutePart{part 0} ────────────────────> CONTROL
                             NavState{ACTIVE, 新 route_id} ────────> CONTROL
                             RoutePart{1..n} ──────────────────────> CONTROL
                             MapPipeline 出新帧 ───────────────────> MAP_FRAME
onCalculateRouteFailure ───> NavState{REROUTE_FAILED}，30 s 后 reCalculateRoute(0) 自动重试
```

- `onCalculateRouteSuccess` 同时用于首次算路和重算。`NavEngine` 用自己的状态（`IDLE / PLANNING / ACTIVE / OFF_ROUTE / REROUTING / REROUTE_FAILED / PAUSED / ARRIVED`，与 `NavStatus` 一一对应，多一个 App 内的 `PLANNING`）区分，不靠回调来源猜。`PLANNING` 对外不发 `NavState`（码表还没有这条路线）。
- 每次算路请求记一个请求代号。回调到达时代号不是当前的（用户已停止导航或又发起了新算路），丢弃结果（工作区 L3）。
- 没网时 `REROUTE_FAILED` 不按 30 s 空转，等 `ConnectivityManager` 报网络可用再试；有网时 30 s 一次。

`NavEngine` 状态 × 事件（高德和 OSM 两个实现共用；「发停止」= `NavState{IDLE, 当前 route_id}`，「发空闲」= `NavState{IDLE, 0}`）：

| 状态 \ 事件 | 用户开始导航 | 算路成功（代号当前） | 算路失败 | 偏航 | 到达 | 停止（App 或 `NavControl.STOP`） | `PAUSE` | `RESUME` | `REROUTE` | 重试时机到 | `RouteRequest` | 链路断开 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `IDLE` | 新代号，算路 → `PLANNING` | 丢弃（代号已作废） | 同左 | — | — | 发空闲 | 发空闲 | 发空闲 | 发空闲 | — | 发空闲 | 无动作 |
| `PLANNING` | 换新代号重算 | 新 `route_id`，发 part 0、`NavState{ACTIVE}`、其余段 → `ACTIVE` | 界面按原因提示（没网、Key、权限）→ `IDLE` | — | — | 作废代号，发空闲 → `IDLE` | 无动作 | 无动作 | 无动作 | — | 发空闲 | 无动作，算完照常进 `ACTIVE`，重连后补发 |
| `ACTIVE` | 界面先确认替换；确认后发停止，新代号 → `PLANNING` | 不可达 | 不可达 | 发 `OFF_ROUTE`，开始重算 → `REROUTING`（MapPipeline gen+1） | 发 `ARRIVED` → `ARRIVED` | `stopNavi`，发停止 → `IDLE` | → `PAUSED` | 无动作 | 重算 → `REROUTING` | — | 按 §13.3 回应表 | 继续导航 |
| `OFF_ROUTE`（OSM 实现才停留；高德偏航回调后立即重算） | 同 `ACTIVE` | 不可达 | 不可达 | 无动作 | 不可达 | 同 `ACTIVE` | → `PAUSED` | 无动作 | 重算 → `REROUTING` | — | 同上 | 同上 |
| `REROUTING` | 同 `ACTIVE` | 新 `route_id`，按 6.3 时序发 → `ACTIVE` | 发 `REROUTE_FAILED` → `REROUTE_FAILED` | 无动作（已在重算） | 发 `ARRIVED` → `ARRIVED` | 作废代号，发停止 → `IDLE` | 作废代号 → `PAUSED` | 无动作 | 无动作 | — | 同上 | 同上 |
| `REROUTE_FAILED` | 同 `ACTIVE` | 不可达 | 不可达 | 无动作 | 发 `ARRIVED` → `ARRIVED` | 发停止 → `IDLE` | → `PAUSED` | 无动作 | 重算 → `REROUTING` | 重算 → `REROUTING` | 同上 | 同上 |
| `PAUSED` | 同 `ACTIVE` | 丢弃 | 丢弃 | 丢弃 | 丢弃 | 发停止 → `IDLE` | 无动作 | 重算 → `REROUTING` | 无动作 | — | 同上，状态填 `PAUSED` | 同上 |
| `ARRIVED` | 新代号 → `PLANNING` | 不可达 | 不可达 | 无动作 | 无动作 | 发停止 → `IDLE` | 无动作 | 无动作 | 无动作 | — | 同上 | 同上 |

- 同一 `route_id` 重发（回应 `RouteRequest`）时折线原样重发，下标不变，不从当前位置重新切：`matched_point_index`、`Maneuver.point_index` 都按整条折线算。
- 导航中进程被杀，状态随进程丢失，见 4.7。

### 6.4 路线与状态的生成

- **折线**：`AMapNaviPath.getCoordList()`（GCJ-02）→ `geo` 转 WGS-84 → Douglas-Peucker 简化（阈值 2 m，提案）。每个转向点强制保留为顶点，简化后重新算 `Maneuver.point_index`。→ 按 257 点、16 个转向分段，且每段编码后不超过 `DeviceHello.max_message`（§13.3、`nav.options` 注释），哪个先到按哪个切。坐标是度 × 1e6（不是 `LatLng` 的 1e7）。
- **转向**：`AMapNaviPath.getSteps()` 的图标类型 → `ManeuverType`，映射表放 `core/nav`，未知类型映射为 `MANEUVER_UNSPECIFIED` 并记日志（T9）。
- **海拔**：高德骑行路线是否带海拔查不到（T13）。不带时 v1 不填 `first_ele_dm`，码表的爬坡页按「没有海拔」处理。DEM 来源待定（U8）。
- **NavState**（每秒，状态变化立即）：

| 字段 | 来源 |
|---|---|
| `distance_to_next_m` | 自己算：`matched_point_index` 处沿简化折线到下一个转向点的距离。`NaviInfo.getCurStepRetainDistance()` 在 Javadoc 里标「仅驾车」，骑行不用 |
| `remaining_distance_m`、`remaining_time_s` | `getPathRetainDistance()`、`getPathRetainTime()`（秒），Javadoc 没标仅驾车 |
| `eta_utc_ms` | 发送时刻 + `remaining_time_s` |
| `current_road`、`next_road` | `getCurrentRoadName()`、`getNextRoadName()`，按 `.options` 截断 |
| `next_maneuver_index` | 当前 step 序号映射到分段后的转向序号 |
| `matched_point_index` | `onLocationChange` 给的吸附位置，投影到我们简化后的 WGS-84 折线上取下标。不用高德内部的 link/point 下标，因为折线已被简化 |
| `off_route_distance_m` | 偏航时手机位置到折线的距离，`geo` 算 |

以上方法名 2026-11-30 对过 `NaviInfo` 在线 Javadoc。同页标「仅驾车」的还有 `getCurStepRetainTime`、`getCurLinkRetainDistance`、`getPathId`，都不用。转向类型用 `getIconType()`。

### 6.5 外部位置注入（ROADMAP「隧道航位推算」，T7）

接口（官方 Javadoc，2026-11-30 读）：`setIsUseExtraGPSData(true)` 打开开关后 `setExtraGPSData(int type, Location)` 才生效。`type` 1 为「系统默认返回的定位坐标」（即 WGS-84），2 为高德坐标；`Location` 的经纬度、精度、速度、方向、时间「缺一不可」。10.0.2 起另有 `setNewExtraGPSData(type, AMapLocation)`，要求相同，本文不用。Javadoc 没写骑行模式是否支持，要实测。

`LocationBridge` 的状态（一个枚举）：

| 状态 \ 事件 | `DeviceLocation` 新鲜且精度好于手机 | `DeviceLocation` 3 s 没来或码表断开 | 导航停止 | 实测骑行模式不认外部位置 |
|---|---|---|---|---|
| `PHONE_GNSS`（高德用自己的定位） | `setIsUseExtraGPSData(true)` → `DEVICE` | 无动作 | 无动作 | 永久留在本状态 |
| `DEVICE`（每条 `DeviceLocation` 转成 `Location` 注入，type 1） | 注入 | `setIsUseExtraGPSData(false)` → `PHONE_GNSS` | 关开关 → `PHONE_GNSS` | → `PHONE_GNSS` |

- `DeviceLocation` 要码表声明 `FEATURE_DEVICE_LOCATION`，且导航中订阅了 `LIVE_TOPIC_LOCATION`（第 3 节）。码表没声明时一直留在 `PHONE_GNSS`。
- 隧道里码表发的是航位推算位置（`LOCATION_DEAD_RECKONING`），照样注入，高德就不会在隧道里误判偏航。
- `DeviceLocation` 没有方向时（`bearing_valid = false`）用上一个有效方向，不填 0。
- 实测方法：模拟器里关掉系统定位，只注入一条录好的轨迹（第 13 节的回放文件），看 `onNaviInfoUpdate` 的剩余距离是否跟着变、偏航是否触发。

### 6.6 Key 与隐私合规

- **Key**：`local.properties` 里 `amap.key`（安卓 SDK Key）、`amap.webKey`（Web 服务 Key，静态图用），构建时分别进 manifest 占位符和 `BuildConfig`，和 r4-probe 一样。`local.properties` 在 `.gitignore`，CI 不带 Key 也能构建（高德功能运行时报 Key 无效）。
- 高德 Key 绑定包名 + 签名 SHA1，一个 Key 只能用于一个应用，多个应用共用会调用失败；包名和 `applicationId` 不一致报 `INVALID_USER_SCODE`（高德导航 SDK「获取 Key」页）。开源后用户要么自己编译（自己的 keystore、自己的 Key），要么用我们发布的 APK、按我们的包名和发布 SHA1 自己申请 Key（R6，控制台是否允许填别人的包名和 SHA1 待核）。
- 运行时填 Key：导航 SDK 有静态方法 `AMapNavi.setApiKey(Context, String)`，Javadoc 要求「在一切导航接口前调用，建议在application中调用」。地图部分用 `MapsInitializer.setApiKey`（3D 地图 SDK 的接口，接入时核对）。所以 App 可以让用户在设置里填 Key，改 Key 后重启进程生效（U13）。
- 没买高德商用授权时 Key 只能个人、非商业使用（openride-todo R8），所以 App 不内置任何 Key，用户自用自申请。
- **隐私合规**：`NaviSetting.updatePrivacyShow(context, isContains, isShow)` 和 `NaviSetting.updatePrivacyAgree(context, isAgree)`，静态方法，8.1.0 起，Javadoc 写「必须在 AmapLocationClient 实例化前调用」。地图的 `MapsInitializer.updatePrivacyShow/Agree` 没在本轮核对 Javadoc，按同名接口一并调用，接入时核对。首次启动弹 App 自己的隐私说明（写明含高德 SDK 及其收集的信息、链接高德隐私政策），用户同意后才调 `Agree(true)` 并初始化高德。用户拒绝时 `full` 变体退化成和 `foss` 一样，只用 OSM。
- **可用性状态**（一个枚举，`full` 里只由高德初始化模块写）：`NOT_CONSENTED`（没同意隐私）→ `NO_KEY` → `OK`，以及 `KEY_REJECTED`（算路或出图返回 Key 类错误）。用户撤回同意 → `NOT_CONSENTED`；改 Key 后重启进程重新判定。`NavEngine`、`MapPipeline`、`Hello` 的 `PHONE_MAP_PROVIDER` 都读它，不各自判断。SDK Key 和 Web Key 分开：Web Key 的失败只影响静态图（7.5），不改这个状态。哪些错误码算「Key 类」要查导航 SDK 错误码表（A12 一并核）。
- 高德 logo 按条款保留在出的图上；缩放按钮、比例尺、指南针、定位蓝点关掉（`UiSettings`）。帧四角会被码表裁掉一部分，logo 是否必须在码表上可见，条款没查到（待核 A6）。

## 7. 底图出图管线（`MapPipeline`）

### 7.1 什么时候出图

前提全部满足才出图：会话 `READY`；码表声明了 `FEATURE_MAP_RASTER`，手机在本连接的 `Hello` 里声明了 `PHONE_MAP_PROVIDER`；`DeviceStatus.map_visible = true`；并且按 `Settings.map_mode` 二选一：
- `MAP_MODE_AMAP_RASTER`：按下面所有触发出高德图（7.3、7.5）。
- `MAP_MODE_OSM_VECTOR`：码表自绘，手机不主动出图；只在码表发 `MapViewRequest` 时出 OSM 栅格帧（7.6，MAPFORMAT Q8 选 O1 时才做）。

帧参数各有唯一来源：缩放取最近一条 `MapViewRequest.zoom_x100`，没有时取 `Settings.map_zoom_x100`（码表的自动缩放和用户缩放都由码表算，ui.md 第 7 节，手机不另算一份）；朝向取 `Settings.map_heading_up`，`MapViewRequest` 带了 `heading_up` 时以它为准；中心取最近的 `DeviceLocation`（没有时用手机位置）；日夜见下表「夜间切换」。

帧尺寸由 `DeviceHello.display_*` 算（7.3），且宽 × 高 × 每像素字节数不超过 `DeviceHello.map_frame_max_bytes`（码表声明 524 288，FIRMWARE 5.2）。

触发（任一）：

| 触发 | 来源 |
|---|---|
| 码表请求 | `MapViewRequest`（各 `reason`） |
| 快出图 | 用 `DeviceLocation` 算码表在当前帧里的位置，离边缘不足 1/4 帧宽（提案） |
| 方向变化 | 车头朝上时，`DeviceLocation.bearing` 与帧的 `bearing_x10` 相差超过 30° |
| 新路线 | 偏航重算后（§13.3 时序最后一步） |
| 夜间切换 | `DeviceStatus.color_scheme_now` 变化（2026-12-01 加，PROTOCOL §13.2）：`NIGHT` 填 `night = true`，`DAY` 填 false。码表配色设为「自动」时由码表按日出日落切换，手机不另算一份。收到 `AUTO`（没有这个字段的旧固件）时按 `Settings.color_scheme` 填，它也是 `AUTO` 就按白天出图 |
| 定时 | 距上一帧 20 s。ui.md 第 7 节规定已连接但当前帧 30 s 没更新就显示「沿用底图」，20 s 留出传输时间 |

「只推变化」：触发后先算新帧参数（中心、缩放、朝向、日夜、来源）。与上一帧相比中心移动不到 1/8 帧宽、朝向差不到 10°、其余都相同时，不出新帧。出完图再算一次内容摘要，和上一帧相同（瓦片没变）也不发。**定时触发不受这两条过滤**：骑行者停着不动时帧参数不变，过滤掉的话码表 30 s 后会误报「沿用底图」。协议 v1 只有整帧，没有差分帧。不加「旧帧仍有效」的轻量消息，v1 照常每 20 s 重发整帧（2026-11-30 定）。

### 7.2 状态机

两个枚举，各自只由 `MapPipeline` 写。

出图来源 `source`：`SDK` → `STATIC` → `NONE`，每次变化发 `MapProviderStatus`。

| 来源 \ 事件 | SDK 连续 3 次出图失败或超时，或虚拟屏 `onStopped` | 静态图请求失败（无网、配额用完） | 每 60 s 试一次 SDK 成功 | 网络恢复 |
|---|---|---|---|---|
| `SDK` | → `STATIC` | — | — | — |
| `STATIC` | — | → `NONE`，发 `MapProviderStatus{UNSPECIFIED}` | → `SDK` | — |
| `NONE` | — | — | → `SDK` | 试静态图，成功 → `STATIC` |

出图进度 `stage`，每次出图有一个递增的代号 `gen`：

| 阶段 \ 事件 | 触发 | 渲染完成（gen 是当前的） | 渲染失败或 3 s 超时 | 编码完成 | 传输 `Done{OK}` | 传输失败 | 前提不再满足（断开、`map_visible=false`、换模式） |
|---|---|---|---|---|---|---|---|
| `IDLE` | gen+1 → `RENDERING` | — | — | — | — | — | → `STOPPED` |
| `RENDERING` | 记下「还要再出一张」，不打断 | → `ENCODING` | 计失败，→ `IDLE` | — | — | — | gen+1 作废，→ `STOPPED` |
| `ENCODING` | 同上 | — | — | → `SENDING` | — | — | 同上 |
| `SENDING` | 新参数：gen+1，取消旧帧（`TransferCancel`），→ `RENDERING` | — | — | — | 有「还要再出」→ `RENDERING`，否则 `IDLE` | → `IDLE` | 取消传输，→ `STOPPED` |
| `STOPPED` | 无动作 | 丢弃 | 丢弃 | 丢弃 | 丢弃 | 丢弃 | 无动作 |

- 渲染、编码在别的线程，结果回来时先比对 `gen`，不是当前的直接丢（L3）。偏航重算会让 gen+1，所以旧位置的图不会在新路线之后发出。
- `STOPPED` 回到 `IDLE`：前提重新满足时。码表这时若需要图会发 `MapViewRequest`（§13.4）。
- 发送中来了新触发直接取消旧帧，因为 §13.4 规定新帧取代旧帧，旧帧发完也只会马上被换掉。
- `TransferDone{OK}` 之后码表还会回 `MapFrameStatus`（§13.4），它不改 `stage`，只按 `code` 处理：`OK` 记 `decode_ms`；`CHECKSUM` 计一次失败，下一个触发照常出；`INCOMPATIBLE` 说明码表不认这个像素格式或压缩，改用 RGB565 + 码表声明过的压缩重出一次，再失败就停在 `STOPPED` 并记日志；`CANCELLED` 无动作（被新帧取代）。
- 会话每次进 `READY`：`source` 回到 `SDK`（高德不可用时直接 `STATIC`）重新判定，然后发一次 `MapProviderStatus`（§10.1）。

### 7.3 SDK 渲染（虚拟屏）

沿用 r4-probe 的 `VdProbe` 做法，改三处：

1. **按需渲染**。probe 里虚拟屏熄屏时还在约 3.6 帧/秒地画。两个候选，都要实测哪个真能让 GL 停下（A7）：
   - 两次出图之间调 `mapView.onPause()`，出图时 `onResume()`。
   - 两次出图之间 `virtualDisplay.setSurface(null)`，出图时再设回 `ImageReader` 的 Surface。
   测量：`ImageReader` 的到帧计数（probe 已有 `f=` 计数）和 `dumpsys gfxinfo`、电量统计。
2. **等瓦片画完**。`moveCamera` 后等 `onCameraChangeFinish`，再用 `getMapScreenShot` 取图（probe 里 `vdshot` 熄屏 119/119）。连续两次取图内容相同才算稳定，最多等 3 s，超时用最后一张并计一次「可能不全」。没网时 SDK 可能画出一张稳定的空白或只有缓存瓦片的图，「内容相同」检查会把它当成功。所以没有可用网络时，除了看稳定，还要查图上单一颜色是否占绝大部分（阈值提案 95%），是就按出图失败计，让 7.2 降级。高德没网时的实际画面没测（A25）。
3. **尺寸、朝向、比例**：
   - 虚拟屏 448×448（§13.4：240×320 屏对角线 400 加平移余量）。尺寸取 `DeviceHello.display_*` 算，不写死。
   - `densityDpi` 决定高德文字的像素大小。码表屏约 143 ppi（2.8 寸、240×320），初值取 160，用 LVGL 模拟器截图看字号再调（A8）。
   - 车头朝上时相机 `bearing` 设成骑行方向，按 5° 取整，减少只差一点点的重画。高德 `CameraPosition.bearing` 的正方向待核（A9）：同一页 Javadoc 自相矛盾，字段说明写「从正北向逆时针方向计算」，构造参数说明写「从正北向顺时针方向计算」。用一张 bearing = 90 的图对照指北针确认。`bearing_x10` 按协议「顺时针自正北」填。
   - `mm_per_pixel` = `AMap.getScalePerPixel()`（米/像素）× 1000。`zoom_x100` = 相机 zoom × 100。
   - `center` = 相机中心（GCJ-02）经 `geo` 转 WGS-84（§13.4「GCJ-02 的处理」）。

### 7.4 编码（`core/frame`）

```
ARGB_8888 Bitmap
  → 降色：RGB565 小端（默认），或 INDEXED8 + 调色板（码表声明 MAP_INDEXED8 时）
  → 按 strip_rows 切条带（≥ 高度/32 向上取整，map.options 限 32 条）
  → 每条独立压缩：LZ4 block（默认）或 raw deflate（Deflater(nowrap = true)）
  → strip_sizes、CRC-32（java.util.zip.CRC32，整帧压缩数据）
  → TransferBegin{MAP_FRAME, crc32, MapFrameMeta{frame_id, source, …}}
```

- 帧的边长按码表的屏定（PROTOCOL §13.4，2026-12-01）：`core/map/FrameSize.kt` 从 `DeviceHello` 的 `display_width`、`display_height` 算，2.8 寸 448，3.5 寸 640，超过 `map_frame_max_bytes` 时按 16 递减。虚拟屏和静态图都按它出图：`createAmapRaster(ctx, deviceHello)`。640×640 RGB565 不压缩 819 KB，按 PROTOCOL §15 的估算一帧 2–8 s，是 448 的两倍左右。
- 像素格式和压缩只用码表声明过的：`INDEXED8` 要 `FEATURE_MAP_INDEXED8`；压缩优先 `FEATURE_COMPRESSION_LZ4`，没有再看 `FEATURE_COMPRESSION_DEFLATE`，都没有用 `COMPRESSION_NONE`（448×448 RGB565 不压缩约 401 KB，仍在 `map_frame_max_bytes` 内，只是慢）。
- RGB565 自己按位转换，四舍五入，不抖动：地图文字边缘抖动后在小屏上发毛（推测，A10 在屏上实看）。不用 `Bitmap.copy(RGB_565)`，它是否抖动没查到。
- INDEXED8：地图颜色少，用中位切分量化到 ≤ 256 色。码表能否硬件直用待核（T4）。
- LZ4 库：原 `org.lz4:lz4-java`（最后 1.8.1）的 GitHub 仓库已归档，不用。候选是社区接手的分支 `at.yawk.lz4:lz4-java`（1.15.0，2026-11-27 发布，Apache-2.0）或 `io.airlift:aircompressor`（2.0.3，2026-02）。两者在 Android 上能否只用纯 Java 实现运行没核（A11）。LZ4 block 格式简单，也可以在 `core/frame` 自己写编码器，和固件解码器对拍。
- 压缩率没有实测（T5）。r4-probe 的 `results/20261130-214029/shots/vd-*.png` 可直接离线测，用 `:core` 的编码器写个命令行跑一遍。
- 编码器纯 JVM，单测：条带长度之和等于总长、CRC 与解码后重算一致、解码回来像素不变（RGB565 路径）。

### 7.5 静态图降级

- 请求：`https://restapi.amap.com/v3/staticmap?location=<经度,纬度>&zoom=<1–17>&size=<边长>*<边长>&key=<webKey>`，边长同 7.4 节（2.8 寸 448，3.5 寸 640）。文档：`zoom` 必填，范围 [1,17]；`size` 默认 400×400，最大 1024×1024；经纬度最多 6 位小数；`scale=2` 返回宽高翻倍的高清图，不用。文档没写坐标系，按高德 Web 服务惯例用 GCJ-02（推测，T8 实测帧角偏差时一起看）。返回 PNG（probe 实测 `image/png`，400×400 约 25 KB）。
- 恒为正北朝上，`bearing_x10 = 0`，码表自己转；`source = AMAP_STATIC`；`zoom` 超过 17 时夹到 17，`mm_per_pixel` 按 17 级算。静态图没有夜间样式（ui.md 第 13 节）。
- 中心由 WGS-84 转 GCJ-02 后放进 URL，帧的 `center` 填原来的 WGS-84。
- 配额：高德定价页「基础服务配额说明」里，个人认证开发者非商业用途的基础 LBS 服务（含路径规划、静态地图）约 15 万次/月，自认证起一年；表头没标列名，这个数是按列序推断的；并发上限页面没写，要在控制台看（2026-11-30 读 lbs.amap.com/upgrade，新定价 2025-05-20 起执行）。按每 20 s 一帧，骑 1 小时约 180 次，个人自用够。配额用完的错误码按「请求失败」处理，进 `NONE`（A12 核错误码）。

### 7.6 MapLibre 栅格（`MAP_SOURCE_OSM_RASTER`）

码表在 OSM 模式下当前位置没有矢量包时，可以要手机出 OSM 栅格帧（MAPFORMAT Q8 的 O1，待用户定）。实现同 probe 的 `MlProbe`：`MapSnapshotter` 离屏渲染，结果进同一个编码器，`source = OSM_RASTER`。`MapSnapshotter.start` 不能重入，上一张没回来就跳过（probe 注释）。OSM 是 WGS-84，不转换。

## 8. OSM 浏览与路线规划

### 8.1 MapLibre

- `org.maplibre.gl:android-sdk:13.8.0`（2026-11-26 发布，GitHub tag `android-v13.8.0`）。Maven 元数据的 `<latest>` 是 `2026.11.2-globe` 另一条线，写 `latest.release` 会拿到它，所以固定版本。许可证 BSD-2-Clause（maplibre-native 仓库）。
- App 内浏览、选点、看路线都用 MapLibre `MapView`（Compose 里用 `AndroidView` 包）。高德模式下界面也用 MapLibre 画 OSM 底图，路线和点经 `geo` 统一成 WGS-84，界面只有一套地图组件；高德只负责算路和给码表出图。这样 `foss` 和 `full` 的界面相同。代价是高德模式下手机上看到的不是高德底图（待用户确认，U2）。
- 样式 URL 可设置。默认用 OpenFreeMap（probe 用的 `tiles.openfreemap.org/styles/liberty`，不要 Key）。国内访问速度和它的使用条款没核（A13）。界面显示 OSM 署名（ODbL）。

### 8.2 算路引擎选择

| | 高德 `calculateRideRoute` | BRouter | GraphHopper |
|---|---|---|---|
| 许可证 | 闭源 SDK，Key 个人非商用 | MIT（GitHub `abrensch/brouter`，最新 release v1.7.10，2026-07-17） | Apache-2.0（最新正式版 11.1，2026-09-29；另有 12.0-pre2 预发布） |
| 离线 | 否 | 是。按 5°×5° 的分段数据文件（`.rd5`）下载 | 可以，但图要预先构建，手机上建图慢且占内存（推测） |
| 自行车规则 | 高德自定，不能改 | 文本规则文件（profile），按 OSM 标签自定义加权，ROADMAP「OSM 模式」要的就是这个 | 自定义模型（JSON），能力相当 |
| 安卓 | 官方 | 有官方安卓 App，也能把核心 Java 库嵌进来 | 官方早年有安卓示例，现状没核 |
| 国内路网 | 好 | 取决于 OSM，国内乡村道路缺 | 同左 |

建议：高德模式用高德；OSM 模式用嵌入的 BRouter 核心库，离线算路，profile 文件随 App 带一份默认、用户可改。GraphHopper 不进 v1。BRouter 的 `.rd5` 数据由 OSM 生成（ODbL），从 brouter.de 下载的条款没核（A14）。

### 8.3 OSM 模式的导航

BRouter 只算路，不做跟随和偏航判断。`NavEngine` 的 OSM 实现自己做：

- 吸附：手机或码表位置投影到折线，取最近段，限制只能向前跳（防止在折返路段吸到对面）。
- 偏航：离折线超过 30 m 持续 5 s → `OFF_ROUTE` → 用当前位置重算（`REROUTING`），失败 → `REROUTE_FAILED`，30 s 后重试。阈值是提案。
- 转向：BRouter 输出带转向提示（voice hints），映射到 `ManeuverType`；没有提示时按折线夹角生成（> 45° 转弯，> 120° 急转，提案）。
- 产出的 `RoutePart`、`NavState` 与高德实现完全同一套，`LinkService` 不知道下面是谁。

## 9. OSM 离线地图的下载与下发

2026-12-01 改（D2）：码表直接读公开的 Mapsforge `.map`，App 不再转换，原 `:mapconv` 模块已删。格式、来源和署名见 MAPFORMAT 第 2、4 节。

- 来源：`https://download.mapsforge.org/maps/v5/asia/china/<地区>.map`，按省、直辖市、港澳切分（北京 35 MB，广东 177 MB）。离线地图页列地区，手机连 Wi-Fi 时用 WorkManager 下载到 App 私有目录的临时名下，下完核对文件头再改正式名。
- 文件头：`core/map/MapsforgeMeta.kt` 读出 `VectorPackMeta`（版本、范围、缩放区间、生成时间），不另算。版本不在 3~5 或高于 `DeviceHello.map_format_major` 就不传，提示升级固件。
- BLE 下发：`TransferBegin.sha256` 是整个文件的 SHA-256（App 下载完算一次），`compression = NONE`。`Done{OK}` 只表示收完校验通过，安装在码表后台做（MAPFORMAT 8.4），App 之后用 `ListVectorPacks` 看 `state` 从 `CHECKING` 变 `READY` 或 `DAMAGED` 才报「已装好」。
- 整省文件走 U 盘：App 提示从电脑下载同一个文件拷到码表 `/maps/`，或用系统分享 / SAF 把已下载的文件存到用户选的位置。
- 署名：离线地图页和下载说明写「地图数据 © OpenStreetMap contributors，ODbL」，链接 `openstreetmap.org/copyright`。App 不转存、不托管地图文件。

## 10. 路书、骑行记录与同步

### 10.1 GPX 导入

- 入口：系统分享（`ACTION_SEND` / `ACTION_VIEW`，MIME `application/gpx+xml` 和常见的 `application/octet-stream` 后缀判断）和 App 内文件选择（SAF）。
- 解析 `trk` 和 `rte`，坐标按 GPX 规范是 WGS-84，不转换。没有 `ele` 时不带海拔。
- 导入后两种用法，待用户定（U3）：
  - O1 手机导航：GPX 折线交给 OSM 模式的 `NavEngine`（第 8.3 节）跟随，偏航时提示但不重算（重算会改掉用户的路书），或按用户设置用 BRouter 接回原路线。
  - O2 离线路书：`TRANSFER_ROUTE_FILE` 发到码表 `/routes/`，码表自己跟随，不依赖手机。
  - 建议两个都做，默认 O1（手机连着时有偏航提示），同时发 O2 作备份。

### 10.2 FIT 下载与分享

- `ListRides` 分页拉列表，和本地已下载的按 `ride_id + sha256` 比对，只下新的。`DownloadRequest{RIDE_FIT}` 可续传（§13.8）。
- 存 App 私有目录，Room 记一行（`ride_id`、sha256、开始时间、距离、同步状态）。
- 分享：`FileProvider` + `ACTION_SEND`，MIME `application/vnd.ant.fit`（非标准，再给 `application/octet-stream` 兜底）。导出到用户目录走 SAF。
- 删除：App 里删码表上的记录发 `DeleteRide`，是破坏性操作，要确认；手机上的副本单独删。
- 码表在 U 盘模式（`STORAGE_USB_MODE`）时列表、下载、删除都回 `STORAGE_BUSY`（§13.8），`RideSync` 不重试，等 `DeviceStatus.storage` 回到 `OK` 或 `FULL` 再继续。`NO_CARD`、`UNREADABLE` 时界面提示存储故障。

### 10.3 自动同步 Strava、intervals.icu（待用户确认 U4）

触发：FIT 下载完成后，WorkManager 一次性任务（要求联网，失败指数退避）。每个平台一个同步状态：`PENDING / UPLOADING / PROCESSING / DONE / FAILED(原因)`，按 `ride_id` 记，重复上传先查状态。

| | Strava | intervals.icu |
|---|---|---|
| 认证 | OAuth 2。换令牌要 `client_secret`，Strava 更新日志和查到的资料里都没有 PKCE 免密的说法。开源 App 不能内置 secret | 个人 API Key，HTTP Basic，用户名固定 `API_KEY`、密码填 Key（论坛说法）；官方 Open API 页写同时支持 OAuth 2.0 和 API Key（细节待核 A16，以 `intervals.icu/api/v1/docs` 为准） |
| 上传 | `POST /uploads`，`data_type=fit`，异步处理，轮询上传状态 | `POST /api/v1/athlete/{id}/activities`，multipart 上传 FIT，可带 `external_id`（论坛说法，A16） |
| 注意 | API 基础地址 2027-01-04 起改为 `https://api-v3.strava.com`（Strava 更新日志 2026-06-01 条）。同一条说控制台显示应用分级（tier），「single-player」开发者可自助申请扩容；具体人数上限、频率限制没核（A17） | — |

Strava 的可行做法：O1 每个用户在 Strava 注册自己的 API 应用，把 client id 和 secret 填进 App（麻烦，但不需要服务器，和高德 Key 同一思路）；O2 社区服务器代换令牌（ROADMAP「社区服务器」，以后）。建议 v1 用 O1。

令牌和 API Key 存 Android Keystore 加密，不进备份（`android:dataExtractionRules` 排除）。

## 11. 插件消息 API（给第三方 App）

协议只定了码表侧（PROTOCOL §13.10），第三方怎么交给 App 由这里定。

- **形式**：`:plugin-api` 发布一个 AAR，里面是 AIDL 接口 `IOpenRidePlugin` 和几个 Parcelable。v1 草案已写（2026-12-01，`plugin-api/src/main/aidl`，接入说明在 `plugin-api/README.md`），App 侧的 `PluginService` 在 M7。第三方绑定 App 导出的 `PluginService`（`<intent-filter>` action `io.github.pathgao.openride.PLUGIN`）。
- **接口**（v1，带接口版本号，只增不改）：
  - `int apiVersion()`
  - `void putFields(in List<PluginField> fields)`：对应 `CustomFields`，`key`、`label`、`unit`、值、`decimals`、`ttl_s`。`key` 不合 `[a-z0-9_]{1,24}`（ext.proto）的整批拒绝，不截断。一条 `CustomFields` 最多 8 格（`ext.options`），多于 8 格拆成几条，但每条都算进码表的「每秒 2 批」（§13.10），所以每个插件实际每秒最多 16 格。
  - `int alert(in PluginAlert a)`：对应 `Alert`。返回值只是 App 侧的判断，立即返回，不等 BLE：`OK`（已排队）、`RATE_LIMITED`（App 侧限频）、`UNSUPPORTED`（码表没连上，或没声明 `FEATURE_ALERTS`）。码表的最终回复（可能也是 `RATE_LIMITED`）经监听器的 `onAlertResult(alertId, code)` 回给插件。AIDL 同步调用跑在调用方的 Binder 线程上，等一次 BLE 往返（最长 5 s 加重试，§8）会卡住对方。
  - `void dismissAlert(int alertId)`
  - `void registerListener(IOpenRidePluginListener l, int rideEventMask)`：可选，推码表连接状态、`onAlertResult` 和 `RideEvent`（配件联动事件：转向、偏航、来车、刹车、训练区间、换挡建议、记录状态，PROTOCOL §13.14）。插件用掩码声明要哪些事件（第 n 位对应 `RideEventType` 编号 n），App 只转选了的。`LiveData` 推送草案里还没有，要时在接口末尾加。
- 码表没连上或没声明 `FEATURE_CUSTOM_FIELDS` 时 `putFields` 直接丢弃，不缓存：数据格本来就靠 `ttl_s` 过期，重连后插件下一次更新自然补上。
- **身份**：`source_id` 由 App 用 `Binder.getCallingUid()` → `PackageManager.getPackagesForUid()` 取包名填，不让调用方自报。协议说 `source_id` 只是标签（§2），这里至少保证 App 转发的来源是真的。`source_id` 上限 63 字节，包名可能更长，截断会让两个包撞成同一个来源。超长时取前 54 字节加 `~` 和包名哈希的 8 位十六进制（U14），布局文件里存的也是这个值。
- **授权**：第一次绑定时 App 发通知，用户在插件页允许后才转发；记包名 + 签名证书摘要，证书变了重新问。被拒的绑定直接断。
- **限频**：App 侧先按 §13.10 的同一组数（数据格每源每秒 2 批，提醒每源每 5 s 1 条）挡一道，超的提醒直接回 `RATE_LIMITED`，不占 BLE。数值引用 PROTOCOL，不另写一份：`core` 里一个常量，注释指向 §13.10。
- **截断**：文本按 `.options` 上限截断后再发（第 3 节）。
- 第三方 App（Android 11 起）要在自己的 manifest 里加 `<queries>` 声明我们的包名或 action 才能绑定，写进 `:plugin-api` 的 README。
- 是否另加一条广播 Intent 入口（给 Tasker 这类自动化工具，不用写代码）：待用户定（U5）。广播谁都能发，来源只能靠发送方声明，安全性比绑定服务弱。

## 12. AI 教练：手机端

用户 2026-11-30 定教练是官方插件（ROADMAP「插件」）。2026-12-01 拆名（DESIGN）：码表端实时的确定性计算叫「骑行模型」（W'bal、目标功率区间、按坡度配速、换挡建议，在固件里，FIRMWARE `model`），手机端这一节叫「AI 教练」。App 只给骑行模型提供参数（FTP、CP/W'、齿比），不在手机上跑实时计算。背景见 [历史调研·ai-coach](https://github.com/PathGao/openride/blob/38c76fa/docs/research/ai-coach.md)。模型调用、提示词、对话界面以那份文档为准，本文不重复。手机端只做两件事：把数据算成教练要的指标；作为插件经第 11 节的接口把建议显示到码表。

### 12.1 数据来源

| 数据 | 来源 |
|---|---|
| 功率、心率、速度、踏频、海拔的逐秒记录 | 码表 FIT（第 10.2 节），`core/fit` 读 |
| 体重、FTP、最大心率 | 码表 `Settings`（`user_weight_g`、`user_ftp_w`、`user_max_hr_bpm`） |
| 静息心率、心率变异性（HRV，相邻心跳间隔的波动，常用来看恢复）、睡眠、体重 | Health Connect（`androidx.health.connect`），用户逐项授权 |

Health Connect 在 Android 14 起是系统组件。Android 9–13 要装单独的 Health Connect App，而且官方 FAQ 说设备要装 Google Play 服务，国行 13 及以下多数没有，基本用不了（推测）。Android 8（API 26、27）没有 Health Connect App。客户端库 `connect-client` 的 minSdk 是 24，不卡 App 的 minSdk 26。Android 14 起的国产系统是否保留这个组件没核（A18）；华为、小米的健康数据没有公开的安卓接口，读不到时教练只用 FIT 和手填数据。

### 12.2 指标

- **最大平均功率曲线**：对每次骑行，算每个时长 t（1 s 到 60 min）里最高的平均功率，取近 90 天的最大值。
- **CP 和 W'**（临界功率模型）：
  - 名词：CP（critical power，临界功率）是理论上能长时间维持而不耗尽的功率；W'（读 W prime）是高于 CP 时能额外做的有限功，单位焦耳。回答「我能以多大功率骑多久」。
  - 模型假设：在大约 2–20 分钟的力竭时长内，总功 = CP × t + W'。这是一条直线：横轴时长 t，纵轴做功 P×t，斜率是 CP，截距是 W'。所以就是线性拟合。
  - 做法：取曲线上 3、5、12、20 分钟左右的点，用最小二乘拟合直线。
  - 怎么读、不能推出什么：点必须接近真正的力竭努力，平时骑行的点只是下界，拟合出的 CP 会偏低。2 分钟以下或 30 分钟以上模型就不成立。拟合优度（R²）高也不代表点是力竭的。
- **FTP**（functional threshold power，大约能维持一小时的功率）：用户填的优先；没填时取 CP 作估计，或 20 分钟最大平均功率 × 0.95（常见经验系数，不是测量结果），界面写明是估计。
- **训练负荷**：
  - 每次骑行的 TSS（training stress score）= 时长(s) × NP × IF ÷ (FTP × 3600) × 100。NP（标准化功率）是 30 s 滚动平均功率四次方的均值再开四次方；IF = NP ÷ FTP。没有功率计时用心率版本（hrTSS），精度更低，界面标出。
  - CTL（长期负荷，体能）、ATL（短期负荷，疲劳）分别是每日 TSS 的 42 天和 7 天指数加权平均；TSB（状态）= 前一天 CTL − ATL。
  - 怎么读：TSB 为负表示近期练得比平时多。这些是经验模型，常数 42、7 是约定俗成的，不是对个人测出来的，不能当成生理测量。

### 12.3 怎么跑

- 计算在 `core/coach`，纯 JVM，用合成数据单测（给定 CP、W' 生成曲线，拟合回来误差在阈值内）。
- 每次 FIT 下载完成后增量更新，结果存 Room。
- 骑行中给码表的东西（如「按当前 W' 余量还能保持 X 分钟」）走插件接口：教练作为 App 内置的插件，用同一套 `PluginHub` 路径和同一个限频，`source_id` 填 App 自己的包名。

## 13. 手机录骑行数据（给模拟器回放）

现阶段不买 GNSS、IMU、气压计模块，用手机录真实骑行，在 PC 的 LVGL 模拟器（FIRMWARE §5.6）和 `core` 单测里回放（FIRMWARE §16 的 `fusion`、`nmea` 测试，第 17 节 W5、W8）。

### 13.1 录什么

| 数据 | 安卓来源 | 频率 |
|---|---|---|
| 卫星定位位置 | `LocationManager` 的 GPS provider（不是融合定位，回放要的是 GNSS 本身的表现） | 1 Hz |
| 原始 NMEA | `OnNmeaMessageListener` | 手机给多少录多少 |
| 加速度、陀螺、磁力 | `SensorManager`，`TYPE_ACCELEROMETER`、`TYPE_GYROSCOPE`、`TYPE_MAGNETIC_FIELD`（非校准版另录 `_UNCALIBRATED`） | 100 Hz（Android 12 起高于 200 Hz 要额外权限，这里用不到） |
| 气压 | `TYPE_PRESSURE` | 手机给多少录多少，多数 25 Hz 以下（推测） |
| 心率、速度踏频、功率 | 手机作为中心直接连传感器，录 GATT 通知原始字节 | 传感器给多少录多少 |

手机 NMEA 的句子和 LC29H 不同（多数手机没有北斗 B2a、L5 的句子或输出格式不一，推测），用来测解析器的健壮性，不当作 LC29H 的替身。

### 13.2 文件格式

格式的唯一定义在 [RECORDING.md](RECORDING.md)（2026-11-30 定，原 U15）。App 写，固件模拟器读。

- 解析器写在 `core/recording`。
- 用户打标记：录制界面一个大按钮「标记」；录制页打开时按音量键也打标记；锁屏时用前台服务通知里的「标记」按钮（锁屏音量键做不到，见 1.2）。

## 14. 坐标系

| 数据 | 坐标系 | 转换点 |
|---|---|---|
| 链路上的一切、FIT、GPX、OSM、BRouter、MapLibre、回放文件 | WGS-84 | 不转换 |
| 高德算路结果（`getCoordList`、`NaviLatLng`） | GCJ-02 | `NavEngine` 出口：GCJ→WGS |
| 高德出图相机中心 | GCJ-02 | `MapPipeline` 填 `center` 前：GCJ→WGS |
| 高德算路的起终点、静态图 `location` | GCJ-02 | 入口：WGS→GCJ |
| 外部位置注入 | WGS-84，type = 1 | SDK 内部转换（K7） |

- `core/geo` 一个对象两个函数：`wgsToGcj`（公开流传的近似公式）和 `gcjToWgs`（对前者迭代求逆，残差小于 1 cm 量级，推测）。公式本身相对真实 GCJ-02 的误差查不到，T8 实测帧角偏差时一起看。
- 中国境外不偏移：先判断是否在境内。高德 `CoordinateConverter.isAMapDataAvailable` 可用，但它在 `full` 变体里；`core/geo` 用一个粗略的境内多边形，两者不一致时以多边形为准（待核 A20）。
- 静态检查：`full` 源码中除 `geo` 外不出现 `CoordinateConverter`；`core` 外不出现偏移公式里的常量（K8）。按公开类名匹配，不按内部变量名。

## 15. 权限与隐私

| 权限 | 何时申请 | 用途 |
|---|---|---|
| `BLUETOOTH_SCAN`（`neverForLocation`）、`BLUETOOTH_CONNECT` | 添加码表时（Android 12+） | 连码表；录数据时连传感器 |
| `ACCESS_FINE_LOCATION` | 开始导航或录数据时 | 高德导航、`PhoneLocation`、录位置；Android 11 及以下扫 BLE 也要 |
| 不申请 `ACCESS_BACKGROUND_LOCATION` | — | 定位前台服务在 App 前台时启动即可 |
| `POST_NOTIFICATIONS` | 首次启动服务前（Android 13+） | 前台服务通知 |
| `FOREGROUND_SERVICE` 及 `_CONNECTED_DEVICE`、`_LOCATION`、`_DATA_SYNC` | 安装时 | 第 4.5 节 |
| `INTERNET`、`ACCESS_NETWORK_STATE` | 安装时 | 高德、瓦片、同步 |
| `WAKE_LOCK` | 安装时 | 导航中 |
| `REQUEST_COMPANION_START_FOREGROUND_SERVICES_FROM_BACKGROUND`、`REQUEST_OBSERVE_COMPANION_DEVICE_PRESENCE` | 安装时 | 后台启动 `LinkService`、设备出现回调（4.4）。后者的名字没在本轮核对，接入时对照 CDM 文档 |
| 通知读取（`BIND_NOTIFICATION_LISTENER_SERVICE`，用户在系统设置里开） | 用户打开通知转发时 | §13.11 |
| Health Connect 各数据类型的读权限 | 用户打开教练时，逐项 | 第 12 节 |
| `REQUEST_IGNORE_BATTERY_OPTIMIZATIONS` | 保活引导里用户点了才弹 | 第 5 节 |

- 首次启动先展示隐私说明，同意前不初始化高德、不联网（第 6.6 节）。
- App 本身不收集、不上传任何数据。对外连接只有：用户选的地图后端、瓦片服务器、用户开启的同步平台、用户下载 PBF 和 BRouter 数据的地址。
- 通知转发只转用户勾选的应用，默认一个都不选。
- 日志和崩溃报告留本地，用户手动导出；导出前抹掉 Key（r4-probe 的 `run-test.sh` 已经这样做）、令牌、精确坐标可选抹掉。
- 不用任何统计和崩溃上报 SDK。

## 16. 测试

| 层 | 测什么 | 怎么测 |
|---|---|---|
| `core/link` | 分片跳号、缺 START、超 `max_message`；三队列严格优先，控制消息最多等一个分片；请求超时重试一次 | JVM 单测 |
| 会话 | PROTOCOL §10.2 每格一条，含不可达格的断言 | JVM 单测，状态机写成 `step(状态, 事件) → (新状态, 动作)` 纯函数 |
| 传输 | §11.4 发送方每格；手机做接收方（FIT 下载）的 §11.5 每格；按 sha256 续传 | JVM 单测 |
| 导航 | 6.3 `NavEngine` 表每格（`PAUSED` 下每秒仍发 `NavState`）；§13.3 回应表每格；`route_id` 随机非 0；同一 `route_id` 重发折线不变；简化后转向下标正确；分段不超 257 点、16 转向、`max_message` | JVM 单测 |
| 出图 | 第 7.2 两张表每格；`MapFrameStatus` 各 `code`；定时触发不被「只推变化」过滤；编码器往返；只用码表声明的格式和压缩 | JVM 单测 |
| 边界场景 | 4.7 表每行，用 `FakeDevice` 和假的高德可用性状态驱动 | JVM 集成测试 |
| 交错（L4） | 旧渲染结果在偏航重算之后才回来，必须被丢；发送中来新帧；断开时 FIT 下载在途，重连按 sha256 续传；App 重启而链路没断（同连接再发 `Hello`）；码表在 U 盘模式时 `TransferCancel{STORAGE_BUSY}` 后恢复续传 | `kotlinx-coroutines-test` 手动推进各等待点的完成顺序 |
| 协议一致性 | 同一组消息，Kotlin 编出的字节和 nanopb 编出的字节相同，双向能解 | 共享测试向量 `proto/testdata/*.bin`，固件和 App 各自的测试都读（固件子项配合） |
| 假码表 | `FakeDevice`：消息层实现码表侧会话、传输、导航回应，跑完整的连接—导航—推帧—断开—重连 | JVM 集成测试，不经 BLE |
| 坐标 | 已知点 WGS↔GCJ 往返残差；境外不偏移 | JVM 单测 |
| 教练 | 合成曲线拟合回 CP、W'；CTL/ATL 与手算一致 | JVM 单测 |
| 导航语音 | ADPCM 往返信噪比；每种 MTU 下每条 `VoiceClip` 一个分片；合成 → 编码 → 分片 → 假码表重组 → 解码；新播报取代旧播报的两种完成顺序；合成中断开 | JVM 单测（`VoiceCodecTest`、`VoiceRelayTest`） |
| 录数据 | `core/recording` 写出再读回字段不变；`meta.json` 锚点与各文件 `t_ns` 跨度一致；BLE 地址只出现哈希 | JVM 单测；真机骑一段（M1） |
| 虚拟屏出图 | 熄屏 10 分钟按时出图、按需渲染下到帧数接近 0 | 模拟器 instrumented 测试，沿用 r4-probe 的 `run-test.sh` 思路 |
| 真机 | 熄屏骑行 1 小时：出图、BLE、导航不断；耗电、发热 | 手工，机型至少 Pixel 或类原生、小米 HyperOS、OPPO ColorOS、vivo OriginOS、荣耀 MagicOS 各一台（A21 借机） |
| 开发板联调 | App 连已运行对应固件的开发板，测 MTU、2M PHY 吞吐（T1、T2）、推帧 | 手工，板子到手后第一件事（PROTOCOL §15） |

静态检查（单独一个 Gradle 任务，和行为测试分开）：`.options` 生成的常量是否最新；Key 和令牌形状的字符串不在仓库里；第 14 节的坐标转换只在一处；插件限频常量只在一处。

## 17. 构建与 CI

- Gradle Wrapper 8.11.1，AGP 8.7.3，Kotlin 2.2.10，JDK 17，compileSdk 35：r4-probe 在本机用这组版本构建通过，本机工具在 `D:\Code_Projects\openride\.toolchain\`（被 `.gitignore` 排除，worktree 里没有）。Compose 用 Kotlin 2.x 自带的 Compose 编译器插件，Compose BOM 取接入时的稳定版。全部版本写进 `gradle/libs.versions.toml`，不用 `latest.*`。
- protobuf：`com.google.protobuf` Gradle 插件（Gradle Plugin Portal 当前 0.10.1），`java { option "lite" }` + `kotlin { option "lite" }`，源目录指向仓库根的 `proto/`。运行时 `protobuf-javalite` / `protobuf-kotlin-lite` 用稳定版，不用 RC（Maven Central 2026-11-30：最新稳定 4.36.2，元数据的 `<latest>` 是 4.37.0-RC3，选版本时跳过 RC）。Kotlin lite 生成 2026-12-01 已跑通（PROTOCOL §7）。
- 本地构建：JDK 17，Android SDK 装 platform 35；`android/local.properties` 写 `sdk.dir=…`，或设环境变量 `ANDROID_HOME`。本机先 `. /d/Code_Projects/openride/.toolchain/env.sh`。不带高德 Key 也能构建。
  ```
  cd android
  ./gradlew assembleDebug testDebugUnitTest lint checkConventions
  ```
  APK 在 `app/build/outputs/apk/{full,foss}/debug/`。`full` 只带 ARM 的高德 `.so`，x86_64 模拟器上装 `foss`：`adb install -r app/build/outputs/apk/foss/debug/app-foss-debug.apk`。
- 没有开发板时：debug 包「码表设置」页点「连接演示码表」（内存里的 `FakeDevice`），可以改各项设置、配对演示传感器，点「试听导航语音」后页面显示演示码表收到的片段（编码、时长、字节数）。release 包没有这个入口。
- App 截图（`android/screenshots/`，design/app.md 引用）：x86_64 模拟器（Android 14）装 foss debug 包。debug 包的 `ui/DebugStart` 读 intent 参数，按正常事件把界面摆到某页某状态（只在 debug 生效），例如 `adb shell am start -n io.github.pathgao.openride/.MainActivity --es demo 1 --es tab routes --es plan ready`；参数有 `tab`、`page`、`demo`、`plan`、`sync`、`pairing`、`maps`、`phone`、`plugins`、`layout`，取值见该文件。深浅色用 `adb shell cmd uimode night yes|no` 切，每张前 `am force-stop` 清掉进程内状态、`run-as io.github.pathgao.openride rm -f files/layout-draft.json` 清掉落盘的布局草稿，`adb exec-out screencap -p > android/screenshots/<编号>-<页面>-<light|dark>.png`。改了主题或页面版式时重拍。
- 改了 `proto/` 后：Kotlin 代码构建时自动生成；固件侧的 nanopb 代码跑 `firmware/tools/gen_proto.sh` 重新生成并一起提交。
- Key：`local.properties` 的 `amap.key`、`amap.webKey`，同 r4-probe。签名：调试用固定的本地 keystore（高德 Key 绑 SHA1），`.gitignore` 已排除 `*.keystore`，r4-probe 的 `debug.keystore` 没进仓库（`git ls-files` 已核）；发布签名的 keystore 和密码放 CI secret。
- 变体：`full` / `foss` × `debug` / `release`。`foss` 的依赖里不能出现 `com.amap`，CI 用依赖树检查。
- GitHub Actions（`.github/workflows/android.yml`），每个 PR 和推 main 都跑，不设路径过滤（它是 main 的必需检查，被过滤跳过的必需检查不会报告结果，GOVERNANCE E1）：
  1. `./gradlew :core:test`
  2. `./gradlew assembleFullDebug assembleFossDebug testFullDebugUnitTest lintFullDebug`（不带 Key）
  3. 静态检查任务（第 16 节）
  4. 固件侧 nanopb 生成代码和 `proto/` 一致：`firmware.yml` 的 `proto` 任务，同样是必需检查，防止只改一端
- 发版：打 `android-v*` tag 触发，出 `full` 和 `foss` 两个 release APK 挂到 GitHub Release。`docs/RELEASE.md` 记步骤和 secret 名字，第一次发版前写。

## 18. 待核与待定

### 待核

| 编号 | 内容 | 怎么核 |
|---|---|---|
| A1 | 高德骑行导航接受外部位置（即 PROTOCOL T7） | 6.5 节的模拟器实验 |
| A2 | 真机熄屏出图：国产系统是否关虚拟屏、杀 GL、Doze 断网 | 第 16 节真机矩阵 |
| A3 | 各厂商保活设置的入口和组件名 | 真机 |
| A4 | 高德 11.x 离线地图下载是否要单独开通 | 高德工单或控制台 |
| A5 | 已核（2026-11-30）：`AMapNavi.setApiKey(Context, String)` 存在。剩下要试的是改 Key 后是否必须重启进程 | 试 |
| A6 | 高德 logo 在转发到码表的图上的条款要求 | 高德服务条款、问高德 |
| A7 | 按需渲染：`onPause/onResume` 还是 `setSurface(null)` 能让 GL 停下 | r4-probe 加一组 |
| A8 | 虚拟屏 `densityDpi` 取多少，码表上字号合适 | LVGL 模拟器截图，真屏到后再看 |
| A9 | 高德相机 `bearing` 的方向（Javadoc 字段和构造参数说法相反） | 出一张 bearing = 90 的图 |
| A10 | RGB565 不抖动在屏上的观感 | 真屏 |
| A11 | LZ4：`at.yawk.lz4:lz4-java`、aircompressor 在 Android 上的纯 Java 路径能否用，或自己写编码器 | 接入时在模拟器跑编码器单测 |
| A12 | 静态图配额用完、Key 无效时的返回 | 高德 Web 服务错误码表 |
| A13 | OpenFreeMap 的国内访问速度和条款 | 实测、读条款 |
| A14 | BRouter `.rd5` 数据下载条款，嵌入核心库的方式 | 读 brouter 仓库 |
| A15 | PBF 解析可用的 Apache 兼容库 | 查许可证 |
| A16 | intervals.icu 的 Basic 认证和上传接口（目前只有论坛说法） | 读 `intervals.icu/api/v1/docs` 的 Swagger |
| A17 | Strava 各 tier 的授权人数上限、频率限制、是否支持 PKCE | 读 developers.strava.com，注册一个应用看控制台 |
| A18 | Health Connect 在 Android 14 起的国产系统上是否还在 | 真机 |
| A19 | 传感器时间戳是否都是 `elapsedRealtimeNanos` 时基 | 录一段看 |
| A20 | 境内判断用多边形还是高德接口 | 两者在边境点上对比 |
| A21 | 真机测试机从哪来 | 用户 |
| A22 | 手机在后台、没有 `location` 前台服务类型时，高德实时导航加外部位置注入能否运行（4.5 节 O2） | 模拟器：App 退后台后由码表侧消息发起导航 |
| A23 | 安卓上「加密完成 / 失败」从绑定广播和 CCCD 写入结果合成（4.3）是否可靠；已绑定设备重连时 CCCD 写入失败的具体错误码 | 开发板联调：删一端绑定后重连 |
| A24 | 被「强制停止」后 CDM presence 回调、`autoConnect` 是否还能把 App 拉起 | 真机，各厂商 |
| A25 | 没网时高德 SDK 在虚拟屏上画出什么（空白、缓存、网格），7.3 的单色检测是否够用 | 模拟器断网跑 r4-probe |
| A26 | 已核名字（2026-12-01，javap）：`onGetNavigationText(int, String)`、`setUseInnerVoice(boolean, boolean)`。剩下：两个参数的含义、骑行导航是否给播报文字、关了内置语音后是否真不出声（6.7） | 模拟导航实测 |
| A27 | 国产系统默认 TTS 引擎：中文、离线、`synthesizeToFile` 能否用 | 真机（A21） |
| T5、T8、T9、T13、T14、T15 | 见 PROTOCOL §16 | — |

### 待用户决定

「卡住」列是不定就不能开工的实现步骤（1.1）。

| 编号 | 问题 | 建议 | 卡住 |
|---|---|---|---|
| U1 | 是否分 `full`（含高德）和 `foss`（纯 OSM）两个变体 | 分。`foss` 可上 F-Droid，也不需要 Key | M0 |
| U2 | 高德模式下手机界面的地图也用 MapLibre（OSM）画，只有算路和码表出图用高德 | 是。界面只维护一套地图组件 | M6 |
| U3 | GPX 路书：手机跟随、发到码表离线跟随，还是两个都做 | 两个都做，默认手机跟随并同时发码表 | M7 |
| U4 | Strava 用户自己注册 API 应用并填 client id/secret；intervals.icu 用个人 API Key | 是。不建服务器 | M7 |
| U5 | 插件除绑定服务外，是否加广播 Intent 入口（给 Tasker） | 先不加，有人要再加 | M7 |
| U6 | 包名 `io.github.pathgao.openride`（与 proto 的 `java_package` 前缀一致）。影响高德 Key 绑定，定了不宜再改 | 用它 | M0 |
| U7 | 教练读 Health Connect 的哪些数据 | 静息心率、HRV、睡眠、体重，全部可选 | M7 |
| U8 | 路线海拔从哪来（高德不带时） | 先不做，等 T13 | — |
| U9 | 安卓 App 的界面设计（DESIGN.md 只有码表界面） | 另开一轮，和用户定。M0–M5 先用最简界面 | M7 前 |
| U10 | App 在导航中被系统杀、重启后要不要自动恢复导航 | 不自动恢复。弹通知「导航已中断，点此恢复」，点了用存下的终点重新算路；码表这期间自行跟随。理由：自动恢复要后台带 `location` 类型启动，Android 14 起做不到（4.5） | M4 |
| U11 | 实现顺序按 1.1，录数据（M1）排在链路之前 | 是。固件的融合与解析算法现在就要真实数据，且录数据不依赖开发板 | M1 |
| U12 | 手机在后台时码表发起导航：O1 发通知让用户点一下再开始；O2 不定位，只靠码表位置注入 | O1。O2 要先过 A22，不确定能跑 | M4 |
| U13 | 高德 Key 在 App 设置里由用户填（运行时 `setApiKey`），还是只能编译时写入 | 运行时填。否则用我们发布的 APK 的人没法用高德 | M4 |
| U16 | IMA ADPCM 一个片段最长约 3 s（24 KB 上限），长的导航播报会被截断。码表只声明 ADPCM 时才会碰到 | 码表优先声明 Opus（PROTOCOL 已推荐），ADPCM 只作备用，24 KB 不改；T14 测出 Opus 在 SF32 上太慢时再议 | — |
| U17 | 光边规则的设置项：中区数据色（不显示 / 心率区间 / 功率区间 / 目标功率）、只在提醒时亮、心率和功率各区间颜色可改。区间颜色只能从光边调色板里选 | 用它。调色板是 LED 校过的高饱和色，任意取色在灯上会偏 | — |
| U14 | 包名超过 63 字节时 `source_id` 取「前 54 字节 + `~` + 8 位哈希」。码表布局里存这个值，定了就是契约 | 用它，并写进 PROTOCOL §13.10 | M7 |

已定（2026-11-30）：U15 回放文件格式单独成文，见 [RECORDING.md](RECORDING.md)。

### 与其他文档的出入

2026-11-30 跨文档核对后：

| 位置 | 结论 |
|---|---|
| PROTOCOL §13.6、ARCHITECTURE | 已改：链路上是 WGS-84，转不转 GCJ-02 由 App 按 SDK 接口定（K7）。T7 实测后定 |
| PROTOCOL §14「手机熄屏」行 | 已改：写明只有虚拟屏和 MapLibre 熄屏能出图 |
| MAPFORMAT 第 4 节 | 已改：下发前比对 `DeviceHello.map_format_major`（D2 后不再转换） |
| ARCHITECTURE | 已重写（SF32LB52、ePicasso 任意角度旋转） |
| r4-probe | 前台服务类型 `dataSync` 只适合实验，App 用 `connectedDevice \| location`（4.5 节）。probe 是实验代码，不改 |
| ui.md 3.1 / 13.2、device.proto `Settings` | 已改（2026-11-30）：`Settings` 加了 `color_scheme`、`auto_lap_m`、`start_prompt`。2026-12-01 用户定加「码表当前配色」，`DeviceStatus.color_scheme_now`，7.1 已按它出日夜图 |
| ui.md 第 7 节、PROTOCOL §13.4 | 已定（2026-11-30）：不加「旧帧仍有效」消息，v1 手机静止时也每 20 s 重发整帧（7.1） |
| PROTOCOL §13.10 | 已改：被杀或冻结才停止转发 |
| PROTOCOL、FIRMWARE、ui.md 的「拔卡」 | 已改：焊死的 SD NAND，`STORAGE_NO_CARD` 只表示识别不到存储。App 文案按「存储故障」写 |
| ROADMAP「插件」 | 已加教练 |

## 19. 手机码表模式

用户 2026-12-01 要求：没有码表时临时用手机当码表。界面和状态见 design/app.md F9，状态机 `core/ride/PhoneRide`（已写，带测试）。下面是还没做的真实现：

| 部分 | 做法 |
|---|---|
| 服务 | 一个前台服务 `PhoneRideService`，类型 `location \| connectedDevice`，从可见的界面里点「开始记录」启动（4.5：`location` 类型只能在有可见界面时启动）。通知常驻「骑行中 · 距离 · 用时」，带暂停和打开按钮。状态机只在服务里改，界面经 StateFlow 读 |
| 定位 | `LocationManager` GPS provider，正常 1 s 一次，省电模式 3 s。连续 10 s 没有定位发 `Gnss(NONE)`，精度差于 30 m 发 `Gnss(WEAK)`。没有定位时距离和速度不累计（不插值），时间照走 |
| 传感器 | 手机直接作为 BLE 中心连心率（0x180D）、功率（0x1818）、速度踏频（0x1816）。复用 `record/BleSensorRecorder` 的扫描和订阅，加解析（和固件 `core` 的传感器解析同一份规范）。断开 5 s 发 `SensorLost`，`autoConnect` 重连上发 `SensorBack`。手机一般没有 ANT+，界面写明 |
| 记录与保存 | 每秒一行先追加写进私有目录的日志（崩溃也不丢），结束时由日志生成 FIT（`core/fit` 写，字段和码表 FIRMWARE 第 9 节的 FIT 一致）和 CSV，进 Room 的骑行表，`source = PHONE`。保存失败（空间不够）停在 `SAVE_FAILED`，日志保留 |
| 被杀后恢复 | 服务 `START_STICKY`；重启时读到没结束的日志，发 `Restored(paused)`，从日志末尾接着记。中间缺的时段不补 |
| 导航与语音 | 沿用 `NavEngine` 的路线；转向播报走 `VoiceRelay`，没有码表时由手机 TTS 直接播（6.7 已有这条路） |
| 码表连上 | `LinkService` 会话进 `READY` 时发 `DeviceAvailable`，界面提示切回；切回 = 结束并保存手机这段，码表从此接着记。不自动切换 |
| 耗电 | 亮屏是最大头：记录中、没开省电时 `keepScreenOn`；省电模式不常亮、不画地图页、定位降到 3 s。电量 ≤ 20% 发 `Battery`，界面建议省电 |

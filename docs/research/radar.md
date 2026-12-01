# 来车预警（雷达尾灯与高德）调研

调研日期 2026-12-01。起因：用户骑行时高德的来车预警帮了大忙，希望码表做长距离来车预警。对应 ROADMAP 第 13 项（震动扩展件里的「尾灯雷达来车预警」）和 DESIGN.md 的光边、扬声器。前提：码表第一版主控 SF32LB52 只有 BLE 5.3，没有 ANT+，原先给 nRF52840 预留的焊盘已取消。本文不改其他文档。

核实状态：

- **A**：读到官方文档、厂商手册或开源源码原文。
- **B**：二手来源（评测、论坛、搜索摘要）。
- **C**：没找到公开资料。
- **D**：本文推导或工程判断，实现前要验证。

## 结论

1. **雷达尾灯对第三方码表的通用接口是 ANT+ Bike Radar（雷达）设备规范，不是蓝牙。** Garmin、Wahoo、Bryton、迈金、迹驰、Coospo、Trek 的雷达都广播 ANT+ 雷达规范，Wahoo、Karoo、迹驰等第三方码表都是走 ANT+ 接的（B）。蓝牙这边没有行业标准：Garmin 的蓝牙雷达服务是私有的，官方文档只给申请通过的厂商（A）。
2. **openride 只用 BLE 也能接 Garmin Varia。** Garmin 雷达服务 `6a4e3200-667b-11e3-949a-0800200c9a66` 下的 V1 数据流（特征 `6a4e3203`）已被社区解出：每辆车 3 字节（编号、距离米、一个标志字节），至少在 RearVue 820 上不加密、不用配对（A，开源文档与源码）。RTL515、RVR315 上有多个开源项目在用（A）。820 的新数据流 V2（`6a4e3204`，带横向位置、车长车宽）要 LE 安全连接绑定加一段握手，社区已解出但只在合成数据上测过（B）。
3. **国产雷达的蓝牙雷达协议没有公开资料。** pycycling 的源码注释说 Bryton Gardia R300、迈金 L508 「应该」也用 Garmin 同一个服务，但作者只测了 Garmin RVR315（A 为注释原文，内容本身未验证）。要买一个迈金或迹驰用手机 nRF Connect 扫一下才能定。
4. **要接所有雷达就得有 ANT+。** 做法是加一颗 Nordic nRF52/53/54L 当 ANT 协处理器（走 UART，约 4~5 个引脚，自带或共用 2.4 GHz 天线）。成本大头不是芯片，是 ANT 协议栈授权：商用每份 0.08 美元，**每半年最低 800 美元**，且协议栈是闭源二进制、不许修改（A，Garmin ANT 授权页）。对小批量开源项目这是一笔固定开销。
5. **「长距离」的天花板在 200 m 左右。** 主流 24 GHz 雷达标称 140 m（Garmin RTL515，A）；Garmin RearVue 820 改用约 60 GHz 频段，标称 175 m，DC Rainmaker 实测最远 225 m（B）；Trek CarBack 用 77 GHz，标称 240 m，评测没能复现（B）；Bryton R300L 标称 190 m，评测实测约 140 m（B）。**ANT+ 雷达规范本身把距离上限卡在约 196 m**（6 位 × 3.125 m，B），Garmin 自家 BLE V1 是 1 字节米数（最大 255 m），V2 是 13 位 × 0.1 m（约 409 m）。没找到稳定实测 250 m 以上的骑行雷达（C）。
6. **高德的来车预警和雷达是两回事。** 高德 2024-04 发布的「骑行安全预警」基于北斗定位和路段学习，盲区来车提醒**需要对方也在用高德导航**（A，发布稿原文）。也就是说它是众包位置，不是传感器：对方不开高德就看不见，但能看到弯道后面、雷达照不到的车。
7. **高德导航 SDK 不向第三方 App 暴露这类预警。** Android 导航 SDK 的 `AMapNaviListener` 回调里没有任何来车、骑行安全相关的事件（A，官方 Javadoc）。高德把两轮车的「鹰眼守护」、超视距预警给的是小牛、九号、雅迪、哈啰这类商务合作方（B，新闻稿），没有公开接入文档。openride 的 App 拿不到高德的预警事件去转发（C/D，见第四节的变通路线）。
8. **建议**（第五节展开）：第一版 BLE 只接 Garmin V1 数据流，再实测国产雷达；不恢复 nRF52840 焊盘，但留 UART 扩展触点给以后的 ANT 子板；呈现上用屏幕侧边雷达条 + 光边左右肩 + 扬声器，照搬 Garmin 的「绿 / 琥珀 / 红」三级语义；高德预警走手机自己的语音，不与雷达合并。

## 一、市面雷达尾灯

国内价格：淘宝、京东要登录，本机 ego-browser 不可用（命令不存在），没查到人民币零售价。表里给海外标价，查到人民币的单独写。

| # | 型号 | 雷达频段 | 标称距离 | 跟踪车辆数 | 续航（官方） | 价格 | 灯 / 摄像头 | 对外协议 | 第三方码表 | 核实 | 来源 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| R1 | Garmin Varia RTL515/516 | 24 GHz（官方规格「24 GHz @ 13.6 dBm nominal」） | 140 m，波束 40° | 最多 8 辆 | 灯常亮 6 h，日闪 16 h | £169.99；美国常见 $149~199 | 灯 | ANT+ 雷达 + ANT+ 灯；BLE 雷达（私有服务） | ANT+：Wahoo、Karoo 等均支持 | 频段、距离、车辆数 A；价格 B | [Garmin 规格页](https://www8.garmin.com/manuals/webhelp/GUID-C41F445D-457F-447D-88C8-FE286BF157E9/EN-GB/GUID-FBD11322-E81F-477A-8A12-28BF12FAC26F.html)，[Garmin 手册 雷达检测](https://www8.garmin.com/manuals/webhelp/variavision/EN-US/GUID-37D2122D-200E-465F-A476-090B7C90F92F.html)，[the5krunner 规格](https://the5krunner.com/specs/garmin/varia-radar/) |
| R2 | Garmin Varia RVR315 | 同 RTL515 系列（推测 24 GHz） | 140 m，40° | 未写 | 7 h | £129.99 | 无灯，纯雷达 | ANT+ 雷达；BLE 雷达 | ANT+ | B；频段 D | [the5krunner 规格](https://the5krunner.com/specs/garmin/varia-radar/) |
| R3 | Garmin Varia RCT715 | 未查到官方值 | 140 m，40° | 未写 | 录 1080p 时 4~6 h | £299.99 / $399.99 | 灯 + 1080p 摄像头（雷达触发录像） | ANT+ 雷达和灯；BLE 雷达和摄像头控制 | ANT+ | B | [the5krunner 规格](https://the5krunner.com/specs/garmin/varia-radar/)，[BikeRadar 评测](https://www.bikeradar.com/reviews/accessories/lights/back-light/garmin-varia-rct715-radar-camera-rear-light-review) |
| R4 | Garmin Varia RearVue 820（2026-02 发布） | 约 57~69 GHz（DC Rainmaker 引 FCC 资料） | 标称 175 m（DCR 写 170 m），波束 60°；DCR 实测多次 190 m+，最远 224.96 m | 未写；能分车道 | 常亮 10 h，日闪 24 h，仅雷达 30 h | $299.99 / £259.99 / €299.99；日本 46,800 日元（2026-09） | 灯（100 lm） | ANT+ 雷达 + ANT+ 灯（开放）；BLE 安全连接（私有）。车道位置、车型大小只走安全 BLE，只给 Edge x40/x50 | Wahoo ROAM 3、Karoo 3 走 ANT+，只有基础功能；Garmin 称第三方拿不到高级数据 | B | [DC Rainmaker 评测](https://www.dcrainmaker.com/2026/02/garmi-varia-rearvue-radar-820-in-depth-review.html)，[Cyclingnews](https://www.cyclingnews.com/cycling-tech-components/garmin-varia-rearvue-820-review/)，[日本发售价](https://k-tai.watch.impress.co.jp/docs/news/2143786.html) |
| R5 | Bryton Gardia R300L | 未查到 | 标称 190 m；Cycling Weekly 测约 140 m；Halfords 写 150 m | 未写 | 日闪 17 h，仅雷达 24 h | 未查到 | 灯 | ANT+ 雷达 + 灯；BLE（手机 App 当显示） | ANT+，DCR 在 Garmin Edge 上配通 | B | [Cycling Weekly 评测](https://cyclingweekly.com/reviews/lights-reflectives/bryton-gardia-r300l-rear-light-and-radar-review)，[DCR 2022](https://dcrainmaker.com/2022/07/bryton-guardia-r300-magene-l508-cycling-radar-units.html) |
| R6 | 迈金 Magene L508 | 未查到（官方只写「毫米波」） | 140 m，波束 40°；相对速度 10~120 km/h | 未写 | 未核实 | 国内上市价 600 元（DCR 2022 引）；英国 £99~125 | 灯 | ANT+ 雷达；BLE | 支持 Garmin、Wahoo、Bryton、迈金码表；评测在 Wahoo BOLT 2 上配通 | B；国内价 B（2022 年数据） | [DCR 2022](https://dcrainmaker.com/2022/07/bryton-guardia-r300-magene-l508-cycling-radar-units.html)，[Cycling Weekly](https://www.cyclingweekly.com/reviews/lights-reflectives/magene-l508-radar-tail-light-review-detection-for-the-masses)，[迈金官网](https://magene.com/tail-lights/55-l508-radar-tail-light.html) |
| R7 | 迈金 L515 等新型号 | — | — | — | — | — | — | — | — | C：没搜到 L508 之后的迈金雷达新型号 | — |
| R8 | 迹驰 iGPSPORT SR30 | 未查到（「毫米波」） | 140~150 m | 最多 8 辆（手册原文） | 25 h | $109.99~119.99；£119.90；€152~155 | 灯（65 lm） | ANT+；BLE | Garmin 等走 ANT+；迹驰自家 BiNavi 另有 SR Mini | 车辆数 A（英文手册）；其余 B。road.cc 评测认为雷达不稳定 | [SR30 英文手册 PDF](https://www.kckcyklosport.cz/ImgGalery/Img1/files/39372_SR30_EN_man.pdf)，[road.cc 评测](https://road.cc/content/review/igpsport-sr30-smart-radar-taillight-314105) |
| R9 | 行者 XOSS、顽鹿 Onelap | — | — | — | — | — | — | — | — | C：只找到行者不带雷达的刹车感应尾灯，没找到两家的雷达产品 | [XOSS XR01](https://xoss.co/es/products/xoss-xr01-smart-bike-taillight-brake-sensing) |
| R10 | Coospo TR70 | 未查到 | 140 m，40°；相对速度 6~128 km/h | 未写 | 闪 30 h、仅雷达 40 h（官方表）；评测日闪约 19.5 h | 未查到 | 灯 | ANT+；BLE | Coospo、Garmin、Wahoo、Bryton、迹驰 | B | [road.cc](https://road.cc/review_v2/coospo-tr70-smart-radar-tail-light)，[Coospo 选购指南](https://www.coospo.com/blogs/knowledge/a-guide-to-cycling-safety-choosing-the-right-radar-tail-light-for-you) |
| R11 | 雷夫曼 Ravemen NT201（2025-03） | 未查到 | 未能辨认（原文乱码）；另一处写 140 m、40° | 未写 | 23 h（1400 mAh） | 未查到 | 灯（80 lm） | 未写 | 称可连 Garmin、Wahoo、Bryton | B | [美骑网 2025-03-24](http://www.biketo.com/news/54254.html) |
| R12 | Wahoo TRACKR RADAR（2025） | 未查到 | 150 m，波束 35° | 未写 | 未核实 | $249 | 灯 | ANT+ 雷达（第三方码表必须支持 ANT+ Radar）；BLE 最多 3 路，用于 Wahoo 码表和 App | ANT+ | B | [DCR 2025](https://dcrainmaker.com/2025/04/wahoo-trackr-radar-cycling-details.html)，[Wahoo FAQ（搜索摘要）](https://support.wahoofitness.com/hc/en-us/articles/26243298964754-TRACKR-RADAR-Information-and-FAQ) |
| R13 | Trek CarBack | 77 GHz（road.cc：4 发 3 收） | 标称 240 m；评测未能复现 | 标称 7 辆 | 评测 7~11 h | $199.99 / £169.99 | 灯（90 lm） | ANT+；BLE | Wahoo BOLT 3 实测可用 | B | [Cyclingnews 评测](https://www.cyclingnews.com/reviews/trek-carback-radar-review)，[road.cc 发布](https://road.cc/content/tech-news/trek-sets-sights-garmin-carback-bike-radar-307923) |
| R14 | BBB Signal Radar、Sigma Reco 80/81 Link、Lezyne Radar Pro 300 | 未查 | BBB 标称 190 m | — | — | — | 灯 | 未查 | 未查 | B（只读到标题） | [bike-magazin BBB](https://www.bike-magazin.de/en/bicycle-light/bbb-cycling-signal-radar-new-radar-rear-light-with-a-range-of-190-metres/) |
| R15 | Cycliq Fly6 | 无雷达 | — | — | — | — | 灯 + 摄像头，只录像不检测 | 自家 App | — | D（印象，未查本轮资料） | — |
| R16 | Velo AI Copilot（摄像头方案） | 无雷达，摄像头 + AI 识别车辆 | 未公开 | 区分跟随、接近、超车 | 约 5 h | $399 | 灯 + 摄像头 | 第一代不连码表 | 无 | B | [Raspberry Pi 新闻](https://www.raspberrypi.com/news/velo-ai-smart-bike-light/)，[GCN](https://www.globalcyclingnetwork.com/tech/news/new-velo-ai-copilot-bike-light-uses-ai-to-keep-cyclists-safe) |

刷新率：没有一家公开雷达数据的刷新率（C）。Garmin BLE V1 数据流静止时心跳约 7 Hz（A，bike-radar-docs）。

## 二、协议细节

### 2.1 ANT+ Bike Radar 设备规范

| 项 | 内容 | 核实 | 来源 |
|---|---|---|---|
| 设备类型 | 40 | B（第三方 C# 库源码） | [AntPlus 库文档](https://stephenhidem.github.io/AntPlus/html/0e424769-d4c6-4a98-9384-a810421ad5e1.htm) |
| 数据页 | 第 48 页 = 目标 1~4，第 49 页 = 目标 5~8，共 8 辆 | B | 同上；与 Garmin「最多 8 辆」一致 |
| 每辆车字段 | 威胁等级 2 位、所在侧 2 位、距离 6 位、接近速度 4 位 | B（论坛解码） | [Garmin 论坛](https://forums.garmin.com/developer/connect-iq/f/discussion/342756/antplus-radartarget---speed-question) |
| 距离 | 6 位 × 3.125 m → 上限约 196.9 m。DCR 证实「ANT+ 规范距离上限 196 m」，820 因此在旧码表上出过 bug | B | [DCR 820 评测](https://www.dcrainmaker.com/2026/02/garmi-varia-rearvue-radar-820-in-depth-review.html) |
| 速度 | 4 位 × 3.04 m/s（约 11 km/h 一档），是接近速度，不是对方车速 | B（用户日志） | [Garmin 论坛](https://forums.garmin.com/developer/connect-iq/f/discussion/342756/antplus-radartarget---speed-question) |
| 威胁等级 | 0 无威胁、1 有车接近、2 快速接近 | A（Connect IQ API） | [Toybox.AntPlus](https://developer.garmin.com/connect-iq/api-docs/Toybox/AntPlus.html) |
| 所在侧 | 0 无、1 右、2 左 | A | 同上 |
| 规范版本 | 2.1（2022-11 前后发布）。早年只给 ANT+ 付费会员，现在的获取条件没查到 | B | [ANT 技术公告](https://thisisant.developer.garmin.com/pages/developer/resources/tech-bulletin/ant-radar-profile-version-2.1-available-important-update/critical_bytes/index.html)（403，只看到标题） |

规范原文 PDF 没读到。上表是从 Connect IQ 的 `RadarTarget`（距离 m、速度 m/s、威胁、侧）和论坛解码拼出来的。

### 2.2 Garmin Varia 的 BLE 雷达服务

官方：Garmin「Radar Data BLE Program」，填公司信息申请，协议不公开（A，[官方页](https://developer.garmin.com/radar-data-ble/overview/)）。论坛多人反映只回大厂（B）。

社区逆向：

| 项 | 内容 | 核实 | 来源 |
|---|---|---|---|
| 雷达服务 | `6a4e3200-667b-11e3-949a-0800200c9a66` | A | [bike-radar-docs PROTOCOL.md](https://github.com/partymola/bike-radar-docs)（GPLv3，解码器 Apache-2.0），[RTL515 论坛帖](https://forums.garmin.com/developer/connect-iq/f/discussion/240452/bluetooth-profile-for-garmin-varia-rtl515/1225303) |
| V1 数据流 | 特征 `6a4e3203-667b-11e3-949a-0800200c9a66`，NOTIFY | A | 同上；[pycycling rear_view_radar.py](https://github.com/zacharyedwardbull/pycycling/blob/master/pycycling/rear_view_radar.py) |
| V1 格式 | 1 字节序号 + 每辆车 3 字节：编号（低 7 位是跟踪号，最高位表示在场）、距离（uint8，米）、第三字节。每包最多 6 辆。只有序号的 1 字节包是心跳 | A | bike-radar-docs；[harbour-tacho variaconnectivity.cpp](https://github.com/Wunderfitz/harbour-tacho/blob/master/src/variaconnectivity.cpp)（GPL-3.0） |
| V1 第三字节 | 老资料（RTL515、pycycling、tacho）当作接近速度 km/h；820 上只出现 0 和 1，bike-radar-docs 认为不是速度，含义未解 | A（两种说法都有源码或文档原文），哪个对要实测 | 同上 |
| V1 是否要配对 | 820：不加密，订阅即出数据，不用配对。RTL515/RVR315：文档没说，tacho 在 Linux 上直接读 | 820 A；其他型号 D | bike-radar-docs |
| V2 数据流 | 特征 `6a4e3204`：2 字节头 + 每辆车 9 字节（编号、类别、纵向距离 13 位 × 0.1 m、横向偏移 11 位 × 0.1 m、车长、车宽各 × 0.25 m、横向速度、纵向速度各 × 0.5 m/s） | B：只在合成数据上测过 | bike-radar-docs，[rale/radarble](https://github.com/rale/radarble)（无许可证，不能抄代码） |
| V2 前提 | LE 安全连接绑定（820 拒绝老式配对）+ 「先读电量、开电量通知，再在 AMV 服务 `6a4e2800` 上握手」。订阅了 3203 会把雷达锁在 V1 | B | [Garmin 论坛 820 帖](https://forums.garmin.com/developer/connect-iq/f/discussion/431074/garmin-varia-rearvue-820-radar-development/2026183) |
| 其他服务 | 控制 `6a4e2f00`（灯模式写 `6a4e2f11`）、电池 `180F` | A | bike-radar-docs |
| 已有实现 | Python：pycycling（测 RVR315）；Linux/Sailfish：harbour-tacho（RTL515）；Python + Kotlin：bike-radar-docs（820）；Karoo 扩展 kxradar 只改报警音，读的是 Karoo 自己的雷达数据；ESP32 项目没找到 | A / C | 同上，[kxradar](https://github.com/itxsvv/kxradar) |

许可：bike-radar-docs 的解码器是 Apache-2.0，可以参考；harbour-tacho 是 GPL；radarble 没有许可证。openride 自己按格式描述重写即可（D）。

### 2.3 国产雷达的 BLE

| 型号 | BLE 雷达协议 | 核实 |
|---|---|---|
| Bryton R300L、迈金 L508 | pycycling 注释列为「预计支持」Garmin 服务，未实测 | A（注释原文）/ 内容未验证 |
| 迹驰 SR30、Coospo TR70、雷夫曼 NT201、Trek CarBack、Wahoo TRACKR | 没找到公开说明。评测都说第三方码表走 ANT+ | C |

验证办法（D）：买一个迈金 L508 或迹驰 SR30，用手机 nRF Connect 扫 GATT 表，看有没有 `6a4e3200`。没有的话抓它和自家 App 的通信。

### 2.4 openride 只用 BLE 能接哪些

| 雷达 | 能接？ | 依据 |
|---|---|---|
| Garmin RTL515/516、RVR315、RCT715 | 大概率能，V1（距离 + 车辆编号） | 多个开源项目在用，D（没在这几款上验证配对要求） |
| Garmin RearVue 820 | V1 能（A）；V2 的车道和车型要绑定 + 握手，社区解码未在真车上验证，Garmin 可能用固件堵掉 | A / B |
| 迈金、Bryton | 待实测 | C |
| 其他国产、Trek、Wahoo | 只能指望 ANT+ | C |

### 2.5 加 ANT+ 要什么

| 方案 | 做法 | 引脚 | 成本 | 核实 |
|---|---|---|---|---|
| H1 Nordic 协处理器 | nRF52832/52833/52840 或 nRF5340、nRF54L 跑 ANT 协议栈（nRF5 SDK 的 SoftDevice，或 nRF Connect SDK 的 ANT），通过 UART 和 SF32 通信 | UART 2 根 + 复位 + 唤醒/中断约 4~5 个；量产烧录另需 SWD 测试点 | 芯片 + 晶振 + 天线匹配；**授权：每份 0.08 美元，每半年最低 800 美元**，即使只卖几台也要交；半年报告一次；协议栈闭源、不许修改；评估授权不能商用 | 授权 A；芯片支持 A；引脚 D；芯片价没查 |
| H2 自带 ANT 的芯片 | Garmin 授权页说 nRF24AP2、TI CC257x 这类内嵌 ANT 的芯片不用授权 | 同上 | 这两颗是否还在产没查 | A（授权说法）/ C（供货） |
| H3 不加 | 只接 BLE | 0 | 0 | — |

另外 ANT+ 和 BLE 共用 2.4 GHz，协处理器要么单独一根天线，要么和 SF32 分时共用，后者要射频开关和时序配合（D）。

来源：[Garmin ANT 授权](https://developer.garmin.com/ant-program/licensing/)，[ANT for nRF Connect SDK](https://developer.garmin.com/ant-program/nrf-connect-sdk/)。

## 三、「长距离」能到多远

| 技术 | 距离 | 限制 | 核实 |
|---|---|---|---|
| 24 GHz 雷达 | 标称 140~150 m 是主流（Garmin、迈金、迹驰、Coospo） | 国内外 24 GHz 可用带宽窄（约 250 MHz ISM），距离分辨率粗；功率受无线电规则限制 | 距离 A/B；带宽 D |
| 60 GHz 雷达 | Garmin 820 标称 175 m，实测最远约 225 m | 带宽大、天线小，同样尺寸下增益高；Garmin 换代的同时距离 +35 m | B |
| 77 GHz 雷达 | Trek CarBack 标称 240 m，未被评测复现；评测说视场窄，转弯、上坡时会丢车 | 汽车雷达频段，芯片成熟（TI 资料说某些地区法规要求 60 或 77 GHz） | B |
| 所有骑行雷达共有 | 靠相对速度检测，和你同速的车、远离的车看不到；相对速度下限约 6~10 km/h | 原理限制 | A（Garmin 手册：10~160 km/h） |
| 协议上限 | ANT+ 雷达规范约 196 m；Garmin BLE V1 最大 255 m；V2 约 409 m | 即使雷达看得更远，走 ANT+ 的码表也显示不出来 | B / A |
| 摄像头视觉 | Velo AI Copilot 能分类车辆和行为，没公开距离；续航约 5 h | 夜间、逆光、雨雾差；算力和功耗高 | B |
| 众包位置（高德） | 不受视距限制，弯道后面也行 | 对方必须也在用高德导航 | A（发布稿） |

结论（D）：200 m 以上没有可靠的骑行雷达。车速 60 km/h、骑行 25 km/h 时，接近速度约 10 m/s，140 m 已经有 14 秒，196 m 约 20 秒。长距离的价值主要在高速公路旁和山路，而在弯道、坡顶这些雷达看不到的地方，众包方案比雷达更有用。

## 四、高德骑行安全预警

| 项 | 内容 | 核实 | 来源 |
|---|---|---|---|
| 发布 | 2024-04-18 | A | [南方+ 原文](https://m.mp.oeeee.com/a/BAAFRD000020240418936686.html) |
| 机制 | 原文：「通过对相应路段特征与交通模式的深度学习」，结合北斗定位实时检测 | A | 同上 |
| 范围 | 「前方弯道视野范围外即将驶来的」车，以及「从后方接近、准备超车的车辆」；按车速和大货车等车型给不同警报；路线规划时标出超车、弯道会车高发路段 | A | 同上，[快科技](https://news.mydrivers.com/1/975/975245.htm) |
| 前提 | 原文括注：「需对方正同样使用高德地图导航」 | A | 同上 |
| 后续 | 摩托车「鹰眼守护」覆盖 21 类风险，含后方快速来车；两轮车「骑行大脑」；2026 年与哈啰、海思、开源鸿蒙做共享两轮车机内置「高德 RTOS 版」导航；小牛、九号、雅迪是合作方 | B（新闻稿） | [凤凰网](https://tech.ifeng.com/c/8wemNLhlPBz)，[扬子晚报](https://www.yzwb.net/news/ch/202509/t20250929_270670.html) |
| 第三方能否拿到 | Android 导航 SDK `AMapNaviListener` 的回调只有算路、诱导、车道、电子眼、服务区等，没有来车或骑行安全事件 | A | [AMapNaviListener Javadoc](https://a.amap.com/lbs/static/unzip/Android_Navi_Doc/com/amap/api/navi/AMapNaviListener.html) |
| | AIoT 智能眼镜 Agent SDK 的 `addNaviDataListener` 也只有诱导类数据，没有预警 | A | [Agent SDK 文档](https://lbs.amap.com/api/aiot-sdk/guide/agent/ios-agent-sdk) |
| | 鸿蒙导航 SDK 的「骑行电动车」算路是收费接口，要走商务工单 | A（搜索摘要引官方文档） | [鸿蒙 NEXT 导航 SDK](https://lbs.amap.com/api/harmonyosnext-navi-sdk/guide/route-plan/electric-route-plan) |

openride App 转发到码表的路线：

| # | 路线 | 可行性 | 核实 |
|---|---|---|---|
| G1 | openride App 用高德导航 SDK 自己导航，从 SDK 拿预警 | 拿不到，SDK 没这个事件 | A |
| G2 | 用户同时开着高德 App 骑行导航，openride 用 `NotificationListenerService`（ANDROID.md 已有通知转发）读高德的通知 | 要看高德预警时会不会发系统通知。没资料，要实测；就算有，文本格式随版本变 | D |
| G3 | 高德 App 的语音通过蓝牙从码表扬声器播出 | DESIGN.md 已列为待验证（功耗） | D |
| G4 | 走高德开放平台两轮车商务合作 | 目前只见整车厂，个人开源项目不现实 | B |

## 五、给 openride 的建议

### 5.1 第一版接哪些雷达（D）

1. **BLE 接 Garmin V1 数据流**（服务 `6a4e3200`，特征 `6a4e3203`）：按车辆编号跟踪，取距离；第三字节先当未知，用相邻两帧距离差自己算接近速度。不做 V2：要安全绑定加私有握手，Garmin 明说不给第三方，固件一更新就可能失效。
2. **买一个迈金 L508 或迹驰 SR30 实测**（约几百元）：如果它们兼容 Garmin 服务，第一版就覆盖了国内最便宜的那档；不兼容就记进 roadmap 的 Not Do 或待定。
3. 雷达占一个 BLE 中心连接。FIRMWARE.md 按「手机 1 + 传感器 3~4」设计，雷达算进传感器，W4 验证时把雷达也加进去。

### 5.2 要不要为 ANT+ 恢复预留（D）

不恢复 nRF52840 焊盘。理由：授权每半年最低 800 美元，和销量无关；协议栈闭源，和开源固件的方向冲突；BLE 能接 Garmin 这个最大的雷达品牌。

折中：主板上留一组 UART + 电源 + 1 个 GPIO 的测试触点（不放射频件），以后需要 ANT+ 时做一块独立子板（Nordic 芯片 + 自带天线），不改主板。这件事要用户定（Q1）。

### 5.3 码表上怎么呈现

Garmin 的做法（A，[Garmin 手册](https://www8.garmin.com/manuals/webhelp/variavision/EN-US/GUID-37D2122D-200E-465F-A476-090B7C90F92F.html)，[DCR 820](https://www.dcrainmaker.com/2026/02/garmi-varia-rearvue-radar-820-in-depth-review.html)）：屏幕侧边一条竖条，车是一个点，越近越往上；条的颜色绿 = 后方无车，琥珀 = 有车接近，红 = 快速接近；820 上大货车、大巴一律红。来车时响提示音，车辆走后响一声「清空」音。

建议（D）：

| 通道 | 做法 |
|---|---|
| 屏幕 | 侧边一条竖条（放哪侧要定，Q2；国内靠右行驶，超车从左边过，放左侧方向和空间一致），每辆车一个点，按距离定位置，按威胁上色。地图页和数据页都显示 |
| 光边 | 有车时左右两区（左肩、右肩）同时亮琥珀或红，节奏和转向的「两短闪」区分开，例如稳定慢呼吸 = 接近，快闪 = 快速接近。DESIGN 要求不只靠颜色（色弱），所以靠节奏区分等级。三区里不占中区，中区继续显示数据色 |
| 扬声器 | 第一辆车进入时一声，等级升到「快速接近」时再一声，全部离开时一声「清空」。不每辆车都响，避免连续车流时一直叫 |
| 优先级 | DESIGN 现有顺序是「转向 > 换挡建议 > 数据色」，雷达没排进去。建议「快速接近 > 转向 > 接近 > 换挡建议 > 数据色」，要用户定（Q3） |

### 5.4 和高德预警怎么合并（D）

两者不合并，各走各的通道。雷达是本机传感器，延迟低、只看正后方 140~200 m；高德是众包，能看到弯道和视距外，但只认用高德的车。两边没有共同的车辆编号，硬合并会把同一辆车报两次或者漏报。

做法：码表的雷达走上面 5.3 的通道；高德预警继续从手机（或耳机）出声。G2 实测如果高德有通知，再把它当一条普通通知转发到码表屏幕，不进雷达条，不抢光边。

## 待用户决定

| # | 问题 | 建议 |
|---|---|---|
| Q1 | 主板是否留 UART 扩展触点给将来的 ANT+ 子板 | 留触点，不放芯片 |
| Q2 | 雷达条放屏幕哪一侧 | 左侧（超车方向）。Garmin 放哪侧本文没核实 |
| Q3 | 光边优先级里雷达排在哪 | 快速接近 > 转向 > 接近 > 换挡建议 > 数据色 |
| Q4 | 买哪款国产雷达做 BLE 兼容实测 | 迈金 L508（国内最常见、价格低） |

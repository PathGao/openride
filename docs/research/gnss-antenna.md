# GNSS 天线选型：屏幕上方 10 mm 窄边（方案 O1）

调研日期 2026-12-01。规格书存放在 `D:\Code_Projects\openride\hardware\datasheets\gnss\antenna\`（均已检查文件头为 `%PDF`）。

核实状态的含义：

- **已核实（规格书）**：数字从下载到本地的厂商规格书读出。
- **已核实（嘉立创）**：价格和库存来自嘉立创元件库接口，查询日 2026-12-01，美元价。
- **转述**：只看到搜索摘要或代理商页面，没打开厂商原文。
- **未核实**：查不到，或数字在规格书的图里，文字提取不出来。

## 1. 先定约束

| 编号 | 约束 | 依据 | 核实状态 |
|---|---|---|---|
| C1 | 要收的频段是 1164–1189 MHz 和 1559–1606 MHz。LC29H(AA) 的北斗第二频点是 B2a（1176.45 MHz），不是 1207 MHz（B2b/E5b）。天线不用覆盖 1207 MHz | LC29H 规格书：BDS B1I, B2a；Galileo E1, E5a。硬件设计手册表 9 推荐频段 1164–1189 & 1559–1606 MHz | 已核实（规格书） |
| C2 | LC29H(AA) 射频前端内置 LNA（低噪声放大器）和双工滤波器。无源天线离模块不到 1 m 时推荐直接用无源天线，馈线损耗超过 1 dB 才换有源 | 《LC29H Series Hardware Design》V1.3 第 2 章框图、5.1.2 节 | 已核实（规格书） |
| C3 | 移远对天线的推荐：RHCP（右旋圆极化）、轴比 < 3 dB、无源增益 > 0 dBi、VSWR < 2。脚注说这组指标是按 RTK 高精度定位写的 | 同上，表 9 及脚注 22 | 已核实（规格书） |
| C4 | 能放下的区域约 10 mm × 45 mm，天线净空（各层不铺铜的区域）也要算在里面。PCB 宽约 50 mm | 用户方案 O1、DESIGN.md | 用户给定 |

C3 和 C4 冲突。能放进 10 mm 的双频天线只有片式天线，片式天线全是线极化。线极化天线收圆极化卫星信号，理论上固定损失约 3 dB。所以 O1 下天线达不到移远的推荐指标，只能靠实测确认 C/N0（载噪比）够不够。码表不做 RTK，这个缺口能不能接受要看第 5 节的实测。

## 2. 各类天线能不能放进 10 mm

| 类型 | 结论 | 原因 | 核实状态 |
|---|---|---|---|
| 小尺寸双频陶瓷贴片 | 放不下 | 找到的最小双频 L1+L5 贴片是 18×18 mm：移远 YFGC041WWAM（25×25 或 18×18×2 mm，页面写效率最高 39.2%，未给轴比和增益）、蝙蝠无线 BWL1L5CNX 系列（立创有规格书）。Taoglas 最小的是 GVLB208（20×20×8 mm）。没找到 12×12 或 15×15 的双频贴片 | 转述（厂商产品页和搜索摘要） |
| 双频片式天线（chip antenna） | 能放下 | 见第 3 节 | 已核实（规格书） |
| FPC 软板天线 | 放不下 | 移远 YFGA006AA（L1/L2/L5/E6）是 74.5×24.5 mm | 转述（移远产品页） |
| LDS 天线（激光在塑料外壳上直接做走线） | 不建议 | 要开模定制，样品阶段不现实。没有找到现成的 L1+L5 LDS 型号 | 未核实 |
| 有源一体天线 | 放不下 | Taoglas AGGBLA.125.A 名字像片式，实际是 25×25×2.8 mm 的带 LNA 小板 | 已核实（规格书） |

## 3. 候选片式天线

所有候选都是线极化、无源，都要在板子边缘安装，都要 π 形匹配网络（三个元件，两电容一电感或类似组合，用来把天线调到 50 Ω）。规格书里的效率和增益都是在比我们大的参考地上测的（80×40 或 90×40 mm），我们的板子宽约 50 mm，实际会更差。

| 型号 | 尺寸 (mm) | 净空 (mm) | L5 / B2a（1176 MHz） | L1 / B1I（1575 / 1561 MHz） | 参考地 | 嘉立创 | 规格书 | 核实状态 |
|---|---|---|---|---|---|---|---|---|
| Taoglas GGBLA.125.A（陶瓷环形天线） | 10×3.2×1.5 | 15×9.8，各层不铺铜 | 效率 75%，峰值增益 3.95 dBi | 效率 83%，峰值增益 3.53 dBi | 80×40 | C3284812，扩展库，$7.73，库存 0 | `GGBLA.125.A_datasheet.pdf`（[官网](https://www.taoglas.com/datasheets/GGBLA.125.A.pdf)） | 已核实（规格书）。表格文字提取有错位，介绍段写的是“效率 60–80%、峰值增益 2.6–3.6 dBi”，下单前对照 PDF 第 5 页 |
| Kyocera AVX 9002137 | 1.0×0.55×0.4（0402） | 在图里，未提取 | 平均效率 72% | 平均效率 75%（另有 80×40 板上 GNSS 调法，峰值增益 2.0 dBi） | 90×40 | C28347681，扩展库，$1.88，库存 141 | `KyoceraAVX_9002137_datasheet.pdf`（[官网](https://datasheets.kyocera-avx.com/9002137.pdf)） | 效率已核实（规格书）。净空未核实 |
| 移远 YCGS010AA | 5×3×0.5 | 在图里，未提取 | 效率 49.5%，峰值增益 1.3 dBi | L1 效率 70.5%，2.0 dBi。B1I 71.8%，2.1 dBi | 80×40 | C27361569，扩展库，$1.34，库存 0 | `Quectel_YCGS010AA_datasheet_V3.0.pdf`（[官网](https://www.quectel.com/content/uploads/2026/03/Quectel_GNSS_Antenna_YCGS010AA_Datasheet_V3.0.pdf)） | 已核实（规格书）。规格书给了默认匹配值 |
| Abracon AANI-CH-0243 | 5.0×3.0×0.5 | 14.8×9.7 | 峰值增益在 1.7–2.3 dBic 之间（分频段） | 同左 | 未知 | 嘉立创查不到 | 未下载（官网返回 403） | 转述（搜索摘要）。尺寸与 YCGS010AA 相同，可能是同一颗陶瓷，未核实 |
| TE L000670-01 | 14.0×10.75×1.0 | 在图里 | 效率 56%，峰值增益 1.2 dBi | 效率 66%，峰值增益 2.7 dBi | 90×41 | C34982051，$3.56，库存 30 | 未存（只读过代理商副本，TE 官网下载失败） | 转述（代理商副本）。本体宽 10.75 mm，放不进 10 mm 窄边，排除 |
| Ignion NN02-201（ONE mXTEND，激励地平面辐射） | 7×3×1 | 未知 | 代理商写 GNSS L1/L5 效率 65%，没分频段 | 同左 | 未知 | C5126724，$0.50，库存 0 | 未下载 | 转述（Mouser 页面）。要按板子定制匹配网络，Ignion 提供免费设计服务 |

已排除：Ignion NN03-310（嘉立创标注停产），Ignion NN03-320（只收 L1），Taoglas AGGBLA.125.A（25×25 mm）。

### 地平面变小的影响

Taoglas GGBLA.125.A 规格书第 10 节专门测了地平面变小：天线所在边从 80 mm 缩到 20 mm（另一边固定 40 mm），以及另一边从 40 缩到 30 mm，匹配网络不变。我们的板子是“天线所在边约 50 mm”，正好落在它测试的范围里。这几页的数据在曲线图里，文字提取不出来，本机也没有 PDF 渲染工具，所以**没读到具体降多少**（未核实）。画板前要人工看规格书第 30–35 页。TE 规格书第 3 页也有“效率随地长变化”的曲线，同样未读出。

规律层面：L5 波长约 255 mm，板子越小，L5 比 L1 掉得越多。上表里每颗天线的 L5 都比 L1 差，小板上这个差距只会更大。

## 4. LNA：要不要外加

先不加。理由：

1. LC29H(AA) 内置 LNA（C2）。
2. 天线到模块只有几厘米 50 Ω 走线，损耗远小于 1 dB，正好是移远推荐用无源天线的情况。
3. 外加 LNA 只能补走线和匹配网络的损耗，补不回天线本身效率低和线极化的损失。

如果实测 C/N0 不够，应该先换天线或加宽窄边（见第 6 节），而不是加 LNA。外加 LNA 必须同时覆盖 L1 和 L5，并且按移远要求 SAW 滤波器放在 LNA 前面。本次没有选具体型号。

## 5. 同类码表的天线做法

| 产品 | 查到的情况 | 核实状态 |
|---|---|---|
| Garmin Edge 540 / 840 | 只确认是多频 GNSS，没找到拆机照片或天线描述 | 未找到 |
| Garmin Edge 130 / 530 | iFixit 有 530 主板更换指南，没讲天线；论坛有人报告 GPS 天线触点问题，未解决 | 未找到 |
| Wahoo ELEMNT BOLT | 没找到拆机资料 | 未找到 |
| 行者、迈金、iGPSPORT | 中文搜索没有拆机结果 | 未找到 |
| 参考：Garmin vívoactive 1 手表 | 拆机文章写天线是 TE 的件，装在 PCB 伸出的三根针上 | 转述（hackaday.io） |

DESIGN.md 里“Garmin 小码表同类做法”这句话目前没有拆机资料支持，建议改成“待核实”或删掉。FCC 公开的内部照片可能有，但这次没找到 Edge 540 对应的 FCC ID。

## 6. 推荐

前三名，都按“放在 10 mm 窄边长边的正中、贴板边”布置。

| 排名 | 型号 | 为什么 | 主要风险 |
|---|---|---|---|
| 1 | **Taoglas GGBLA.125.A** | 规格书里效率最高（L5 75%，L1 83%）。净空 15×9.8 mm，正好放进 10 mm 窄边。规格书有小地平面和板角安装的测试章节，有小板数据可查 | 单价最高（$7.73），嘉立创当天无货，要从 Taoglas 代理或立创补货 |
| 2 | **Kyocera AVX 9002137** | 效率与 GGBLA 接近（L5 72%，L1 75%）。嘉立创有现货 141 颗，$1.88。0402 封装，几乎不占地方 | 净空尺寸没提取出来。这么小的天线主要靠地平面辐射，对板子尺寸和匹配网络更敏感 |
| 3 | **移远 YCGS010AA** | 和 LC29H 同一家，规格书直接给了匹配值，$1.34 | L5 效率只有 49.5%，比前两名低约 1.5 dB。嘉立创库存 0 |

**BLE 天线**：不建议放在 GNSS 这条窄边上。环形天线要放在边的正中，15 mm 净空占掉窄边中间三分之一，两侧剩下的地方不够给 2.4 GHz 天线再留净空。建议放在板子下边的一个角，或者侧边靠下的位置。两根天线隔开整块板子，也符合 PROTOTYPE.md 第 262 行“放板子两端”的要求。BOM 里已有的备选陶瓷天线 Rainsun AN2051-245 本次没有复查净空。

**退路**：如果实测 L5 不够，把窄边加宽到约 20 mm，换 18×18 mm 双频贴片（如移远 YFGC041WWAM）。贴片是圆极化，能拿回线极化的那 3 dB，代价是机身变长约 10 mm。

## 7. 需要实测的项

| 编号 | 测什么 | 怎么判断 |
|---|---|---|
| T1 | 在最终外壳里，每颗星的 L1 和 L5 C/N0 | 与 GVLB258.A 或评估板附带的有源天线并排同时记录。L5 平均 C/N0 差多少 dB，决定 O1 能不能用 |
| T2 | 装上屏幕、电池、外壳以后量天线回波损耗，重调 π 形匹配 | 一个匹配网络要同时照顾 1176 和 1575 MHz，两个频段之间要取舍。用矢量网络分析仪（VNA）量，两个频段 VSWR 都 < 2 为目标 |
| T3 | 屏幕金属框离天线多近会把天线调偏 | 窄边只有 10 mm，屏幕边缘正好贴着 15×9.8 净空的边界。比较屏幕装上前后的谐振点 |
| T4 | 屏幕开和关时的 L5 C/N0 | 已列在 PROTOTYPE.md 第 259 行，天线离屏 FPC 更近以后更要测 |
| T5 | BLE 发射时的 GNSS C/N0 | BLE 放在板子另一端后，发射开和关对比 |
| T6 | GGBLA.125.A 规格书第 10 节的小地平面曲线 | 人工看图，读出 50 mm 边长时 L1 和 L5 效率各降多少，再定排名 |
| T7 | 前两名的实物对比 | v0.2 形态板做两版窄边，分别贴 GGBLA.125.A 和 9002137，按 T1 方法对比 |

## 8. 来源

- LC29H 频段：`D:\Code_Projects\openride\hardware\datasheets\gnss\LC29H_specification.pdf`
- LC29H 天线要求：`Quectel_LC29H_Hardware_Design_V1.3.pdf`（[移远论坛](https://forums.quectel.com/uploads/short-url/u7fE3GaEAynRmZ3J7ihhjXrwxTF.pdf)）
- [Taoglas GGBLA.125.A](https://www.taoglas.com/datasheets/GGBLA.125.A.pdf)，[Taoglas AGGBLA.125.A](https://www.taoglas.com/datasheets/AGGBLA.125.A.pdf)
- [Kyocera AVX 9002137](https://datasheets.kyocera-avx.com/9002137.pdf)
- [移远 YCGS010AA](https://www.quectel.com/content/uploads/2026/03/Quectel_GNSS_Antenna_YCGS010AA_Datasheet_V3.0.pdf)，[移远 YFGC041WWAM](https://www.quectel.com/product/yfgc041wwam-gnss-adhesive-mount-ceramic-patch-passive-embedded-antenna/)，[移远 YFGA006AA](https://www.quectel.com/product/yfga006aa-gnss-fpc-antenna/)
- [TE L000670（Farnell 副本）](https://www.farnell.com/datasheets/4155951.pdf)
- [Abracon AANI-CH-0243 产品页](https://abracon.com/product-lineup/rf-antennas/antennas/multi-band-l1-l2-l5-l6-gnss-ceramic-chip-antenna-for-precision-positioning)（访问被拒，只有搜索摘要）
- [Ignion NN02-201（Mouser）](https://www.mouser.in/new/ignion/ignion-one-mxtend-antenna/)
- [vívoactive 1 拆机](https://hackaday.io/page/12737)

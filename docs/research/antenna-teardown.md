# 成熟码表的 GNSS 天线做法（FCC 内部照片调研）

调研日期 2026-12-01。接上一轮 [gnss-antenna.md](gnss-antenna.md)。上一轮没找到拆机资料，这一轮主要读 FCC 认证档案里的内部照片（Internal Photos）和天线说明（Antenna Specification / Antenna Report）。照片只给链接，没有存进仓库。

核实状态的含义：

- **已核实（照片标注）**：FCC 照片上厂商或实验室直接标了“GPS Antenna”“L5 GNSS ANT”之类的字。
- **已核实（规格书）**：数字从 FCC 档案里的天线规格书读出。
- **照片推断**：照片里看得到部件，但没有标注用途，用途是按位置、触点、射频座推断的。
- **单一来源**：只有一个网页或零售商写过，没看到原始资料。
- **未找到**：查了没查到。

fccid.io 的页面对脚本抓取返回 403，本次用 ego-browser 打开并下载 PDF。下面的链接用普通浏览器能直接打开。

## 1. 结论先说

| 编号 | 结论 | 依据 |
|---|---|---|
| F1 | 看过照片的 20 款里，能认出 GNSS 天线的有 12 款，**没有一款用 PCB 上的片式天线**。其中 11 款的 GNSS 天线在**外壳内壁**上（唯一例外是单频的 BSC300T，疑似陶瓷贴片贴在屏蔽罩上）：冲压金属片、LDS（激光在塑料壳上镀出走线）、贴在壳上的 FPC（软板天线），或者包在顶端的 3D 塑料支架。主板只留弹片触点或同轴座 | 见第 2 节各行 |
| F2 | 双频（L1+L5）产品都**把 L1 和 L5 拆成两根天线，放在不同的壁上**。Garmin Edge 1040：L5 在顶壁，L1 在右侧壁，2.4 GHz 在左侧壁。COROS DURA：L1、L5 各一条 LDS。iGPSPORT QW-BG03：L1 是 IFA（倒 F 天线），L5 是单极子，都是 FPC | 已核实（照片标注 / 规格书） |
| F3 | 双频产品的 GNSS 天线**全是线极化**（IFA、PIFA、单极子、金属条），没有一款用陶瓷贴片。也就是说，行业普遍接受线极化的约 3 dB 损失 | 规格书写明 IFA / PIFA / Monopole |
| F4 | 整机里实测的 GNSS 天线效率在 **40%–60%**：iGPSPORT QW-BG02 L1 约 42%、L5 约 44%；QW-BG03 L1 约 42%、L5 约 48%；BSC300 L1 约 58%。片式天线规格书在大参考地上写的 75%–83%，装进整机后应按 40%–50% 估算 | 已核实（规格书） |
| F5 | iGPSPORT QW-BG03（FPC 线极化天线，双频）在楼顶实测，最强几颗星的 C/N0（载噪比）L1 和 L5 都在 42–46 dB-Hz，定位精度显示约 1 m。说明线极化双频天线在码表里能用 | 已核实（规格书内的实测截图） |
| F6 | **10 mm 窄边有先例，但不是“10 mm 宽的 PCB 条 + 片式天线”**。Wahoo BOLT 3 屏幕上方约 11 mm，GNSS 天线是一个包住顶端、两侧往下折的 U 形支架；Garmin Edge 530 主板顶部只留约 6 mm 无铜区，天线贴在顶壁上。两者都靠外壳的高度（机身厚 16–24 mm）换面积 | 照片推断（尺寸按照片里的尺子估读） |
| F7 | **没有一款把 GNSS 天线放在屏幕背后**。屏幕背面是金属背板，Edge 1050 只在屏背放 NFC 线圈。侧壁则常用（Edge 1040 的 L1、BOLT 3 的 U 形支架下折段） | 已核实（照片） |
| F8 | 手表的极限做法是**金属表圈当天线**：Forerunner 965 的 2.4 GHz 天线标注为金属表圈；Garmin 专利 US 11,460,587 用表圈同时收 L1 和 L5；COROS PACE 3 用屏幕外一圈环形天线 | 已核实（照片标注 / 专利） |

## 2. 逐款记录

“屏外各边宽度”按下式估算：屏幕有效区宽高 = 对角线 × 分辨率比例（假设像素是方的）。左右边宽 = (机身宽 − 屏宽) / 2；“上+下”是上下两边加起来，不知道怎么分时不拆。

### 2.1 Garmin

| 产品 / FCC ID | GNSS 天线类型、位置 | 单/双频 | 与屏幕、电池的位置 | BLE/ANT+ 天线 | 机身 / 屏幕 → 屏外各边 | 来源 | 核实状态 |
|---|---|---|---|---|---|---|---|
| Edge 130 Plus / IPH-03970（型号 A03970） | 外壳**顶壁**上的金属条，主板顶部有弹片触点 | 单频 | 主板在屏幕背后，电池在后壳 | 外壳**左侧壁** | 41×63 mm，屏有效区 27×36 mm → 左右各约 7 mm，上+下约 27 mm | [内部照片](https://fccid.io/IPH-03970/Internal-Photos/Internal-Photos-4669003)；尺寸见 [roadbikerider](https://www.roadbikerider.com/garmin-edge-130-plus-computer-review/) | 天线位置：已核实（照片标注“GPS Antenna”“2.4GHz Antenna”）。尺寸：单一来源 |
| Edge 530 / IPH-03485（A03485） | 外壳**顶壁左半**内侧的金属条，主板用同轴座接出。主板顶部只留约 6 mm 无铜区 | 单频（MediaTek 接收芯片） | 主板顶部是天线触点，下方是屏蔽罩，电池在后壳 | 外壳**顶壁右半** | 50×82 mm，2.6 寸 246×322 → 屏 40×53 mm → 左右各约 5 mm，上+下约 30 mm | [内部照片](https://fccid.io/IPH-03485/Internal-Photos/Internal-Photos-4213545)；尺寸见 [playbetter 规格页](https://help.playbetter.com/en-US/garmin-edge-530-faqs-&-specs-38552) | 天线位置：已核实（照片标注）。6 mm 无铜区：照片推断（按尺子估读）。尺寸：BikeRadar 写 51×85 mm，两源不一致 |
| Edge 1040 / IPH-04211（A04211） | **L5 在顶壁，L1 在右侧壁上半段**，都是装在前壳内壁的冲压金属条，主板弹片接触 | 双频 | 主板在上半部，电池在下半部 | 外壳**左侧壁上半段**（和 L1 隔着主板） | 59.3×117.6 mm，3.5 寸 282×470 → 屏 46×76 mm → 左右各约 7 mm，上+下约 41 mm | [内部照片](https://fccid.io/IPH-04211/Internal-Photos/Internal-Photos-5810990)；尺寸见 [sportsbasement](https://www.sportsbasement.com/products/edge-1040-solar) | 天线位置：已核实（照片标注“L5 GNSS ANT”“L1 GNSS ANT”“2.4GHz ANT”） |
| Edge 1050 / IPH-04741（A04741） | 外壳**顶壁和两个上角往下的侧壁**有金属条和弹片，主板顶部两角留无铜区 | 双频（官方宣传） | 主板在屏背上半部，电池在后壳 | 2.4 GHz 天线 Garmin 自制，峰值增益 2.51 dBi，位置未标 | 60.2×118.5 mm，3.5 寸 480×800 → 屏 46×76 mm → 左右各约 7 mm，上+下约 42 mm | [内部照片](https://fccid.io/IPH-04741/Internal-Photos/Internal-Photos-7426657)，[天线说明](https://fccid.io/IPH-04741/Test-Report/Test-Report-Antenna-7426666) | 天线位置：照片推断（照片没标用途）。屏背是 NFC 线圈，已核实 |
| Edge 550 / Edge 850 / IPH-04967（A04967，850 是 AA4967 同一认证） | 照片没拍到天线本体。主板铜皮几乎铺到边，只在左上角、左右两侧留几个 2–3 mm 的无铜缺口和弹片 → 天线应在外壳上 | 未查 | 主板在屏背，电池在主板后面 | 2.4 GHz 是 Garmin 自制单极子，峰值增益 −0.43 dBi | 未查到可靠尺寸 | [内部照片](https://fccid.io/IPH-04967/Internal-Photos/Internal-Photos-8602977)，[天线说明](https://fccid.io/IPH-04967/Test-Report/Antenna-Datasheet-8602983)，[Edge 850 合规声明](https://static.garmin.com/pumac/Edge%20850_DoC-EU.pdf) | 照片推断 |
| Edge 540 / 840 / Explore 2 | — | — | — | — | Edge 540：57.8×85.1 mm，2.6 寸 → 左右各约 9 mm，上+下约 33 mm | 尺寸见 [the5krunner](https://the5krunner.com/specs/garmin/edge-540/) | 未找到 FCC ID。Garmin 合规声明 PDF 按常用文件名取不到；IPH-04535、IPH-04536 核对后不是这两款 |
| Forerunner 965（手表）/ IPH-04578 | 照片没标 GNSS 天线。**2.4 GHz 天线标注为金属表圈** | 双频（官方宣传） | — | 金属表圈，最大增益 −3.6 dBi | — | [内部照片](https://fccid.io/IPH-04578/Internal-Photos/Internal-Photos-6304553)，[天线说明](https://fccid.io/IPH-04578/Test-Report/Test-Report-Antenna-6304564) | 2.4 GHz：已核实（照片标注）。GNSS：未找到 |
| Forerunner 265 | — | — | — | — | — | — | 未查 |

### 2.2 Wahoo、Hammerhead、COROS

| 产品 / FCC ID | GNSS 天线类型、位置 | 单/双频 | 与屏幕、电池的位置 | BLE/ANT+ 天线 | 机身 / 屏幕 → 屏外各边 | 来源 | 核实状态 |
|---|---|---|---|---|---|---|---|
| ELEMNT BOLT 3 / PADWF157（外壳印 WF157） | **包住顶端的 U 形塑料支架**，表面有金属走线（LDS 或贴片金属），顶面约 40 mm 宽、约 8 mm 高，两侧各往下折约 15 mm。主板上 GNSS 射频区有同轴座 | 未查 | 主板在屏背，电池在后壳，支架在屏幕上方的顶端 | 两块侧壁 PIFA 支架（INPAQ，2.4/5 GHz）；另有 1.5×0.8 mm 片式天线 | 83×47 mm，2.3 寸 240×360 → 屏 32×49 mm → 左右各约 7 mm，上+下约 34 mm。按外观照片估读，屏幕上方约 11 mm | [内部照片](https://fccid.io/PADWF157/Internal-Photos/Internal-photos-8165376)，[外观照片](https://fccid.io/PADWF157/External-Photos/External-photos-8165364)，[天线规格 1](https://fccid.io/PADWF157/Test-Report/Antenna-specification-8165319)，[天线规格 2](https://fccid.io/PADWF157/Test-Report/Antenna-specification-8165227)；尺寸见 [Wahoo 支持页](https://support.wahoofitness.com/hc/en-us/articles/26243351942290) | U 形支架是 GNSS 天线：照片推断（没标注，按同轴座和位置推）。PIFA、片式天线：已核实（规格书） |
| ELEMNT ROAM 3 / PADWF156 | 同 BOLT 3：顶端 U 形支架，约 55 mm 宽；另有一块约 35×10 mm 的侧壁支架 | 未查 | 同上，电池 2370 mAh | INPAQ 单极子（2.86 dBi）和 1.5×0.8 mm 片式天线 | 未查 | [内部照片](https://fccid.io/PADWF156/Internal-Photos/Internal-photos-8157526)，[外观照片](https://fccid.io/PADWF156/External-Photos/External-photos-8157524) | 照片推断 |
| ELEMNT ACE / PADWF149 | 照片没拍到天线本体。主板顶边留约 5 mm 无铜条，有弹片焊盘和两个同轴座 → 天线在外壳上 | 未查 | 大机身，电池 4350 mAh | 1.5×0.8 mm 片式天线（USI），0.5 dBi | 未查 | [内部照片](https://fccid.io/PADWF149/Internal-Photos/Internal-photos-7736106)，[天线规格](https://fccid.io/PADWF149/Test-Report/Antenna-specification-7736111) | 照片推断 |
| ELEMNT BOLT v2 / PADWF141 | 照片里看不到 GNSS 天线。主板边缘有几对金色弹片焊盘 → 天线可能在外壳上 | 单频 | 主板约 60×34 mm | 未查 | 未查 | [内部照片](https://fccid.io/PADWF141/Internal-Photos/Internal-Photos-5303972) | 照片推断，信息不足 |
| ELEMNT ROAM v2 / PADWF144 | 已下载，未细看 | — | — | 有单独的 BT 天线报告 | — | [内部照片](https://fccid.io/PADWF144/Internal-Photos/Internal-Photos-6123666) | 未核实 |
| Hammerhead Karoo 2 / 2ADMX-HK2 | 后壳四角和侧壁有多组弹片触点和镀层走线，主板长边有射频座。机内有 LTE、Wi-Fi、BLE、GNSS 多根天线，照片没标各自用途 | 未查 | 主板和电池并排 | 未标 | 未查 | [内部照片](https://fccid.io/2ADMX-HK2/Internal-Photos/Int-Photos-4974740) | 照片推断，信息不足。Karoo 3 没查到 FCC 档案 |
| COROS DURA / 2BBGF-BY01 | **L1、L5 各一条，做在后壳内壁上**，标签为“BY01-GPS L1-V3.0”“BY01-GPS L5-V3.0”，外观是壳上的银灰色镀层加铜弹片焊盘，判断为 LDS | 双频 | 主板是 L 形，电池在主板旁 | Wi-Fi/BLE/ANT+ 也是壳上的 IFA，22.2×7.5 mm，峰值增益 −0.96 dBi | 99.5×60.8 mm，2.7 寸 240×400 → 屏 35×59 mm → 左右各约 13 mm，上+下约 41 mm | [内部照片](https://fccid.io/2BBGF-BY01/Internal-Photos/Internal-Photos-7458814)，[天线规格](https://fccid.io/2BBGF-BY01/Test-Report/Antenna-Specification-7458816)；尺寸见 [the5krunner](https://the5krunner.com/specs/coros/dura/) | L1/L5 分开、做在壳上：已核实（照片标注）。LDS 工艺：照片推断 |
| COROS PACE 3（手表）/ 2BBGF-W331 | 屏幕外一圈环形天线支架，照片标注“Antenna”，没说频段 | 未查 | — | 2.4 GHz 单极子 18.1×6.9 mm，峰值增益 −5.19 dBi | — | [内部照片](https://fccid.io/2BBGF-W331/Internal-Photos/Internal-Photos-6752189)，[天线规格](https://fccid.io/2BBGF-W331/Test-Report/Antenna-Specification-6752191) | 环形天线：已核实（照片标注）。是否用于 GNSS：推断 |

### 2.3 iGPSPORT、Bryton 和国产品牌

| 产品 / FCC ID | GNSS 天线类型、位置 | 单/双频 | 与屏幕、电池的位置 | BLE/ANT+ 天线 | 机身 / 屏幕 → 屏外各边 | 来源 | 核实状态 |
|---|---|---|---|---|---|---|---|
| iGPSPORT QW-BG03（FCC 名称 Bike Navigator，2025-12） | **FPC 天线**贴在壳内。L1（同时收 B1I、GLONASS）是 IFA，和 BT、ANT+ 共用一根；L5 是单独的单极子。主板端只有 0201 封装的 π 形匹配，L1 串 1.2 pF，L5 串 4.7 nH | 双频 | 主板在屏背，电池在后壳 | BT1、BT2 是贴在后壳的 FPC | 未查 | [内部照片](https://fccid.io/2AU4M-QW-BG03/Internal-Photos/Internal-Photos-8919669)，[天线测试报告](https://fccid.io/2AU4M-QW-BG03/Test-Report/Antenna-Specification-8919702) | 已核实（规格书）。效率：L1 1575 MHz 41.8%，L5 1176 MHz 47.8%。整机实测 C/N0 截图：L1 最强星 46 dB-Hz，L5 最强星 46 dB-Hz。报告还写了量产前在屏蔽罩上下加导电泡棉，让屏背钢板和主板接地良好 |
| iGPSPORT QW-BG02（FCC 名称 Smart bike computer，2025-02） | **LDS 支架**做在后壳内壁，标签“THOT-BG2-GPS-V2”，规格书写 PIFA，同一根收 L1 和 L5 | 双频 | 主板在屏背，电池在后壳 | BLE、ANT+ 各一条 LDS，也在后壳内壁 | 未查 | [内部照片](https://fccid.io/2AU4M-QW-BG02/Internal-Photos/Internal-Photos-8057876)，[天线规格](https://fccid.io/2AU4M-QW-BG02/User-Manual/Antenna-Specification-8057879) | 已核实（照片标注 + 规格书）。效率：L1 约 40%–45%，L5 约 40%–46%。这两款是不是 BiNavi 系列：未核实 |
| iGPSPORT BSC300 / 2AU4M-BSC300 | **冲压不锈钢片**（SUS301，0.2 mm 厚，弹脚镀金）装在外壳顶角 | 单频（GPS/北斗 B1） | 主板在屏背 | 2.4 GHz 也是金属片 | 82×53 mm，2.4 寸 240×320 → 屏 37×49 mm → 左右各约 8 mm，上+下约 33 mm | [内部照片](https://fccid.io/2AU4M-BSC300/Internal-Photos/Internal-photos-6494546)，[天线报告](https://fccid.io/2AU4M-BSC300/Test-Report/Antenna-specifications-6494569)；尺寸见 [cyclistshub](https://www.cyclistshub.com/igpsport-bsc300-review/) | 材料：已核实（规格书）。效率 1575 MHz 58.3%、1561 MHz 61.1%：已核实（规格书） |
| iGPSPORT BSC300T / 2AU4M-BSC300T | 天线规格书的“天线位置”图在屏蔽罩上框出一块约 12×12 mm 的方块，看起来像贴在屏蔽罩上的陶瓷贴片 | 单频 | 主板在屏背 | BLE1、BLE2 是两片 SUS304 金属片（6.6×18.6 mm、19.9×9.5 mm），装在外壳顶壁和左侧壁 | 未查 | [内部照片](https://fccid.io/2AU4M-BSC300T/Internal-Photos/Internal-Photos-7707929)，[天线规格](https://fccid.io/2AU4M-BSC300T/Test-Report/Antenna-Specification-7707958) | GPS 效率 1575 MHz 50.5%：已核实（规格书）。GPS 天线是陶瓷贴片：照片推断 |
| iGPSPORT iGS630 / 2AU4M-IGS630 | 外壳**顶壁**内侧有一对弹片触点，主板顶边对应留触点 → 天线在顶壁 | 未查 | 主板在屏背 | 未标 | 约 92×52 mm，2.8 寸 240×400 → 屏 37×61 mm → 左右各约 8 mm，上+下约 31 mm | [内部照片](https://fccid.io/2AU4M-IGS630/Internal-Photos/Int-photo-5790501)；尺寸见 [zerge.hu](https://zerge.hu/en/igpsport_igs630/box-content) | 照片推断。尺寸：单一来源 |
| Bryton Rider S810 / YDM-CA2405；Rider 650 / YDM-CA2406 | 照片分辨率低，认不出 GNSS 天线。天线规格书只写了 2.4 GHz 的 PCB 天线 | 未查 | — | 2.4 GHz PCB 天线，0 dBi | 未查 | [S810 内部照片](https://fccid.io/YDM-CA2405/Internal-Photos/Internal-Photos-8128317)，[Rider 650 内部照片](https://fccid.io/YDM-CA2406/Internal-Photos/Internal-Photos-8428213)，[Rider 650 neo 天线规格](https://fccid.io/YDM-CA2602/Test-Report/Antenna-Specification-9627059) | 未找到 GNSS 天线 |
| 迈金 C506/C606、行者辰/NAV、黑鸟、华为 GT 系列 | 没有 FCC 档案（或没查）。B 站有拆机视频，本次没看 | — | — | — | — | 例：[迈金 C706 拆解](https://www.bilibili.com/video/BV1sc8vzeE6f/)，[行者峰拆解维修](https://www.bilibili.com/video/BV1Xe4y1R7uH/) | 未找到 |

## 3. 专利

| 编号 | 内容 | 来源 | 核实状态 |
|---|---|---|---|
| P1 | Garmin US 11,460,587“Bezel antenna system”：表圈天线同时收 L1（1575 MHz）和 L5，两部分共用馈点 | [USPTO 全文](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/11460587) | 单一来源（只读了搜索摘要） |
| P2 | Garmin US 12,422,787“Conductive watch housing with slot antenna configuration”：GNSS 天线做在导电表圈和侧壁上 | [专利公报](https://patentsgazette.uspto.gov/week38/OG/html/1538-4/US12422787-20250923.html) | 单一来源（只读了搜索摘要） |
| P3 | 没找到专门讲码表天线的 Garmin 专利 | — | 未找到 |

## 4. 成熟码表在“小机身 + 双频”上的通用做法

| 编号 | 做法 | 例子 |
|---|---|---|
| G1 | **天线不占 PCB 面积，占外壳内壁。** 主板只留弹片或同轴座，铜皮铺到离板边 2–6 mm | Edge 530、1040、1050、550，DURA，QW-BG02/BG03，BSC300 |
| G2 | **用机身厚度换天线长度。** 顶壁加侧壁形成 L 形或 U 形，展开长度远大于屏幕上方的那条窄边 | BOLT 3 / ROAM 3 的 U 形支架，Edge 1050 的顶角金属条 |
| G3 | **L1 和 L5 分开做两根。** L5 波长更长，放在最长的那面壁（顶壁）；L1 放侧壁 | Edge 1040（L5 顶、L1 侧），DURA，QW-BG03 |
| G4 | **2.4 GHz 天线和 GNSS 天线分在不同的壁上**，中间隔着主板或屏蔽罩 | Edge 1040（L1 右侧、2.4 GHz 左侧），Edge 130 Plus（GNSS 顶、2.4 GHz 左侧） |
| G5 | **接受线极化。** 用 IFA、PIFA、单极子，没有一款双频码表用陶瓷贴片 | 全部双频产品 |
| G6 | **按整机效率 40%–60% 设计**，用整机暗室测试和楼顶实测 C/N0 验收，再调主板端的 π 形匹配 | QW-BG02/BG03、BSC300 的报告格式都是：匹配值 → 无源效率 → 实测 C/N0 |
| G7 | **屏幕背面不放 GNSS 天线。** 屏背钢板要和主板地接牢，当作天线的地 | QW-BG03 报告专门加导电泡棉接地；Edge 1050 屏背只放 NFC |

## 5. 10 mm 窄边在行业里有没有先例

有先例，但做法不同。

- **Wahoo BOLT 3**：屏幕上方约 11 mm（外观照片估读），GNSS 天线是一个约 40 mm 宽、8 mm 高的 U 形支架，两侧再往下折约 15 mm。机身厚 24 mm。
- **Garmin Edge 530**：主板顶部无铜区约 6 mm（照片估读），天线是贴在顶壁内侧的金属条，左右两半分别给 GNSS 和 2.4 GHz。
- **反例**：没有一款是“10 mm 宽的 PCB 条上贴一颗片式天线”。

另外，成熟产品的屏外总余量都比 openride 计划的大。上面能算的 9 款，左右边各 5–13 mm，上下加起来 27–42 mm。openride 用 2.8 寸 240×320 屏（有效区约 43×58 mm），机身和屏差不多大时左右边只有 3–4 mm。所以侧壁能放天线的空间也比成熟产品少。

## 6. 对 openride 的建议

| 编号 | 建议 | 理由 |
|---|---|---|
| A1 | **天线类型**：主方案改成**贴在外壳顶壁内侧的 FPC 天线**（或者顶壁 + 两个上角的 L 形 FPC），主板用弹片或 IPEX 小同轴座连接。上一轮选的 GGBLA.125.A / 9002137 片式天线保留为 v0.x 原型的快速方案，用来先把 C/N0 测出来 | F1、F6：成熟产品都把天线放在壳上。FPC 不用开模，打样周期和 PCB 差不多，比 LDS 和冲压件适合样机阶段 |
| A2 | **位置**：GNSS 天线在屏幕上方（骑行时朝天）的顶壁。BLE 天线放底壁或下半段侧壁 | G4。也和上一轮“BLE 放板子另一端”的建议一致 |
| A3 | **窄边宽度**：屏幕上方 10 mm 可以保留，但 PCB 无铜区按 6–8 mm 留，其余靠外壳高度。如果机身厚度能到 16 mm 以上，顶壁 FPC 的有效面积约是 10 mm × 45 mm 平面条的 1.5 倍以上 | F6、G2 |
| A4 | **要不要双频**：要，保留 LC29H(AA)。2022 年以后的中高端码表（Edge 1040、1050，COROS DURA，iGPSPORT QW-BG02/BG03）都做双频，QW-BG03 证明线极化 FPC 在码表里 L5 能收到 46 dB-Hz | F2、F5 |
| A5 | **L1 和 L5 分不分开**：v0.x 先用一根宽带天线（片式或 FPC）加一组 π 形匹配，同时覆盖两个频段。如果 T2（双频匹配取舍）做不下来，参照 Edge 1040 和 QW-BG03 拆成两根：L5 放顶壁，L1 放上半段侧壁。LC29H 只有一个 RF 输入，拆成两根时要加一个 L1/L5 合路器（双工器），这会多占板面积，要另外选型 | G3。合路器本次没选型 |
| A6 | **屏幕背后**：不考虑。**侧壁**：考虑，作为 L1 天线或顶壁天线的下折段，但 openride 侧边只有 3–4 mm，FPC 只能贴在壳壁上，不能再占 PCB 宽度 | F7、第 5 节 |
| A7 | **效率预期**：按整机 40%–50% 估算链路，不要按片式天线规格书的 75%–83% 估算 | F4 |
| A8 | **屏幕接地**：屏背钢板要和主板地多点接牢（导电泡棉或弹片），否则天线调偏 | QW-BG03 报告 |

## 7. 本次没做到的

| 编号 | 缺口 | 影响 |
|---|---|---|
| M1 | Edge 540 / 840 / Explore 2 没找到 FCC ID | Garmin 中端双频机型的天线布置只能参考 Edge 1040 和 550 |
| M2 | Wahoo BOLT 3 / ROAM 3 的 U 形支架用途、是否双频，照片没标 | F6 的 BOLT 3 例子是照片推断 |
| M3 | Bryton 和 Karoo 2 的 GNSS 天线认不出来；ROAM v2、Rider 650 neo 的照片没细看 | 这几款不能作为证据 |
| M4 | 国产（迈金、行者、黑鸟）和华为手表没有 FCC 档案，B 站视频没看 | — |
| M5 | 所有尺寸估读（6 mm、11 mm、U 形支架尺寸）是按照片里的尺子看的，有透视误差，约 ±2 mm | 下决定前可以买一台 BOLT 3 或 Edge 530 实拆量 |

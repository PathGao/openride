# ESP-S31 主板移交 · 2026-12-20

**下一轮从封装和 PCB 布局开始。禁止投产。** 当前平台分支为 `ESP-S31`，思澈基线见 `SF32LB57`（38c76fa）。保留 [KiCad 源文件](mainboard-v3.kicad_pro)与生成脚本作为接线依据。[build.py](build.py) 会覆盖 KiCad 工程输出。

**嘉立创 EDA 专业版交接。** 克隆整个分支，保留 [easyeda](easyeda) 下的 sch 和 pcb 目录，从 [OpenRide.eprj3](easyeda/OpenRide.eprj3) 打开。当前是离线转换快照。建议在客户端核对 990 个引脚、235 个网络及板框，修复原生不连接标记与封装映射，确认后再由该工程维护实际 PCB。开始手工编辑后不要用转换结果覆盖。

## 可复用的部分

1. [机械坐标](mechanical.json)与[外壳](../enclosure/enclosure.py)共用。窄边屏、整体烟灰梯形光边、中央心情件、18 mm 双频天线、底部斜面橙色键和背面 USB-C。保留这些约束。核对[装配与灯位图](../../docs/PROTOTYPE.md#光边与天线)。
2. [连接表](connections.csv)、[KiCad 工程](mainboard-v3.kicad_pro)和[逐位号 BOM](../sourcing/board-bom.csv)用于逐脚复核。310 个位号含 257 个装配位、10 个不装位、42 个铜箔位、1 个逻辑口。候选料号、数值与封装以[选型表](../sourcing/selection.csv)和原厂图纸核对，原理图仍有 TBD。
3. [双面预布局](layout/preview.html)独立于 KiCad，309 个位置中没有发现包络重叠。仅有 20 条试线路径，11 条需换层。AE1、D2、D11、J20、J21、L30、U21、U32、Y2 缺焊盘参考，J1 只有孔位参考。其余旧焊盘也要按候选型号重核。实际 [PCB](mainboard-v3.kicad_pcb) 只有板框和图形参考，没有实体封装、走线或铺铜。

## 下一轮顺序

**结构与 PCB 同步调整。** 现有模型没有完成以下结构，不能据此冻结板上位置。坐标为正视投影，单位 mm。

- 环境光传感器 U32（VEML7700-TT）预排在正面 (−20.3, 18.9)，靠近左侧灯珠。下一版确定采光方向、透光窗、遮光隔断和密封。分别在灯带与背光开关时读数，检查串光和心情件遮挡。
- J7 位于背面 (6, 119.5)，只预留扬声器弹片触点。先选单体，核对厚度、接触行程、音腔、出声孔和防水透声膜，再检查与主键、卡座、电池和 USB-C 的干涉。装壳后实测音量、共振和密封。

1. **先定光机与无线布局。** 以机械表 leds 的位号、x、y、顺时针角度为准。侧边、斜角、顶部、斜角、侧边依次 2、2、4、2、2。U21 为 [IS31FL3236A](https://lumissil.com/assets/pdf/core/IS31FL3236A_DS.pdf)，0x3C，OUT1–36 依次为十二组 RGB。D30 是背光二极管。原六灯固件不适用。复核侧发光封装方向、导光及日光可读性。预排 U21 位于天线投影附近，应先评估移出、地平面和 PWM 干扰。核对 U20 天线全层净空，补齐 X5 的 2.4 GHz 匹配与天线。
2. **核实接口再建库。** [屏引脚](panel.csv)的 J20 暂用 RGB565 接 24 位屏，需确认低位、时序及供电。J21 的 RTN 保留到测试点，不当复位用。两座按候选 22 × 3.8 × 1 和 5 × 3.8 × 1 mm 复核排线开盖和折弯。+3V3 网标称约 3.191 V，校核屏上限、GNSS 压降、启动绑带、低电量 LED 压差和反灌。
3. **比较贴装方案。** 正面 201、背面 56 个装配位，包含插装件。屏下净高 1.99 mm，最大电池包下净高 1 mm。先检查侧键、U20、U23、J3 和背光升压器件能否移面。按同一批量询标准型单面与双面报价，分列钢网、开机、贴片及插装。S31 脚距 0.35 mm、L5 为 0201，均超出[嘉立创经济型范围](https://www.jlc.com/portal/server_guide_30669.html)。[成本估算](../../docs/BOM.md)不含装配费。
4. **确定唯一生产工程。** 优先验证嘉立创 EDA 专业版导入，先处理原生 NC、引脚电气类型和封装映射，再按实际四层叠层布线。KiCad 9.0.9 命令行原理图 ERC 报 0 项，当前符号全部用无源脚，不能检查供电方向。启用原理图一致性检查的 PCB DRC 报 199 项缺失封装。无焊盘时未连线计数无参考价值。嘉立创 EDA 离线报告见下，尚未在客户端打样验证。

正面底部中央预留 K4，背面右下方 J1 采用 [GT-USB-9069B 图纸](https://datasheet.lcsc.com/datasheet/pdf/a7989c4af3d53ae0995ede6593d21428.pdf?productCode=C46962005#page=2)。[孔位对照](usb.csv)按正视板面、母座装背面，图纸焊尾视图顺时针旋转 90°，单位 mm。12 个电气脚及 4 个固定脚均绘在 Dwgs.User，仅供核对。建库前实测镜像方向、固定脚导通、槽孔和镀层。

## 连接取舍

[乐鑫 S31 数据手册 v0.6](https://documentation.espressif.com/esp32-s31_datasheet_en.pdf) 第 66 页列出 RGB、MOTO6800、I8080，附录 A 没有 MIPI DSI 差分引脚。本版选 RGB565 + SPI 初始化，不能换成仅 MIPI 的同驱动屏。按[乐鑫硬件指南](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s31/schematic-checklist.html)分配 IO MUX 和电源。完整封装脚号见 [connections.csv](connections.csv)。

| 功能 | GPIO 或封装脚 | 约束 |
|---|---|---|
| RGB 数据 | GPIO8–19、54、55、35、36 依次 D0–15 | 36 兼作启动绑带，R102 上拉选择 3.3 V Flash，屏上电前不得拉低。33、34 默认 USB Serial/JTAG，给按键 2、3 使用，核查复位行为 |
| RGB 时序 | GPIO40、43、44、45 | PCLK、DE、HS、VS |
| 屏初始化与背光 | GPIO38、39、42、51 | SCK、SDI、CS、PWM。复位和屏电源由 U10 管 |
| USB | 封装脚 44、45 | OTG D+、D−。下载与日志另用 GPIO58/59 的 UART0 |
| 启动 NOR 与 PSRAM | 封装脚 36–42、30/34/35 | NOR 接 VDD_SPI，PSRAM 两输入接 1.8 V LDO 输出 |
| SD NAND | GPIO20–25 | SDMMC slot 0，3.3 V，禁用 1.8 V 切换 |
| GNSS | GPIO2、3、6 | 主控发、收、PPS。保留三路电平转换，电源使能迁至 U10 P00 |
| E73 | GPIO46–49、57 | TX、RX、CTS、RTS、电源使能。GPIO54–57 复用后不保留外部 JTAG |
| 音频 | GPIO4、5 | DAC 双通道驱动原差分输入，待验证同步和幅度 |
| 传感与按键 | GPIO0、1、7、50、52、53、33、34、56 | SDA、SCL、IMU、电源键、共享中断、触控中断、键 2–4。键 5 接 U10。放弃外部 32 kHz 晶体 |

## 复现

在本目录执行 `python3 -B build.py` 生成原理图、板框和 CSV，会覆盖输出。[主控和逻辑接口](design.py)、[外设](peripherals.json)、[板层与导出](build.py)均在本目录维护。外设按功能分组，pins 每项依次为焊盘号、引脚名和网名。网名为 null 表示不连接，dnp 为 true 表示不贴装。[旧版连接及修订记录](https://github.com/PathGao/openride/tree/38c76fa/hardware/mainboard-v2)仅供溯源。

[机械尺寸](mechanical.json)以机身顶部中心为原点，正视向右和向下为正，单位毫米。PCB 画布平移 (+100,+45)。GNSS 数组为中心 x、y 和边长。

执行 `python3 -B -m unittest -v`。预期正确设计通过，误接 USB、PSRAM 电源、RGB、NTC、启动绑带和光边或缺装灯珠均被拦截。

## 嘉立创 EDA 专业版评审

在仓库根目录将 [KiCad 转换器](https://github.com/easyeda/kicad-to-easyeda-eprj3/tree/c9ee416a8cf52bae403d70e8fabe6d6b08e52ddd) 和 [工程检查工具](https://github.com/easyeda/easyeda-eprj3-skill/tree/93c2598e19ca433f833a32ad727aaaf3543c37ac) 分别检出到 `.toolchain/kicad-to-easyeda` 和 `.toolchain/easyeda-skill`。运行 `python3 -B hardware/mainboard/easyeda.py`，保留输出目录下整个 project 文件夹，从 OpenRide.eprj3 打开。重新转换只用于比较，输出在独立临时目录。

本轮 990 个端点与 CSV 一致，235 个网络。完整离线检查 full-erc.json 报 61 个图形叉号缺少[原生不连接标记](https://github.com/easyeda/easyeda-eprj3-skill/blob/93c2598e19ca433f833a32ad727aaaf3543c37ac/docs/cli.md#L77-L80)、310 个符号无 PCB 对应项（含逻辑端口），另有 3 个电源警告。脚本以 2 退出。按 CSV 指明开路且跳过 PCB 的检查仅用于定位转换问题。

## 投产前缺口

1. **显示与光学**　核定总成、FPC、逻辑电平、色序、时序、触控、环境光、恒流背光和电源顺序。验证十二灯日光可见性、限流及低电量蓝绿通道压差。
2. **主控与无线**　完成晶体负载、射频匹配与天线净空，验证绑带、USB、E73 隔离与 GNSS 接收。
3. **供电与结构**　复核 J3 极性、NTC 曲线、保护板、充电热性能、全负载压降及断电反灌。核对连接器限高和[采购候选](../sourcing/parts.csv)。
4. **EDA 与验证**　补全电气类型和封装，核对导入前后网表，按实际叠层布线，完成 ERC、DRC、阻抗与贴片检查。真板验证显示、功耗及骑行功能。

# 屏幕调研：有没有比 Focus E28GA 更好的屏

核对日期 2026-11-30。淘宝、1688 要登录，没查；DigiKey 中国站有人机验证，没查。价格用云汉芯城（代购 DigiKey 货，含税，内地交货）和立创海外站 LCSC。柯达科、浦洋 2.8 寸的价格由另一份调研负责，这里不重复。

核实状态的意思：
- **已核实**：看了厂商规格书或厂商页面原文。
- **单一来源**：只有一个经销商或第三方页面。
- **推测**：根据同类产品或计算推出来的，没有直接证据。

## 结论

能买到、又在 2.6~3.5 寸里的屏，没有一款在所有方面都比 E28GA 强。真正的升级只有两条路：

1. **换成彩色 MIP（反射式记忆像素屏）**：阳光下最好，功耗最低。2.6~3.5 寸能零售买到的彩色 MIP 只找到 Azumo 3.4"（面板是友达 AUO 的）。代价是只有 64 色、价格要询价、厂家在美国。
2. **半反半透 TFT 换更大更清楚的**：天马 TM030LDHT1（3.0" 240×400）反射率和 E28GA 差不多，像素多 25%。但只在经销商页面查到，货源要问。

另外两个容易误判的点：

- **2.6" 320×432 半反半透（Focus E26RB-FS500-N 及同款）分辨率最高，但阳光下反而更差**：反射率只有 1~2%，E28GA 是 5~7%。在太阳下要靠 500 nit 背光硬顶，约 0.38 W，违背低功耗目标。
- E28GA 工作温度 -20~+70°C，存储 -30~+80°C（规格书原文，2026-11-30 复核；本调研初稿误写为工作 -30~+80°C，已更正）。

### 反射率为什么最重要

半反半透屏在太阳下关背光也能看，看清楚多少取决于反射率。读数：

```
反射率（关背光，规格书值）
E26RB 320x432   |█                      1~2 %
天马 TM030      |███▌                   6.85 %
Focus E28GA     |███▌                   5~7 %
Focus E28RA     |████                   5.6~7.5 %
Azumo 3.4 MIP   |  规格书写 50/55，测法和单位没写清，要问厂家
```

MIP 屏没有背光，靠像素下的反光层成像，同类产品通常比半反半透 TFT 亮很多。Azumo 这一项必须让厂家给出和 TFT 可比的测法，才能下结论。

## 候选对比表

| # | 型号 | 类型 | 尺寸 / 分辨率 | 颜色 | 阳光可读性证据 | 背光/前光功耗 | 工作温度 | 接口 / 驱动 IC | 厚度 | 价格与渠道 | 核实状态 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| C0 | Focus E28GA-T-CW250-N（现有基线） | 半反半透 TN | 2.8" 240×320 | 65K/262K | 反射率最小 5%、典型 7% | 背光 40 mA，250 nit | -20~+70°C（存储 -30~+80） | 8080/SPI，ST7789 | 2.5 mm | ¥159.90（云汉芯城） | 已核实（规格书） |
| C1 | Focus E28RA-T-XS150-CB | 半反半透 TN + 电容触摸 | 2.8" 240×320 | 65K | 反射率 5.6~7.5% | 150 nit | 总表 -30~+80，另有 +70 的表项，要核对 | ST7789 | — | — | 已核实（规格书，温度有矛盾） |
| C2 | **Azumo 14793-06（面板 AUO U340QBN01.0）** | 彩色 MIP 反射式 + 前光 | **3.4" 272×451**，155 PPI | 64 色 / 8 色两种模式 | 规格书写反射率 50/55，前光关时对比度约 11 | 屏本身 1.2 mW 典型（1 Hz 刷新）；前光 18~300 mW，最大 450 mW | -20~+70°C（存储 -30~+80） | SPI，最高 7 MHz；需 3.3 V + 5 V；EXTCOMIN 90~140 Hz；20pin 0.5 mm FPC | — | 没查到公开价，要询价。Azumo 美国公司 | 已核实（厂商规格书） |
| C3 | **天马 TM030LDHT1** | 半反半透 ECB | **3.0" 240×400** | 262K（推测） | 反射率 6.85%，反射对比度 8:1 | 130 nit | -20~+70°C | CPU/RGB/SPI，HX8352B | 2.4 mm | 只在经销商页查到，标注 R-EVT | 单一来源（lcds-screen.com） |
| C4 | 迈克光电 Maclight MLT030Q45-R1 | 半反半透（厂家宣称） | 3.0" 240×400 | — | 无数据 | — | — | RGB+SPI，HX8352B（另一个后缀 -2 是 ILI9327） | — | 要询价（深圳厂家） | 单一来源（DirectIndustry 产品页） |
| C5 | Focus E26RB-FS500-N | 半反半透，常黑 | 2.6" 320×432 | 262K | **反射率 1~2%**，反射对比度 5 | 20 mA × 19.2 V ≈ 0.38 W，500 nit | -30~+85°C | 8/9/16/18 位 MCU、SPI、RGB，ILI9488 | 图纸上有 1.96 的标注，是否为厚度没确认 | ¥686（云汉芯城，DigiKey 库存 23）；LCSC 缺货，1 片 $137.67 | 已核实（规格书） |
| C6 | DisplayModule DM-TFT26-384（与 C5 同类，疑为同一面板） | 半反半透 | 2.6" 320×432 | — | 反射率 1~2% | 500 nit | -30~+85°C | ILI9488 | 2.6 mm | 约 $39.90（DisplayModule 网店） | 单一来源（经销商规格书） |
| C7 | 柯达科 KD028QVRMD073 | 半反半透 | 2.8" 240×320 | — | 160 nit，反射率没拿到 | — | -30~+80°C | ST7789V2，45pin 0.3 mm | 2.5 mm | 另一份调研在查 | 单一来源（沿用任务给的数据） |
| C8 | JDI LPM027M128C | 彩色 MIP（带背光） | 2.7" 400×240 | 8 色 | MIP 类 | 背光 4 颗 LED，合计约 40 mA（JDI SDK 手册）；规格书改版记录写过 16 mA | — | SPI | — | 日本经销商已标「販売終了」；云汉芯城搜不到 | 单一来源，停产是推测 |
| C9 | Sharp LS021B7DD02 | 彩色 MIP 反射式 | 2.13" 320×240（尺寸不达标） | 64 色 | MIP 类 | 无背光 | 没查到 | 6 位并口（DigiKey）；Azumo 写 SPI，有矛盾 | — | ¥315.24/片，12 片起 ¥252.74（云汉芯城，DigiKey 库存 823） | 单一来源 |
| C10 | Sharp LS032B7DD02 | 单色 MIP | 3.16" 336×536 | **黑白** | MIP 类 | 无背光 | -20~+70°C | SPI，5 V | — | ¥350.43（云汉芯城，库存 218） | 单一来源。不是彩色，不满足地图底图 |

### 码表大厂用的屏

| 产品 | 屏 | 能否买到同款 | 核实状态 |
|---|---|---|---|
| Garmin Edge 540 / 840 | 2.6" 246×322 半反半透 TFT | 没查到面板厂和型号，第三方维修件料号不可信。按 Garmin 惯例是定制件 | 单一来源（零售商规格） |
| Garmin Edge 1040 | 3.5" 282×470 半反半透 | 同上 | 单一来源（评测） |
| Garmin Edge 1050 / 850 | 1050 是 3.5" 480×800 透射式 LCD，约 1000 nit | 透射屏，走的是「背光够亮」路线，耗电换可读性 | 单一来源（评测） |
| Wahoo ELEMNT Roam V2 / Bolt V2 | 2.7" 240×400 64 色，初代 Roam 官方写「半反半透 MIP」 | 尺寸和分辨率与 JDI 2.7" 400×240 MIP 吻合，**面板是 JDI 的为推测**。JDI 零售款只有 8 色版，且已停售 | 推测 |
| 迈金 C606 Pro | 2.8" 半反半透彩色触摸屏 | 面板厂没查到；有评测说比 Roam 反光、难读 | 单一来源 |
| iGPSPORT iGS800 | 3.5" 320×480 半反半透触摸屏 | 面板厂没查到；评测说偏暗、颜色淡 | 单一来源 |

国产 MIP：天马、京东方、信利、维信诺、华星都没查到公开的彩色 MIP 产品或量产报道。京瓷有 MIP，但全是黑白。**没有找到能买到的国产彩色 MIP。**

国产半反半透：浦洋、鸿佳、晶华、中显、华显官网和公开网页都没查到 2.6~3.5 寸彩色半反半透型号。只有天马（C3）和深圳迈克光电（C4）有公开型号。

### 新技术能不能用

| 技术 | 刷新 | 能否显示每秒平移的地图 | 结论 |
|---|---|---|---|
| 彩色电子纸 Spectra 6 | 全刷约 7 秒以上 | 不能 | 不用 |
| 彩色电子纸 Gallery 3 | 黑白 350 ms，快速彩色 500 ms，有残影 | 勉强 1~2 帧/秒，残影大 | 不用 |
| 彩色电子纸 Kaleido 3/4 | 官方说能放动画，Kaleido 4 宣称 18 帧/秒 | 没找到 2.6~3.5 寸、单片机能驱的零售模组 | 现阶段买不到 |
| 彩色 MIP（C2） | 响应 5~6 ms；SPI 7 MHz 下 64 色整屏约 0.1 秒（推算：451 行 × 每行约 1650 位） | 能，约 9 帧/秒，8 色模式约翻倍 | 可用，是唯一的升级路线 |
| 反射式 TFT（Midas MDTR 系列，ST7305） | 快 | 能 | 只有黑白，不用 |
| 半反半透 TFT | 60 Hz | 能 | 现有路线 |

## 前三推荐

### 第 1：Azumo 3.4" 彩色 MIP（14793-06）——要样品和报价

理由：
- 唯一能零售买到的 2.6~3.5 寸彩色 MIP。阳光越强越清楚，屏本身静态 0.3 mW、刷新时 1.2 mW 典型，常亮也不怕。
- 272×451，比 E28GA 的像素多 60%，尺寸正好在 3.4 寸。
- 有前光（不是背光，光从正面打下来），晚上能看，最暗档 18 mW。
- 带光学贴合，可以直接贴盖板玻璃。

风险：
- R1 只有 64 色。地图底图要重新设计配色并加抖动，手机推来的位图要转色。
- R2 SPI 只有 7 MHz，整屏约 9 帧/秒（推算），平移地图够用，但不能做流畅动画。
- R3 协议不是 ST7789 那一套。规格书让看 AUO 的 U340QBN01.0 规格，我们手上没有。SF32 原生 JDI 接口能不能直接驱动不确定，ESP32 要自己写驱动。
- R4 要 5 V 电源和 90~140 Hz 的 EXTCOMIN 方波，多一路电源和一个定时器。
- R5 工作温度 -20~+70°C，比 E28GA 窄。价格不公开，可能是 E28GA 的数倍。厂家在美国，量小时交期和运费不可控。
- R6 规格书标注「所有数字为初步值」。

### 第 2：天马 TM030LDHT1 3.0" 240×400 半反半透——问货源

理由：
- 国产大厂。反射率 6.85%，和 E28GA 同档，阳光表现预计相近。
- 3.0 寸、240×400，比 2.8 寸 240×320 多 25% 的像素，竖向多 80 行，地图和数据页都更宽松。
- 厚 2.4 mm，比 E28GA 还薄。驱动 HX8352B 支持 8080 和 SPI，单片机能驱。

风险：
- R7 只在一个经销商页面查到，标注 R-EVT（工程验证阶段），可能从没量产或已停产。天马通常不接小批量。
- R8 工作温度 -20~+70°C，比 E28GA 窄。
- R9 背光只有 130 nit，阴天开背光时比 E28GA 暗。
- R10 和 E28GA 的 FPC 定义不同，PCB 要改。

### 第 3：留着 E28GA 当基线，国产同款（柯达科 KD028）当备份

理由：
- 在能买到的半反半透 TFT 里，E28GA 的反射率（5~7%）已经是最好的一档。工作温度 -20~+70°C，不如柯达科 KD028 和 E28RA 宽（两者标 -30~+80°C）。
- 换 320×432 的 E26RB 一类，分辨率高了，阳光下反而更差（1~2%），而且贵 4 倍。

风险：
- R11 2.8 寸 240×320 是天花板，以后想要更细的地图只能换 MIP 路线。
- R12 Focus 是美国公司，国内只能代购。

**不推荐**：E26RB-FS500-N 及 2.6" 320×432 同款（阳光下差、费电）；Sharp LS021B7DD02（2.13 寸太小，只适合拿来先试 MIP 驱动）；所有彩色电子纸（刷新太慢）。

## 要问厂家的问题

### Azumo（C2）
- Q1 1 片、10 片、100 片的价格和交期。有没有开发套件和参考驱动代码。
- Q2 反射率 50/55 是怎么测的（相对标准白板？什么光源和角度）。能否给一个和 TFT 规格书同口径的反射率。
- Q3 AUO U340QBN01.0 面板规格书，含 SPI 时序、64 色模式下每行的数据格式、局部刷新命令。
- Q4 SPI 7 MHz 是不是硬上限。整屏刷新实测多少毫秒。
- Q5 -20°C 以下能不能显示，响应时间变多少。-30°C 存储后是否损坏。
- Q6 面板和前光的供货周期，AUO 有没有停产计划。
- Q7 能不能卖不带前光的版本，或带盖板玻璃的版本。

### 天马（C3）及代理
- Q8 TM030LDHT1 现在是否在产，有没有替代型号，最小起订量。
- Q9 完整规格书：反射率测法、背光电流电压、FPC 引脚定义、低温响应时间。
- Q10 有没有同尺寸、温度做到 -30~+80°C 的半反半透版本。

### 迈克光电（C4）
- Q11 MLT030Q45-R1 的面板来源（是不是天马 TM030LDHT1）、反射率、温度、价格、起订量。
- Q12 有没有 3.0~3.5 寸、反射率 6% 以上、分辨率高于 240×400 的半反半透型号。

### 所有半反半透屏厂家（含柯达科、浦洋、鸿佳）
- Q13 反射率（关背光）典型值和最小值，测量角度。低于 5% 的不考虑。
- Q14 工作温度下限时的响应时间。
- Q15 能否小批量（10~100 片）供货，样品价。

## 驱动侧注意

- ILI9488（C5、C6）的 SPI 模式据社区经验只收 18 位色（每像素 3 字节），RGB565 要走 8080 并口。没在 ILI9488 规格书里核实，属**单一来源**。
- 320×432×2 字节 ≈ 276 KB 一帧，SF32LB52 片内 SRAM 放一帧就很紧，要用 PSRAM 版本。240×400 是 192 KB，240×320 是 154 KB。

## 已存的规格书

都在 `hardware/datasheets/display/`，文件头都是 `%PDF-`：
- `Azumo-15266-01-3.4in-Color-MIP_datasheet.pdf`（Azumo 官网）
- `E26RB-FS500-N_datasheet.pdf`（Focus 官网）
- `E28GA-T-CW250-N_datasheet.pdf`（Focus 官网）

天马 TM030LDHT15 规格书只有 data-modul（经销商）有，下载被拦，没存。

## 来源

- Azumo 3.4" 规格书：https://pages.azumotech.com/hubfs/Data%20Sheets/Product%20Specification/15266-01_A2%203.4%20Color%20LCD%202.0%20Product%20Specification%20Datasheet.pdf
- AUO 与 Azumo 合作新闻：https://ca.marketscreener.com/quote/stock/AUO-CORPORATION-6492643/news/AUO-Azumo-Collaborate-to-Bring-a-High-Resolution-Low-Power-64-Color-Reflective-LCD-to-Mass-Produ-45365630/
- Focus E28GA 规格书：https://focuslcds.com/wp-content/uploads/2025/09/E28GA-T-CW250-N_Spec.pdf
- Focus E26RB-FS500-N 规格书：https://focuslcds.com/wp-content/uploads/Specs/E26RB-FS500-N_Spec.pdf
- E26RB-FS500-N 价格：https://search.ickey.cn/?keyword=E26RB-FS500-N ，https://www.lcsc.com/product-detail/C17531188.html
- DM-TFT26-384 规格书：https://cdn.shopify.com/s/files/1/0264/7629/files/DM-TFT26-384_Datasheet.pdf
- 天马 TM030LDHT1：https://www.lcds-screen.com/products/TM030LDHT1_TIANMA_LCM_3.0-inch_240x400_parameter.html
- 迈克光电 MLT030Q45-R1：https://directindustry.com/prod/maclight-display-co-limited/product-4569298-2578657.html
- Sharp LS021B7DD02、LS032B7DD02 价格：https://search.ickey.cn/?keyword=LS021B7DD02 ，https://search.ickey.cn/?keyword=LS032B7DD02
- JDI LPM027M128C 停售：https://www.switch-science.com/catalog/5395/
- 京瓷 MIP 产品线：https://europe.kyocera.com/products/lcds_glass_glass_touch_panels/prd/memory_in_pixel/
- Wahoo Roam 屏：https://www.bikeradar.com/news/wahoo-elemnt-roam/ ，https://www.bikeradar.com/news/wahoo-elemnt-roam-v2/
- Garmin Edge 屏对比：https://mightygadget.co.uk/?p=688034 ，https://dcrainmaker.com/2024/06/garmin-edge-1050-in-depth-review-brilliance-battery.html
- 迈金 C606 Pro 评测：https://road.cc/review_v2/magene-c606-pro-smart-gps-bike-computer
- iGS800 规格：https://the5krunner.com/2024/03/22/igpsport-igs800-specification-opinion-review/
- 电子纸刷新：https://cnx-software.com/2022/04/26/e-ink-gallery-3-color-epaper-offers-faster-refresh-rate-higher-resolution ，https://notebookcheck.net/e-ink-launches-kaleido-4-colour-e-paper-with-video-playback-at-up-to-18fps.1425716.0.html

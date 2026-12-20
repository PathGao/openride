# OpenRide 第三版主板及整机物料

2026-12-20 核对。现阶段用于筛选方案，不能导入贴片下单。旧版的[思澈与双屏方案](https://github.com/PathGao/openride/blob/38c76fa/docs/BOM.md)和[第二版主板选型](https://github.com/PathGao/openride/blob/38c76fa/hardware/mainboard-v2/补全与决策.md)只供追溯。

## 主板逐位号核对

[主板明细](../hardware/sourcing/board-bom.csv)从[连接表](../hardware/mainboard/connections.csv)按位号合并。每个装配位计一件，DNP（预留不装）、测试点、铜箔连接、扬声器接触焊盘及逻辑口计零。引脚列记录连接表行数，不能代替实物焊盘数。板外件仍按整机表计算。

在仓库根目录重建，再检查数量和生成物。新增器件若没有[选型映射](../hardware/sourcing/selection.csv)，会保留用量并报未归组。直接采购的单品逐项对比整机表数量。成套预算按一套计，不把组内各位号再加一次价。

```sh
python3 -B hardware/sourcing/board_bom.py
python3 -B hardware/sourcing/board_bom.py --check
python3 -B -m unittest discover -s hardware/sourcing
```

1. 明细的料号和封装均为候选。来源指向器件、系列或选型依据，缺链接的沿用设计值。参考价取整机表同一 budget_id。组内待核表示仅有一组目标成本。全套背光、保护和阻容能否装进该目标仍待报价。
2. 阻容优先 0603。R9 [10 mΩ 采样电阻](https://www.digikey.com/en/products/detail/vishay-dale/WSL0805R0100FEA/712452)为 0805、125 mW，须按峰值电流和温升复核。L5 为 0201。核对功率电感饱和电流和温升、电容直流偏压后的有效容量，尤其 C11/C12/C66 的 22 µF 及 C205 的 50 V 升压输出。
3. AE1 候选 [NIC NGPM1818PU1R176G3AF](https://www.niccomp.com/wp-content/uploads/catalog/NGPM1818PU1R176G3AF.pdf) 第 1、3 页给出单针右旋圆极化天线，18±0.5 × 18±0.5 × 5±0.25 mm，针径 0.60±0.05 mm。在 100×100 mm 参考地板上，1575.42 和 1176.5 MHz 典型峰值增益分别为 3.1 和 −0.8 dBi。小板装壳后须复测两频段匹配及载噪比。核对 [U19 双频滤波器](https://item.szlcsc.com/6472870.html)的通带、插损和五焊盘引脚映射，不能照搬三个逻辑端子。天线连匹配、测试座的 5 元仅为目标。

### 晶体和屏座候选

- Y2 [LIMING 3225-40-10-10-10/A](https://www.lcsc.com/product-detail/C2981710.html) 为 40 MHz、3.2×2.5 mm 四焊盘晶体，常温频差 ±10 ppm，标称负载 10 pF。按[乐鑫指引](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s31/schematic-checklist.html)，XTAL_P 必须串电感，L5 初值 24 nH。若总寄生电容为 4 pF，两颗等值负载各为 2 × (10 − 4) = 12 pF，C102/C103 暂选 [C0G 0603](https://www.lcsc.com/product-detail/C346206.html)。寄生电容为假设，板上起振、全温漂移和发射单音频偏验证后再定值。
- J20 [Hirose 40P](https://www.hirose.com/product/p/CL0580-1260-6-50) 和 J21 [同系列 6P](https://www.hirose.com/en/product/p/CL0580-1236-1-50) 均为卧式双面接触 ZIF，间距 0.5 mm，适配 0.30 mm 排线。标称长 22 和 5 mm，宽 3.8 mm，高 1 mm。开盖空间、补强板长度、排线折向及 1 脚位置仍须看实物。双面接触不改变脚序。
- 100 台试算按 [40P 的 10 件档](https://www.lcsc.com/it/category/755.html?brand=1007) 0.287 美元和 [6P 的 50 件档](https://www.lcsc.com/product-image/C224194.html)折前 0.0864 美元，两座约 2.65 元，已超整组 14e 的 1 元目标。五颗按键保护器件仍缺价，整组暂保留目标口径，下面的混合估算尚未计入这笔超支。

## 价格与采购量

[物料及来源](../hardware/sourcing/parts.csv)每行是一项或一套，qty 为单机用量，target_cny 是整行单机目标。tiers 用“起购量:单价”，按原币种记录，每颗计价。tiers 空白表示缺价。multiple 为已知采购倍数，未知按 1 估算。整机目标低于 400 元，含裸 PCB、电池及结构件，另算贴片加工、损耗、运费、模具和打样费。

在仓库根目录运行 [budget.py](../hardware/sourcing/budget.py)，只需 Python 3。

```sh
python3 hardware/sourcing/budget.py
python3 hardware/sourcing/budget.py --led 200 --backlight 250 --mah 4000
```

按 1、5、20、100 台分别计算，先满足起购量并向上取整到采购倍数，再选价格档，按台分摊。汇率假设 7.10，可用 `--usd` 改。价格取乐鑫样品参考价、LCSC 海外公开阶梯和嘉立创充电芯片页面，USB-C 取折前价。先看已知小计，再看缺价按目标代入的混合估算。样品价沿用于大批量仅作比较，未核库存、整包限制、结算税费或国内贴片可用性。

光边按一颗 [IS31FL3236A-QFLS2-TR](https://www.lcsc.com/product-image/C246443.html) 和十二颗 [Everlight 侧发光 RGB](https://www.lcsc.com/product-image/C311716.html) 计。两项目标合计仍为 11 元，分配为驱动 5 元、灯珠 6 元。单台试做须按 5 颗的倍数购入 15 颗灯。做 100 台时，驱动每颗 0.4704 美元，灯珠每颗 0.0657 美元，两项每台合计 8.94 元，导光件另计。

**按 100 台采购，混合估算为每台 490.10 元。** 34 项中有 20 项含参考价格，合计 291.10 元，余下 14 项按 199 元目标代入。其余项目不变时，屏幕必须低于约 74.98 元才能让整机低于 400 元。优先核实以下三项。

1. 屏幕。[鑫洪泰 TFT-H035A24WVIST6C40 图纸](https://cn.display-lcd.com/data/upload/admin/202503/67d7ee8ca4b0a.pdf)标称 55 × 93 × 5.61 mm，GT911、600 nit，480 × 800。按公差上限 55.2 × 93.2 × 5.91 mm 留位。[同系列电容版店铺](https://www.hothmi.com/product/3-5-high-brightness-tft-display-rgb-st7701s/) 10 件起 23.25 美元，作为筛选价。未确认全贴合、准确料号、日光可读性和 RGB565 接法。[800 nit 版](https://www.hotlcd.com/upload/download/TFT-H035A24_480x80.pdf)不含触控。
2. 存储。CSNP64GCR01-BOW 是 64 **Gbit**（8 GB），7×8.5 mm。第二版记录的单价已达 71.6 元，超过 20 元目标，未取得国内新报价。[嘉立创](https://jlcpcb.com/partdetail/Creat_StorageWorld-CSNP64GCR01BOW/C41380595)列为标准贴装、须 X 光。备选[瀚海微 HHW64GS90C-F2](https://www.hanhai-tech.com/product.html)为 9×12.5 mm，换料先重核封装、引脚及布局。
3. 电池。[Koosay 774475](https://koosay.com/pages/lipo-battery-models-58)目录标称 3.7 V、3520 mAh、44×75×7.7 mm。目录尺寸不能当装配上限。须确认带保护板及三线 NTC 的成品最大尺寸、线束极性、温阻曲线、充放电限制、允许膨胀空间和 MOQ。再按样品放电曲线核准电量计。

另有 [LP804070](https://www.lithiumbatteriescell.com/photo/lithiumbatteriescell/document/104537/LP804070%203.7v%203000mAh%2BNTC%20specification-2026.pdf#page=5) 3000 mAh，带保护板和 NTC，300 次循环后厚度上限 8.7 mm，可作结构样件候选，按 530 mW 只有 17.8 小时。774475 目录显示无库存，购买前核对 3.7 V 版本及完整电池包图纸。

## 功耗与验证

按导航平均负载估算，主控和手机链路 120 mW，LCD 接口与面板 40 mW，背光 140 mW，GNSS 80 mW，传感器中心 20 mW，顶部光边 100 mW，其他 30 mW。电芯标称能量按 85% 可用折算，包含转换损耗和余量。照明参数均为平均功耗。以 3520 mAh 候选电芯计算，平均 530 mW 对应约 20.89 小时。若光边均值从 100 mW 加到 200 mW，估算降至 17.57 小时。拿到电池端实测数据后直接积分，不重复扣转换损耗。

触控屏背光 12–13 V × 80 mA，即 960–1040 mW。140 mW 仅是预算。以普通 100 mW、高亮 600 mW 占 10% 的光边为例，平均为 150 mW。20 h 时背光仅余 113.5 mW，约相当于满载功率的 11%–12%，实际亮度待测。运行 `python3 hardware/sourcing/budget.py --led-high 600 --led-duty 10 --backlight 250` 可复现 16.04 h 和 4388 mAh 需求。600 mW 为压力测试假设。

- 验收用同一路线回放，屏幕自动亮度，双频定位、手机、传感器、地图及光边同时工作。记录环境照度、背光占空比、LED 动画和电池电压电流，实骑到关机再判断 20 h。
- [十二颗灯](design/light.md)共用 U21 的 36 路输出。按[驱动手册第 5、11 页](https://lumissil.com/assets/pdf/core/IS31FL3236A_DS.pdf)，R86 为 5.1 kΩ 时每路典型满量程约 14.9 mA。假设 VSYS 为 3.7 V、驱动静态电流取手册 3.3 kΩ 测试条件下的 9 mA，满电流档全白 PWM 255 时整段约 2.01 W。此为电气估算，低电压时恒流余量可能不足。100 mW 是含驱动的整段平均预算，对应约 27 mA，扣掉静态电流只余约 18 mA 供全部灯珠平均分配。中区常亮叠加转向和雷达时测峰值、温升、日光辨认和卫星信号变化。
- 换屏或电池后同步核价、复测功耗，检查电芯、排线及天线净空。未拿到实测前不能宣称符合续航、防水或日晒可读目标。

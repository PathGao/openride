# 硬件原型验证

**当前只支持设计核对，尚无可投产的主板或供 ESP32-S31 烧录的整机固件。** [主板说明](../hardware/mainboard/README.md)列出引脚与未决电路，[机械坐标](../hardware/mainboard/mechanical.json)由主板和外壳共用。[物料表](BOM.md)中的价格及功耗需要采购和真板验证。

## 本地复现

在仓库根目录执行。主板和选型使用 Python 3，外壳使用项目锁定的 uv 环境。生成步骤可能覆盖工程输出，改动前先核对本地差异。

```sh
python3 -B -m unittest discover -s hardware/mainboard
python3 -B hardware/mainboard/build.py
python3 -B hardware/mainboard/layout/plan.py
python3 -B hardware/sourcing/board_bom.py --check
python3 -B -m unittest discover -s hardware/sourcing
python3 -B hardware/sourcing/budget.py
bash hardware/enclosure/build.sh
```

1. **连接**　设计测试应拒绝错误供电、启动绑带冲突、光边缺灯和显示信号误接。重建后核对连接表与板框。[嘉立创 EDA 转换](../hardware/mainboard/README.md#嘉立创-eda-专业版评审)单独执行，生成成功不能代替 ERC、DRC 或回流路径检查。
2. **机械**　检查左右各两个侧键、底部斜面 K4、背面 USB-C 及顶部十二颗 LED 与天线的相对位置。用成品总成图检查盖板、实际显示区偏移、FPC、保护板和线束。打印实物后再验证插头插到底、按键行程及安装座承载。
3. **界面**　按[模拟器步骤](DEVELOPMENT.md#32-模拟器截图回放)检查 480×800 地图和转向页。模拟器不能验证屏幕初始化、持续刷屏功耗及正午可读性。
4. **成本**　默认预算仍有缺价项，预期报告缺口。以实际批量报价替换目标后再核对每台物料能否低于 400 元。

下一步见[实物验收](DEVKIT-TEST.md)及[投产条件](JLCPCB.md)。早期[思澈接线和结构](https://github.com/PathGao/openride/blob/38c76fa/docs/PROTOTYPE.md)、[第二版主板](https://github.com/PathGao/openride/tree/38c76fa/hardware/mainboard-v2)和[旧外壳工作台](https://github.com/PathGao/openride/tree/38c76fa/hardware/enclosure/studio)仅供历史追溯。

## 光边与天线

![灯位和天线投影](images/led-coverage.png)

图中 1–12 对应固件 LED0–11。灯体光轴按目标方向投到[透光件中心线](../hardware/enclosure/light.json)，相邻投影间距 7.06–8.07 mm。旧效果图仅表达亮区。须核对灯珠出光面、焊盘方向、侧入光转向正面的导光结构、遮光及扩散。装罩后固定曝光分段采样，比较同一颜色下两侧末端、转角、直段的峰谷亮度。环境光传感器 U32 靠近左边，需遮光并在灯灭时采样。

光边块和机身沿距顶部 26 mm 的平面切分。以 18 × 18 × 5 mm 陶瓷天线的最大外形 18.5 × 18.5 × 5.25 mm为校核包络，中心位于机身中线左侧 7 mm、距顶边 16 mm。心情件须覆盖 20 × 20 mm 投影。装配检查只验证几何，实际需复核卡扣、公差、密封和装上心情件前后的双频接收性能。

## 背面 USB-C 评审

![支架和插头的投影对比](images/usb-review.png)

上图是早期方向比较。现用 `openride-v3.step` 和 `usb-plugged.step` 分别检查合盖、插线。背视向右 18 mm，距底边 14.5 mm。板面距背壳 12.3 mm，GT-USB-9069B 高 10.2 mm，到底后包胶离口 1.5 mm，平壳挡住 0.6 mm。外壳开 1.5 mm 深的 10 × 15 mm 沉台，内侧加厚到 3.1 mm。包胶端面轴向余量 0.9 mm，实心包络最近距离约 0.88 mm。插口宽度 3.16 mm 为按图估算，胶盖仅占位，无铰链、密封圈和装配公差。

24 mm 支臂与 8 × 12 mm 直插头的侧向净空 2 mm，30 mm 支臂干涉。优先取下充电。新壳按 44 × 79 × 9.1 mm 电池包络验算，壳内仅余 1 mm 到 PCB，电池上方须单独限高。未计线束、焊点和支架扫掠。

制板前核对立式母座高度、焊脚和外壳固定脚，确认正反插均能充电及传输。用实物检查密封、最大插头、车把净空与旋锁全行程，分别记录盖合装车和装车后插线的结果。一次评审可先做 30 次装卸筛查，寿命与防水须另测。当前无湿态检测证据。

## ESP32-S31 板级自检

用 ESP-IDF v6.1.1，目标 esp32s31、16 MB Flash，日志 UART0（GPIO58 TX、GPIO59 RX，115200）。J1 是 USB OTG。此工程只测 I²C 探测和灯光，不能运行导航。默认构建不写寄存器。

在已激活 ESP-IDF 的终端执行以下命令。两个配置各用自己的 sdkconfig，避免误把主动点灯选项留在探测版。

```sh
cd firmware/port/s31
idf.py -B build/probe -DSDKCONFIG="$PWD/build/probe/sdkconfig" -DIDF_TARGET=esp32s31 build
mkdir -p build/led
echo CONFIG_OPENRIDE_LED_TEST=y > build/led.defaults
idf.py -B build/led -DSDKCONFIG="$PWD/build/led/sdkconfig" -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;$PWD/build/led.defaults" -DIDF_TARGET=esp32s31 build
```

1. 探测版应报告扩展器 0x20 和驱动器 0x3C 的应答状态。使能线 SDB 被下拉时，驱动器可能不应答。0x20 缺失应先检查供电、上拉和地址。
2. 确认上电时序、灯珠限流和总线地址后，冷启动主动版。从左竖边开始，沿光边至右竖边，12 颗灯分别以红、绿、蓝各亮约 300 ms，随后全灭。核实实际发光、关断电流和使能脚。写入成功仅代表控制命令已发送。
3. 若关断失败，断开电源检查 I²C 和 SDB。宿主测试注入通信故障，不覆盖短路、真实电流或温升。

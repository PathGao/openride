# 开发板测试步骤

开发板 2026-12-01 起是 SF32LB57-DevKit-LCD 的 57G 版（16 MB NOR + 16 MB PSRAM，SDK 板级 `sf32lb57-lcd_n16r16_qspi`）。板上就是主板要用的模组 SF32LB57-MOD-WF，模组里的 AIC8800 Wi-Fi 能直接测（W1）。T1–T9 原先按 SF32LB52-DevKit-LCD-1-A128R16 写，命令和 T6、T8 的接线已改成 57 板。到手后按 T1–T9、W1 测。每项写命令、看什么、怎样算通过。硬件背景在 PROTOTYPE 第 6 节，固件构建在 FIRMWARE 第 1、5.6 节。T10–T12 留给 v0.1 板，对应 PROTOTYPE 第 7 节回板测试的第 2–4 项（SD NAND 启动、充电与电量计、U 盘模式下的数据盘）：回板前把命令写进本文，那三项改成引用本文。v0.1 的其余测试只在 PROTOTYPE 第 7 节。别的文档引用这里的测试写「DEVKIT-TEST T9」，和 PROTOCOL §16 的待核项 T10–T12 不是一回事。

2026-12-01 时板子还没到，下面的命令都没在真板上跑过。每项「现状」写明固件缺什么，缺的部分要先写完才能测完。

## 0. 准备

硬件（BOM「原型阶段」）：开发板、两根能传数据的 USB-C 线、一张 32 GB 以内的 microSD 卡（FAT32）。T6、T7 还要开发板桥接板、屏转接板（a28 或 a35）、对应的屏样品和 40P 0.5 mm 同向排线（PROTOTYPE 6.3 节，JLCPCB.md）。T8、T9 还要 GNSS 评估板、IMU 和气压计小板、杜邦线（PROTOTYPE 6.4 节）。

两根线都接电脑：

| 开发板的口 | 用途 | 电脑上看到 |
|---|---|---|
| USB 转串口那个口 | 烧录、看日志 | 一个 COM 口（下文记作 `COM_LOG`） |
| 芯片全速 USB 那个口 | 画面镜像和键盘（默认编译），或 U 盘（`OPENRIDE_USB_MSC` 编译） | 一个 COM 口（`COM_USB`）或一个可移动磁盘 |

在设备管理器的「端口」里看这两个 COM 号，拔插一根线看哪个消失就知道是哪个。

软件，每个新终端一次：

```powershell
# PowerShell：固件构建、烧录、串口日志
. D:\Code_Projects\openride\.toolchain\sifli\env.ps1
```

```bash
# Git Bash：模拟器和电脑端查看程序
. /d/Code_Projects/openride/.toolchain/env.sh
cmake -S firmware/sim -B firmware/build/sim -G Ninja -DCMAKE_C_COMPILER=clang
cmake --build firmware/build/sim
```

以下命令都在仓库根目录跑。

**编译和烧录**（PowerShell）：

```powershell
cd firmware\project
scons --board=sf32lb57-lcd_n16r16_qspi -j8
.\build_sf32lb57-lcd_n16r16_qspi_hcpu\uart_download.bat
```

`uart_download.bat` 问串口号时输入 `COM_LOG` 的数字（COM7 就输 7）。SDK 文档建议先按开发板的复位键，2 秒内按回车开始下载（SDK `docs/source/zh_CN/quickstart/build.md`）。

**看日志**（PowerShell，另开一个终端，激活 env.ps1 后的 Python 带 pyserial 3.5）：

```powershell
python -m serial.tools.miniterm COM7 1000000
```

1000000 是 SDK 默认的控制台波特率（`RT_SERIAL_DEFAULT_BAUDRATE`，在 SDK hello_world 的构建配置里核过，本项目的配置没另设）。烧录前关掉 miniterm，两者不能同时占用 `COM_LOG`。按 Ctrl+] 退出 miniterm。

**改编译选项**：在 `firmware/project/proj.conf` 里加或改一行，再重新 `scons`。选项表见 FIRMWARE 1.2 节。开发板覆盖配置 `firmware/project/sf32lb57-lcd_n16r16_qspi_hcpu/proj.conf`（52 板是 `sf32lb52-lcd_a128r16_hcpu/`）最后叠加，里面已写的项（如 `BSP_USING_LCD`、Wi-Fi 那几行）只能在它里面改（T6）。

## T1 编译、烧录、启动日志

| | |
|---|---|
| 命令 | 上面的编译、烧录，然后开 miniterm，按复位键 |
| 看什么 | 日志里依次有 `SFBL`（启动 ROM）、`openride firmware`、`fs: data disk found` 或 `missing`、`ble: init 0`、`gnss: replay source only` |
| 通过 | 编译无错，烧录脚本报成功，复位后出现 `openride firmware`，之后 1 分钟内没有 `wdt_mon: ... stuck` 和断言 |
| 现状 | 2026-12-03 上板通过。`sens` 线程 2 KB 栈上的 896 B IMU 缓冲在 I2C 报错路径栈溢出，表现为启动断言 `output_lock`，缓冲改成 static 后通过。`SFBL` 这一行来自 PROTOTYPE 3.1 节的推断，看不到也不算失败，以 `openride firmware` 为准 |

## T2 无屏运行：画面镜像和键盘

| | |
|---|---|
| 命令 | 默认编译（`OPENRIDE_USB_MSC` 关）烧进去。Git Bash：`firmware/build/sim/frame_viewer/frame_viewer.exe COM8`（`COM_USB` 的号） |
| 看什么 | 窗口里出现码表开机页，然后进骑行页。按 ↓/S 翻页、Esc/Q 打开快捷菜单、Enter 开始记录、←/X 是 K5（默认短按电子车铃，日志里不记） |
| 对照 | 同一页和模拟器比：`firmware/build/sim/openride_sim.exe` 开窗口，或看 `firmware/sim/screenshots/` 里同名截图 |
| 通过 | 每页的布局、文字和模拟器一致；5 个键都有反应；连续翻页 5 分钟画面不卡死、不花屏。记下大致帧率（查看程序不显示帧率，连续翻页时数，FIRMWARE 5.6 节估约 6 帧/秒） |
| 现状 | 2026-12-03 上板通过：快捷菜单、开始记录正常；连续翻页 5 分钟共 460 次，约 3.4 帧/秒，两帧最长间隔 0.3 s，没有错帧。K5 车铃没验证：开发板没有扬声器（`audio: speaker 0`），日志也不记 |

## T3 ePicasso 旋转耗时

| | |
|---|---|
| 命令 | 要先写：`hal_compose` 的 ePicasso 实现（FIRMWARE W2）和一个计时命令，把一张 544×544 RGB565 测试图按 0°、17°、45°、90°、133° 旋转到 288×344 的视图（240×320 地图区加平移余量），再把视图 0° 拷到帧缓冲，各 100 次，打印平均和最大耗时 |
| 看什么 | 日志里每个角度的耗时；同时用 T2 的查看程序看旋转后的图没有错位、缺角 |
| 通过 | 任意角旋转小于 1.2 s 的间隔里能容下（Helm One 在 52 上约 0.55 百万像素/秒，这个尺寸约 180 ms，MAPFORMAT 7.6）；0° 拷贝每帧小于 10 ms（目标值，推测）。送屏时间另算，8080 约 11 ms。结果回填 MAPFORMAT M6 |
| 现状 | ePicasso 实现没写。软件双线性旋转（`hal/hal_compose_sw.c`）的对照 2026-12-03 量过，命令 `bench_rotate [次数]`（`port/sifli/bench.c`）：544×544 到 288×344，各角度平均 91~100 ms，最大 129 ms，在 1.2 s 内；0° 拷贝到 240×320 也走双线性，平均 71 ms，最大 100 ms，超过 10 ms 的目标 |

## T4 TF 卡数据盘和 U 盘模式

| | |
|---|---|
| 命令 | ① 卡在电脑上格式化成 FAT32，插开发板卡座。默认编译，开 miniterm 复位。② 在 T2 的查看程序里按 Enter 开始记录，骑行页跑 10 分钟（可加 `--nmea` 回放），暂停后按 ▼ 结束。③ `proj.conf` 加 `CONFIG_OPENRIDE_USB_MSC=y` 重新编译烧录，`COM_USB` 那根线插电脑 |
| 看什么 | ① 日志 `fs: data disk found, N blocks`、`fs: mount ok`。③ 电脑出现可移动磁盘，打开能看到 FIRMWARE §9.1 的目录。往里拷一个 100 MB 文件、再拷回来，各记时间；电脑上弹出后拔线，日志里有重新挂载 |
| 通过 | 挂载成功；电脑能读写，拷贝不报错，拷回的文件和原文件哈希一致（PowerShell `Get-FileHash`）；记下读写速度（MB/s），作为大地图包走 U 盘还是 BLE 的依据 |
| 现状 | 2026-12-03 上板：① 1.86 GB FAT32 卡挂载正常。原来 `block.c` 一直开着 `sd0`，SDK 把它注册成独占设备，`dfs_mount` 打不开，报存储故障；已改成只在读写前后开关。③ 电脑认出可移动磁盘，100 MB 拷入拷回哈希一致；读 0.64 MB/s，写 0.41 MB/s，写卡约占一半时间（每次 4 KB）。电脑熄屏进入现代待机时，Windows 会移除这个 USB 设备（系统日志 USBHUB3 事件 196、205），写入停住，整次降到 0.03~0.08 MB/s。挂载后不建 §9.1 的目录（机上格式化见 ROADMAP 19）。电脑上弹出后码表重新挂载成功，但不拔线时电脑几秒后又认出这个盘，码表再进 U 盘模式。FIT 写入（FIRMWARE W7）没接，`rec` 收到保存直接回「保存完成」，所以第 ② 步现在不会产生 FIT 文件，「写 FIT 不丢数据」要等 W7 |

## T5 BLE：手机和传感器同时连

| | |
|---|---|
| 命令 | 默认编译。手机装 nRF Connect 一类的 BLE 调试 App，扫描名为 `OpenRide` 的设备并连接。同时打开心率带、功率计、速度踏频，靠近开发板 |
| 看什么 | 手机能连上并看到 OpenRide 服务（PROTOCOL 第 3 节）；T2 查看程序里的传感器页上，三个传感器显示实时值；日志里没有反复断开 |
| 通过 | 手机加三个传感器同时连 30 分钟不掉线；记下控制器最多能同时连几个（`CONFIG_BT_MAX_CONN=5`，实际能到几个文档没写），回填 PROTOCOL §16 T12 |
| 现状 | 2026-12-03 手机部分通过（Android，nRF Connect）：看到 OpenRide 服务；数字比较配对两边 6 位数一致，链路到 L4；连续连接约 25 分钟不掉线；开发板重启后不重新配对就回到 L4。修了两处：没注册 `passkey_display` 时主机栈按 NoInputNoOutput 声明，配对报 AUTH_REQUIREMENT；手机绑定原来只在 RAM，现在开 `CONFIG_BT_SETTINGS` 存进 SDK 的 `KVDB_BLE` 区。「配对手机」菜单和确认键没写，Shell 里用 `ble_pair` 打开配对窗口、`ble_confirm 1` 确认。传感器同时连和连接数上限没测（手边没有传感器），传感器配对记录没存（按种类区分）。推图吞吐要 App 的 BLE 传输（ANDROID M3） |

## T6 真屏：经屏幕转接板点亮

前提：屏规格书到手、转接板按规格书改完并贴好（JLCPCB.md 第 1、2 节）。

| | |
|---|---|
| 命令 | 断电接线：开发板 FPC1（40P）↔ 40P 同向排线 ↔ 桥接板 J2；屏转接板（a28 或 a35）扣在桥接板的屏座 J1 上；屏 FPC 插转接板。背光亮度经桥接板接开发板 PA11，不用另接杜邦线；屏复位、触摸复位走开发板的 AW9523B（PROTOTYPE 6.3 节）。8080 引脚矩阵按 PROTOTYPE 6.3 节配：a35 可以 16 位，a28 只有 8 位（DB0–DB7）。在开发板覆盖配置 `firmware/project/sf32lb57-lcd_n16r16_qspi_hcpu/proj.conf` 里把 `# CONFIG_BSP_USING_LCD is not set` 改成 `CONFIG_BSP_USING_LCD=y`，再加 `CONFIG_LCD_USING_ST7789_240x320_DBI=y`、`CONFIG_OPENRIDE_DISPLAY_LCD=y`，重新编译烧录。这三行要写在这个文件里：SDK 最后叠加它，写在工程 `proj.conf` 里的 `BSP_USING_LCD` 会被它关掉（2026-12-01 用 SDK 的 kconfig.py 核过） |
| 看什么 | 屏上显示和 T2 一样的画面；背光 PWM 占空比从 10% 往上调，用万用表串在转接板背光回路量电流；拿到阳光下关背光看彩色地图页；有示波器时量 WR 脚的频率，HCLK 换档后再量一次，看分频有没有重算（PROTOTYPE U13） |
| 通过 | 能显示、能刷新、颜色和模拟器一致（不偏色、不反色）；背光电流随占空比变，最大约 20 mA（a28，6 串）或约 118 mA（a35，6 并）（PROTOTYPE 3.4 节）；读 PA28 的 LCD_ID 能分出是哪块转接板；关背光时阳光下能看清地图页的路线和路名 |
| 现状 | 驱动走 SDK 的 ST7789 DBI，默认 12 MHz，要改成 14.12 MHz（FIRMWARE 1.4 节，W10，要复制驱动或打补丁，没做）。读屏 ID 的代码没写。开发板 5 V 能给多少电流没查到（PROTOTYPE U27），先用低占空比 |

## T7 低温：-20 °C

前提：T6 通过。

| | |
|---|---|
| 命令 | 开发板 + 转接板 + 屏一起放进冷柜，屏朝玻璃门或用延长排线把屏放在门口能看到的位置。降到 -20 °C 停 30 分钟，在查看程序里切到地图页，连按 ▲▼ 翻页 |
| 看什么 | 屏的响应速度、地图旋转和翻页时的拖影；日志里有没有复位 |
| 通过 | 不复位、能显示。拖影程度记录下来（拍视频），据此决定低温时要不要降帧率，这项没有硬门限 |
| 现状 | 依赖 T6 |

## T8 GNSS、IMU、气压计模块

前提：模块到手（v0.1 定型前买，BOM 原型表）。

| | |
|---|---|
| 命令 | 要先做：选两个空闲的 40P 排针脚给 GNSS 串口、一个给 1PPS（PROTOTYPE 6.4 节），在板级代码里设引脚复用；`proj.conf` 打开对应 UART（开发板的 I2C 在 PA22/PA23，Wiki57 模组表），设 `CONFIG_OPENRIDE_GNSS_UART="uart2"`（按实际设备名）。杜邦线接好，电平按 PROTOTYPE 2.6 节（评估板的 UART 有没有电平转换见 U4）。带到室外开阔处，复位 |
| 看什么 | 日志 `gnss: uart2`（不是 `replay source only`）；`sens: imu 1 baro 1 ...`（芯片 ID 探测成功）；定位后 T2 查看程序的状态栏定位图标变黑；摇动 IMU 能把熄屏的板子唤醒 |
| 通过 | 10 分钟内定位；NMEA 里同时有 GPS 和北斗、双频（L1/B1I + L5/B2a）的卫星；IMU、气压计 ID 都读到；运动能唤醒 |
| 现状 | `nmea` 解析和 `gnss` 线程已写；引脚复用和 UART 配置没加；1PPS 打时间戳、IMU FIFO、气压读数、运动唤醒都没写（`port/sifli/gnss.c`、`i2c_sensors.c` 的注释） |

## T9 屏开关对 GNSS C/N0 的影响

前提：T6、T8 通过。

| | |
|---|---|
| 命令 | 室外固定位置，GNSS 定位 5 分钟后：屏和背光关 2 分钟，开着跑地图页 2 分钟，各记一次每颗星的 C/N0（载噪比，NMEA 的 GSV 语句） |
| 看什么 | 同一颗星开屏和关屏的 C/N0 差，分 L1 和 L5 看 |
| 通过 | 差值小于 2 dB（经验值，PROTOTYPE 第 4 节）。不达标就调 8080 时钟和走线；飞线下的结果不代表 PCB，只作参考 |
| 现状 | 依赖 T6、T8。逐星提取 C/N0 的脚本没写 |

## W1 Wi-Fi：上电、连 AP、断电、再上电

前提：T1 通过。手边有一个 2.4 GHz 的 AP（手机热点也行）。

| | |
|---|---|
| 命令 | 57 默认编译就带 Wi-Fi（FIRMWARE 8.3 节）。开 miniterm，复位。在 Shell 里输 `wifi_ap <ssid> <密码>`，再输 `wifi_sync 1`。等日志停下后再输一次 `wifi_sync 1`。最后输 `wifi_sync 1` 后马上开始记录（按键经 T2 的画面镜像），看 Wi-Fi 是否先断电 |
| 看什么 | 开机：`wifi: AIC8800 (SDIO)`；驱动日志里 `CHIP MATCH`、`sub_id`、固件 `fw_id`（驱动 README 1.4 节），之后没有 `driver did not start at boot`。第一次 `wifi_sync 1`：`AIC-STA: conn`、DHCP 拿到 IP，然后 `wifi: map pack download not written yet`、`wifi: jobs 0x1 did not finish`。第二次同样能连上（这一步测断电再上电后 SDIO 能否重新识别）。开始记录时：日志里 PD 的断电在 GNSS 上电之前 |
| 通过 | 两次都拿到 IP，没有 `malloc fail`、`sdio rx buf alloc fail`、CMD52 超时；记录中输 `wifi_sync 1` 不上电，保存骑行以后才上电 |
| 现状 | 2026-12-03 上板：驱动加载、扫描（2.4 和 5 GHz）、连 AP、DHCP 拿 IP 都通过，不断电时连续两次成功。热点名区分大小写。修了三处：开机时 SDIO 卡还没识别完就打开驱动，改成先等芯片 ID；PSRAM 堆没加进系统堆，`rt_malloc` 用不到；驱动的 `sdio_pwrctl`、`cli_cmd` 两个线程 1 KB 栈第一次断电时用到 98 % 和 95 %，改成 2 KB。PD 断电后再上电原来 SDIO CMD52 超时、驱动起不来（FIRMWARE 8.3 节预计的风险），改成上电前丢掉旧卡、让 MMC 核心重新枚举，再走驱动的 OPEN；改后 5 次断电再上电都重新识别，热点开着的 3 次都连上 AP 拿到 IP。每次断电再上电系统堆（`list_mem` 的 actual used）多用 88 B，PSRAM 不变：SDK 的 `sdio_read_cis` 读到 MANFID、FUNCE、VERS_1 三类 tuple 时既不挂链也不释放，每次枚举都漏。已提给上游（OpenSiFli/SiFli-SDK#274），板上打补丁后不再增长。任务内容（地图包、上传、OTA）没写，连上 AP 后回不成是预期。断电后的电流没量 |

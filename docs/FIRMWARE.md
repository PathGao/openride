# 固件架构（SF32LB57X）

> 本文描述保留的思澈移植层及共用固件。文中的 PROTOTYPE 与 DEVKIT-TEST 编号均指[旧主板记录](https://github.com/PathGao/openride/blob/38c76fa/docs/PROTOTYPE.md)和[思澈测试](https://github.com/PathGao/openride/blob/38c76fa/docs/DEVKIT-TEST.md)。[新主板](../hardware/mainboard/)不能使用思澈固件。

2026-11-30 起草。2026-12-01 主控换成 SF32LB57X（用户定，`SF32LB57GYD7N6`：QFN80，合封 16 MB NOR + 16 MB OPI-PSRAM，3.3 V 单电源）：程序、设置和升级的两个槽都在合封 NOR 上，焊死的 SD NAND（4 线 SDIO）只做数据盘。下文写到 52 的地方，除注明「52 开发板」外都是换芯片前的记录。芯片事实的出处见 [历史调研·sf32lb52](https://github.com/PathGao/openride/blob/38c76fa/docs/research/sf32lb52.md)，思澈硬件接法见 [原型接线记录](https://github.com/PathGao/openride/blob/38c76fa/docs/PROTOTYPE.md)，链路契约见 [PROTOCOL.md](PROTOCOL.md)，矢量地图见 [MAPFORMAT.md](MAPFORMAT.md)，界面状态和按键见 [design/ui.md](design/ui.md)。本文和这几份冲突时，链路行为以 PROTOCOL 为准，用户可见行为以 ui.md 为准，本文只定它们没定的部分。对不上的地方列在第 20 节。标「推测」的没有原文或实测。带 Q 编号的等用户决定（第 18 节），每项都附了建议，没定之前按建议做。

**怎么用本文**：实现时从第 17 节「第一批要写的模块」按 W1→W8 的顺序做，每个模块回到对应章节看规则。第 3.2 节的四条规则、第 2 节的命名规则对所有模块都适用。

## 0. 术语

本文反复出现、实现前要先懂的词：

| 词 | 意思 |
|---|---|
| HCPU / LCPU | 芯片里的大核和小核。大核跑本项目全部代码，小核只跑原厂的 BLE 控制器。57X 还有第二颗大核 ACPU，本项目不用 |
| PSRAM | 芯片合封的 16 MB 内存，掉电丢失。放帧缓冲、地图缓冲、LVGL 堆这类大块数据 |
| NOR | 57X 合封的 16 MB NOR 闪存。程序直接在上面执行（XIP），还放两个固件槽、设置、启动记录（第 10.1 节） |
| SD NAND | 焊在板上的 8 GB 闪存，对外是标准 SD 接口。57X 上整片都是 FAT32 数据盘（第 10.1 节） |
| 数据盘 | SD NAND 上的 FAT32 分区，U 盘模式时交给电脑的就是它。开发板上是 TF 卡 |
| ePicasso | 芯片里的 2D 图形加速器，能把一张图按 0.1° 步长旋转并叠加到另一张上；缩放能不能用待核（ui.md 3.2 断开时的缩放一行） |
| LCDC、8080 | 芯片的屏幕控制器；8080 是它和屏之间的 8 位并行总线 |
| GRAM | 屏自带的显存。送一次画面后屏自己维持显示，主控不用一直送 |
| DMA、FIFO | DMA 是不经 CPU 搬数据的硬件；FIFO 是传感器里攒数据的队列，CPU 一次批量读走 |
| 唯一写者 | 一份共享数据只允许一个线程写，别的线程只读它发布的副本（第 3.2 节） |
| 关调度 | `rt_enter_critical()`：暂停线程切换（中断照常），保证一小段拷贝不被别的线程打断 |
| 边沿事件 | 只发生一次的通知（如「USB 配置完成」），错过就不会再来，所以不能丢弃，要记下来晚点处理 |
| 状态 × 事件表 | 每个状态遇到每个事件怎么办逐格写明；「不可达」表示这个组合不会出现，代码里断言 |
| 代号核对 | 异步结果回来时，核对出发时记下的编号（帧号、视图代号）是否还是当前的，不是就丢弃 |
| 纯逻辑 / `core/` | 不碰硬件、不调 RTOS 的代码，能在 PC 上编译测试 |

## 1. 工具链与 SDK

| 项目 | 值 |
|---|---|
| SDK | OpenSiFli/SiFli-SDK `release/v2.5`，`version.txt` = v2.5.2，提交 `99eaaa97`（2026-11-27） |
| RTOS | SDK 自带 RT-Thread，`rtdef.h` 版本 3.1.3（老版本，API 以 SDK 里的为准） |
| 编译器 | arm-none-eabi-gcc 14.2.1（SDK 安装脚本下载） |
| 构建 | SCons + Kconfig，`scons --board=<板名> -j8`；自定义板用 `--board_search_path` 指到仓库内目录 |
| 自带的库 | LVGL v8.3.1 和 v9.4.0、nanopb 0.4.6（只有运行时 `pb_*.c`，没有生成器 `nanopb_generator.py`）、CherryUSB 1.6.0、elm FatFs（经 RT-Thread DFS）、CmBacktrace v1.3.0、FlashDB、lz4、Zephyr 蓝牙主机（ZBT，在蓝牙子模块 `middleware/bluetooth/zephyr_bt`） |
| 下载工具 | sftool 0.2.5（同一安装脚本） |

### 1.1 安装位置

全部在 `D:\Code_Projects\openride\.toolchain\sifli\`（`.toolchain/` 已在 `.gitignore`）：

```
.toolchain\sifli\
  SiFli-SDK\      SDK 源码（浅克隆，含两个子模块）
  tools\          编译器、cmake、ninja、sftool、Python 虚拟环境、Conan 主目录（SIFLI_SDK_TOOLS_PATH）
  uv-cache\       uv 下载缓存（UV_CACHE_DIR）
  uv-python\      uv 管理的 Python 3.13（UV_PYTHON_INSTALL_DIR）
  env.ps1         激活脚本
```

- 用户主目录下没有生成 `~/.sifli`、`~/.conan2`。
- 例外：`uv` 本身是机器上已经装好的（WinGet），没有另装。导出脚本每次在 `%TEMP%\sifli-sdk-export\` 写一个临时 ps1，这是 SDK 写死的。
- SDK 的安装、导出脚本只支持 PowerShell，所以激活脚本是 `env.ps1`，不是 `env.sh`。
- `env.ps1` 必须保持纯 ASCII：Windows PowerShell 5.1 把无 BOM 的文件按 GBK 读，中文注释会吞掉换行，导致后面的赋值被当成注释（本次踩到过）。

### 1.2 用法

```powershell
. D:\Code_Projects\openride\.toolchain\sifli\env.ps1        # 每个新终端一次
cd D:\Code_Projects\openride\.toolchain\sifli\SiFli-SDK\example\get-started\hello_world\rtt\project
scons --board=sf32lb52-lcd_a128r16 -j8
```

本项目的工程（2026-12-01 建）：

```powershell
. D:\Code_Projects\openride\.toolchain\sifli\env.ps1
cd firmware\project
scons --board=sf32lb52-lcd_a128r16 -j8
```

产物在 `firmware\project\build_sf32lb52-lcd_a128r16_hcpu\`：`output\main.bin`（约 3.4 MB：两种屏的字库都编进去了，52 只用 240×320 那套）、`bootloader\`、`lcpu\`、`ftab.bin`，烧录用同目录的 `uart_download.bat`：它问串口号，再用 sftool 经开发板的 USB 转串口写入（步骤见 DEVKIT-TEST.md 第 0 节）。同目录的 `download.bat` 走 J-Link，开发板用不上。开发板是 DevKit-LCD-1-A128R16，板级配置 `sf32lb52-lcd_a128r16`（2026-11-30 定，只用这一块）。

**SF32LB57X（2026-12-01 起的主目标）**：

```powershell
. D:\Code_Projects\openride\.toolchain\sifli\env.ps1
cd firmware\project
scons --board=sf32lb57-lcd_n16r16_qspi -j8
```

- 板级目标取 SDK 的 `sf32lb57-lcd_n16r16_qspi`（SF32LB57-DevKit-LCD 的 16 MB NOR + 16 MB PSRAM 版，芯片正是 `SF32LB57GYD7N6`）。SDK v2.5.2 已支持 57X，不用升级。
- 项目覆盖在 `firmware/project/sf32lb57-lcd_n16r16_qspi_hcpu/`：`proj.conf` 关掉开发板的 CO5300 屏和触摸，打开 SDMMC1（数据盘），`ptab.json` 是本项目的分区表（第 10.1 节），SDK 按板名找到这个目录，整份替换板级的分区表。
- 产物在 `build_sf32lb57-lcd_n16r16_qspi_hcpu\`：`main.bin`、`bootloader\bootloader.bin`、`ftab\ftab.bin`，`sftool_param.json` 写明烧录地址（ftab 0x12000000、bootloader 0x12010000、主程序 0x12020000），烧录用同目录的 `uart_download.bat`。
- BLE：57 的 LCPU 补丁是 SDK 的 `drivers/cmsis/sf32lb57x/lcpu_patch.c`，由板级 `BSP_USING_LCPU_PATCH` 编进 HCPU 镜像，开机时装进小核，和 52 一样不另编 LCPU 工程。ZBT 主机栈照编进 HCPU（`ZBT=1`），57 上没有现成的 ZBT 例程。
- 自绘板 v0.1 的板级目录还没建：pinmux 和电源控制用 SDK 开发板的 `sf32lb57-lcd_base`，本项目自己的外设引脚走 `port/sifli/board_pins.def`（第 4.1 节）。原理图定了以后再建自己的板级目录。

52 开发板（DevKit-LCD-1-A128R16，`sf32lb52-lcd_a128r16`）照旧能编，用来在手上这块板子上跑镜像和 USB 画面镜像；它只按 240×320 排版（LVGL 堆 2 MB，PSRAM 数据区放不下更多）。

工程选项（`firmware/project/Kconfig.proj`，在 `proj.conf` 里改）：

| 选项 | 默认 | 作用 |
|---|---|---|
| `OPENRIDE_USB_MSC` | 关 | 开：USB 是 U 盘，画面镜像关掉 |
| `OPENRIDE_DISPLAY_LCD` | 关 | 开：画面送真屏。57：`port/sifli/display_panel.c` 读屏型号识别脚，驱动 ST7789 或 ST7365（第 5.1 节）。52 开发板：SDK 的 ST7789 驱动，覆盖配置 `sf32lb52-lcd_a128r16_hcpu/proj.conf` 里还要打开 `BSP_USING_LCD`、选 `LCD_USING_ST7789_240x320_DBI`（写在工程 `proj.conf` 里会被覆盖配置关掉，DEVKIT-TEST T6） |
| `OPENRIDE_MIRROR_320X480` | 关 | 只在 57、没开真屏时有：USB 画面镜像按 3.5 寸 320×480 排版 |
| `OPENRIDE_GNSS_UART` | 空 | GNSS 接收机的串口设备名；空表示只用回放源 |
| `OPENRIDE_HUB_UART` | 空 | 传感器中心（nRF54L）的串口设备名；空表示没有中心，`hub` 线程不给它上电 |
| `OPENRIDE_BLE_SENSORS_57X` | 关 | 蓝牙传感器由谁连（第 8.1 节）。关：传感器中心连 ANT+ 和蓝牙传感器，57X 的蓝牙只连手机。开：57X 自己扫描、连接蓝牙传感器（`port/sifli/ble_zbt.c` 的中心角色），下发给中心的名单只含 ANT+ 设备 |
| `OPENRIDE_PRODUCT_BOARD` | 关 | 开：板上该有的器件都在，开机自检把不应答的报成故障（第 13.2 节）。开发板上不开：那些器件是没有，不是坏了 |

52 上 `OPENRIDE_USB_MSC`、`OPENRIDE_DISPLAY_LCD`、`OPENRIDE_GNSS_UART` 一起打开的组合编译通过过（2026-12-01）。57 上 `OPENRIDE_DISPLAY_LCD`、`OPENRIDE_PRODUCT_BOARD`、`OPENRIDE_GNSS_UART="uart2"` 一起打开也编译通过（2026-12-01）。57 的 Wi-Fi 不是工程选项：覆盖配置 `sf32lb57-lcd_n16r16_qspi_hcpu/proj.conf` 打开 SDK 的 AIC8800 驱动（第 8.3 节），52 不带 Wi-Fi，`hal_wifi_open` 回 false。

重新安装（换机器）：先 `. env.ps1`（此时只设变量），再进 `SiFli-SDK` 运行 `.\install.ps1`。

### 1.3 已验证编译通过的示例

| 示例 | 板 | 结果 |
|---|---|---|
| `example/get-started/hello_world/rtt` | `sf32lb52-nano_n16r16`（Nano-R16N16，目标芯片） | 通过，镜像 297 696 B，RAM 用 55 908 / 523 264 B |
| `example/multimedia/lvgl/lvgl_v9_examples` | `sf32lb52-nano_n16r16` | 通过，镜像 845 484 B |
| `example/cherryusb/device/msc/sdcard_disk` | `sf32lb52-lcd_n16r8`（DevKit-LCD，SPI TF 卡） | 通过，镜像 350 700 B |
| `example/zbt/central_multilink` | `sf32lb52-nano_n16r16` | 通过（日志 `.toolchain\sifli\build-zbt-multilink.log`）。同时编出 bootloader 和 LCPU 子工程 `lcpu.elf`。`main.map` 里有 `zephyr_bt/host/*.o`，`lcpu.map` 里没有 |
| `example/zbt/central_multilink` | `sf32lb52-lcd_a128r16` | 通过，镜像 531 224 B（2026-12-01） |
| 本项目 `firmware/project` | `sf32lb52-lcd_a128r16` | 通过，`output/main.bin` 1 815 000 B，SRAM 用 197 716 / 523 264 B，PSRAM 数据区用 2.6 MB（LVGL 堆 2 MB、矢量画布 512 KB、发送队列 53 KB）（2026-12-01） |
| 本项目 `firmware/project`（两套字库） | `sf32lb52-lcd_a128r16` | 通过，`output/main.bin` 3 404 320 B，SRAM 用 307 712 / 523 264 B（2026-12-01，换 57 那一轮之后） |
| 本项目 `firmware/project`（两种屏、两套字库） | `sf32lb57-lcd_n16r16_qspi` | 通过，`main.bin` 3 362 540 B（槽 5 MB），HCPU RAM 用 355 824 / 457 728 B（2026-12-01）。镜像变大主要是 320×480 的字库（第 5.1 节） |
| 本项目 `firmware/project`（加 AIC8800 Wi-Fi、lwIP） | `sf32lb57-lcd_n16r16_qspi` | 通过，`main.bin` 4 085 404 B（槽 5 MB），HCPU RAM 用 372 244 / 457 728 B（2026-12-01 晚，第 8.3 节）。同一提交里 52 照样通过，`main.bin` 3 403 316 B |

只验证了编译，没有上板（手上没有 57 的板子）。

### 1.4 开发板的 SDK 配置要改的地方

开发板 DevKit-LCD-1-A128R16 的硬件见 PROTOTYPE 6.1 节。

开发板的覆盖配置在 `firmware/project/sf32lb52-lcd_a128r16_hcpu/proj.conf`（SDK 按板名找这个目录，叠加在板级 `board.conf` 和工程 `proj.conf` 之后）。分区表沿用 SDK 板级的 `ptab.yaml`。

- `sf32lb52-lcd_a128r16` 从板载 128 MB SPI NAND 启动，程序拷到 PSRAM 运行（板级 `ptab.yaml`）。v0.1 从 SD NAND 启动，分区表不同（第 10.1 节），板级配置分开写。
- 默认屏是 CO5300（`hcpu/board.conf` 的 `LCD_USING_TFT_CO5300`）。开发阶段不接屏，覆盖配置关掉了 `BSP_USING_LCD`，`hal_display` 用镜像实现（第 5.6 节）。接真屏时改选 SDK `customer/boards/Kconfig_lcd` 的 `LCD_USING_ST7789_240x320_DBI`（ST7789、240×320、8 位 DBI），驱动默认 12 MHz，按 PROTOTYPE 第 4 节改成 14.12 MHz（W10，SDK 驱动里写死，要复制驱动或打补丁）。
- TF 卡走 SPI1（`BSP_USING_SPI1`），当数据盘用，时钟从 24 MHz 改成 16 MHz（第 10.1 节，`port/sifli/block.c`）。
- 大块静态缓冲放 PSRAM：段名用 `.bss.l2_non_ret_bss_<名字>`（SDK `mem_section.h` 的写法）。不带 `.bss.` 前缀时 GCC 把它当有内容的段，`main.bin` 会从 Flash 地址一直填到 PSRAM 地址，变成 1.3 GB（2026-12-01 踩到）。
- 芯片是 527（锂电版），PSRAM 16 MB，和 52J 一样，第 10.1 节的 PSRAM 预算不用缩。

## 2. 仓库布局

```
firmware/
  project/          SiFli 工程：SConstruct、SConscript、proj.conf、Kconfig.proj（SDK 不进仓库，export.ps1 设的 SIFLI_SDK）
    sf32lb52-lcd_a128r16_hcpu/   开发板的覆盖配置 proj.conf
    sf32lb57-lcd_n16r16_qspi_hcpu/   57 的覆盖配置 proj.conf 和本项目的分区表 ptab.json（第 10.1 节）
  core/             纯逻辑，C11，只用标准库，不 include 任何 SDK 或 RT-Thread 头
    proto/          nanopb 从 proto/ 生成的 C 代码（进仓库，由 tools/gen_proto.sh 生成）：link/ 手机链路，hub/ 传感器中心串口
  third_party/      nanopb 0.4.9.3 运行时 pb_*.c（zlib 许可证），和生成器同版本
  tools/            gen_proto.sh：重新生成 core/proto/ 并刷新 third_party/nanopb/，可重跑；gen_fonts.py：重新生成 ui/fonts/
  hal/              硬件抽象接口（.h），见第 4 节；hal_compose_sw.c 是 hal_compose 的软件实现
  port/sifli/       hal/ 在 SF32 + RT-Thread 上的实现；对 SDK 代码的补丁也放这里（cherryusb/：usb_config.h 和改过的 usbd_msc.c）；
                    board_pins.def 是板子的引脚表（第 4.1 节）
  services/         线程和它们之间的消息（svc.h 是消息和快照的清单）
  ui/               LVGL 界面、数据页布局解析；text.def 是界面文案表，fields.def 是数据字段表（布局键），fonts/ 是生成的字库；lv_conf.h 模拟器和设备共用
  plugins/          WASM 运行时宿主（后做）
  host_test/        PC 上编译的单元测试（CMake）
  sim/              PC 上的 LVGL 模拟器：ui/ + core/ 编译成 Windows 程序，读手机录的数据回放，能自动截图（第 5.6 节）
  sensor-hub/       nRF54L 传感器中心：固件 app/，两边共用的帧和编解码 common/，主控侧客户端 host/（SENSOR-HUB.md）
Tools/
  frame_viewer/     电脑上的画面查看程序：显示开发板经 USB 传来的帧，键盘当按键（第 5.6 节）
```

依赖方向只能是 `services/ui → core + hal`，`port/sifli → hal`，`sim → ui + core`（模拟器给 `hal` 提供 PC 实现）。`core/` 不依赖任何东西，所以能在 PC 上编译测试，换芯片时整块搬走。

设备构建里 `firmware/` 的头文件只对本项目的源文件可见（SConscript 的 `LOCAL_CPPPATH`），SDK 的源文件看不到，免得 `sensor.h`、`storage.h` 这类名字互相顶替。LVGL 9.4 不走 SDK 的 `PKG_USING_LITTLEVGL2RTT`（那套带 SDK 自己的显示驱动和配置），而是由 SConscript 直接编 SDK 里的 `external/lvgl_v9`，用 `ui/lv_conf.h`，和模拟器同一份配置。

命名规则：

- `core/` 每个模块一对文件 `<模块>.c/.h`，模块名小写加下划线。对外的函数和类型都以模块名开头（`fusion_on_gnss`、`fusion_t`）。枚举常量用模块名缩写的大写前缀，在头文件开头写明（如 `storage.h` 用 `STO_`）。
- 测试文件 `host_test/test_<模块>.c`，第 16 节测试表的行名就是模块名。
- 线程名（第 3.2 节）是运行时的名字，和模块名不必相同：例如 `fs` 线程执行 `storage` 模块的状态机。
- 数据盘上的文件名、目录名一律小写 ASCII，不用空格和中文，免得 FatFs 要开代码页和长文件名的额外配置。唯一例外是根目录的 `AGENTS.md`，名字是产品定的。

## 3. 线程、优先级、大小核

### 3.1 大小核

| 核 | 跑什么 |
|---|---|
| LCPU（小核） | BLE 控制器（ROM + SDK 的二进制补丁 `lcpu_patch.c`，57 用 `drivers/cmsis/sf32lb57x/lcpu_patch.c`），维持连接事件。本项目不在小核上放自己的代码 |
| HCPU（大核） | 其余一切，包括 BLE 主机栈。ZBT 已由编译确认：`central_multilink` 的 ZBT 主机代码链接进 HCPU 的 `main.elf`，LCPU 跑 SDK 自带的 LCPU 镜像（`example/rom_bin/lcpu_general_ble_img`，编译时作为子工程生成）。SiFli 自家栈 `lib_bt_gcc.a` 也在 HCPU：`BSP_BLE_SIBLES` 只有 55 系列能放 LCPU（`middleware/bluetooth/Kconfig`） |

结论：BLE 连接本身由小核维持，大核可以睡；但每收到一个 GATT 包（手机推图、传感器通知）大核都要醒。传感器 4 Hz 左右的通知意味着大核每秒醒几次，这是亮屏时本来就要醒的节奏，影响不大（推测）。

### 3.2 线程表

RT-Thread 数字越小优先级越高。ZBT 例程编出的 `rtconfig.h`：共 32 级，定时器线程 4，`BT_DRIVER_RX_HIGH_PRIO` 6，`BT_HCI_TX_PRIO` 7，`BT_RX_PRIO` 8，`BT_LONG_WQ_PRIO` 10，main 10，FINSH 命令行 20，系统工作队列 23。用 ZBT 时 GATT 回调跑在 BT RX 线程（8），`ble` 线程只把回调转成消息。

表里的数值是提案（Q11）。排法的依据：蓝牙栈的线程（6–10）高于本项目除 `wdt_mon` 外的所有线程，否则推图时 BLE 收包会被饿住、连接断开；采样类线程高于计算类，计算类高于显示，可被打断的重画最低。

| 线程 | 优先级 | 节奏 | 职责 | 唯一写者，写什么 |
|---|---|---|---|---|
| `wdt_mon` | 5 | 1 s | 检查各线程是否卡住（第 13 节），都正常才喂狗 | 看门狗 |
| `sens` | 11 | IMU 中断、轮速通知 | IMU FIFO 读出，打时间戳，送 `fusion` | 无 |
| `gnss` | 12 | UART DMA 空闲中断，1PPS 中断 | NMEA 分句、校验、解析成 `nmea_fix_t`；接收机的电源和复位（`core/copro`，第 13.1 节），Wi-Fi 开着时不上电（第 8.3 节） | GNSS 是否上电 `svc_gnss_view_t` |
| `fusion` | 13 | GNSS 每历元 + IMU 批 + 手机位置 | 位置融合状态机（第 7 节），产出唯一的「当前位置」 | 位置快照 `snap_pos_t` |
| `ble` | 14 | 事件 | BLE 主机回调转消息；分片、三队列发送（第 6 节）；会话状态机（PROTOCOL 10.3）；`OPENRIDE_BLE_SENSORS_57X` 时连蓝牙传感器；配件事件编号和广播（PROTOCOL 13.14） | 会话状态、栅格接收槽、语音片段接收槽、`RideEvent.seq`、连接状态 `svc_link_view_t` |
| `hub` | 14 | 事件 | 传感器中心的串口（SENSOR-HUB.md）：解帧；中心复位后重发 ANT+ 密钥和配对名单；读数、雷达、连接状态转给 `sensors` 和 `ble`；中心的电源和复位（`core/copro`） | 配对名单（`core/hubctl`，唯一一份）、中心会话号（每次上电或复位加 1） |
| `sensors` | 15 | 事件 | 合并中心解好的读数和 57X 自己收的蓝牙通知：每个角色选一个来源、掉线判定；雷达目标 | 传感器快照 `snap_sensor_t`、雷达快照 `radar_snap_t` |
| `nav` | 15 | 事件 + 1 Hz | 路线、转向、码表侧导航状态（PROTOCOL 13.3 表） | 导航快照 `snap_nav_t`、当前路线 |
| `model` | 16 | 1 Hz | 骑行模型（码表端实时，确定性公式）：W'bal、目标功率区间、按前方坡度配速、换挡建议（防抖，冲刺、下坡、停车不提示） | 模型快照 `svc_model_view_t`（现在只有换挡方向） |
| `audio` | 16 | 事件 | 扬声器的唯一使用者：解码语音片段（Opus 或 IMA ADPCM）和预录提示音，经 DAC 播放，开关功放；按 PROTOCOL 13.13 排队和取代 | 播放状态（「正在出声」给气压计用） |
| `rec` | 16 | 1 Hz + 按键事件 | 记录状态机（ui.md 3.2）；每秒一条记录：FIT 编码、CSV 行，交给 `fs` | 记录状态、记录缓冲 |
| `fs` | 17 | 事件 | **SD NAND 和 NOR 键值区的唯一使用者**：写记录、读地图块、收包落盘、读布局和样式、设置键值区读写；存储状态机（第 10.2 节） | 存储状态、SD NAND、NOR 键值区 |
| `light` | 19 | 动画 50 Hz，有动画时才跑 | 光边的唯一使用者：按 design/light.md 第 4 节每帧裁决，读 `light-animations.json` 编译进固件的表，写 LED 驱动；每 2 s 熄灭光边几毫秒读一次环境光 | LED 驱动、环境光快照 |
| `ui` | 18 | 地图 1–5 Hz，数据格按需 | LVGL 处理、合成、送屏（第 5 节）；栅格帧的换帧 | 屏、当前显示帧 |
| `map_vec` | 21 | 视窗变化时 | OSM 矢量重画到后台画布，可被抢占（MAPFORMAT 8.2、8.3） | 后台画布 |
| `plugin` | 24 | 1 Hz | WASM 插件（后做） | 插件数据格 |
| `wifi` | 20 | 100 ms | 模组里的 Wi-Fi（AIC8800）：同步任务排队、和 GNSS 互斥，把状态换成 `hal_wifi` 的上电、任务、断电（第 8.3 节）。驱动的活在 `port/sifli/wifi.c` 自己的 `wifi_hal` 线程（优先级 21）里做 | GNSS 是否允许上电 `svc_radio_view_t` |
| `log` | 26 | 空闲时 | 日志环形缓冲交给 `fs` 落盘 | 日志缓冲 |

规则：

1. 每个共享事实只有一个写入线程（表最后一列），别的线程收消息或读快照，不各存一份。所以没有一个「骑行状态大结构体」：位置、传感器、导航各有一个写者，各发布一份快照（第 17 节）。
2. 快照的发布：写者在 `rt_enter_critical()`/`rt_exit_critical()`（关调度，不关中断）里把新值整块拷进发布区，读者同样在关调度时拷出。每份快照几十字节，拷贝在微秒级。不用「序号校验、读者重试」：单核上高优先级读者抢占了写到一半的低优先级写者时，读者会一直重试，写者没机会写完。
3. 只有 `fs` 碰 SD NAND 和 NOR 上的键值区、升级槽（崩溃转储和启动记录例外，第 13、14 节）。别的线程要读写文件或设置就给它发请求。这样 U 盘交接、断电、关机只需要停一个线程。U 盘模式下电脑经 MSC 读写数据盘，`fs` 同时还可能写 NOR（设置、升级槽），NOR 不经 SDMMC，两者互不排队。52 开发板上原始分区在板载 SPI NAND，同理。`fs` 的请求队列按 MAPFORMAT 8.3 排序：FIT 写优先，地图读每次不超过 16 KB，FIT 写最多等一次读。
4. 中断里只做取数和打时间戳，解析在线程里做。

实现现状（2026-12-01，`firmware/services/`）：表里除 `map_vec`、`plugin` 外的线程都已创建，优先级照表，消息和快照的清单在 `svc.h`。和表不同的一处：**记录状态由 `ui` 线程推进**。界面在按键时直接调 `rec_step`（`ui/ui.c`，模拟器里同样如此），所以 `rec_t` 的唯一写者是 `ui`，它发布 `rec_state_t` 快照；`rec` 线程只执行动作（开文件、写记录、保存），做完用消息把「保存完成」交回 `ui` 推进状态；「进 U 盘」「存储故障」由 `fs` 发给 `ui`（第 10.2 节）。要改回表里的写法，得先把 `ui` 改成只发事件、读快照。

已接通的数据流：GNSS 字节 → `gnss`（`nmea`）→ `fusion` → 位置快照 → `ui`；传感器中心的读数和雷达视图 → `hub` → `sensors`（`OPENRIDE_BLE_SENSORS_57X` 时另有 57X 自己的蓝牙传感器通知 → `ble` → `sensors`），合成传感器快照 → `ui`；雷达快照变化时 `sensors` 通知 `ble`，手机订阅了 `LIVE_TOPIC_RADAR` 就发 `RadarData`（最多每 250 ms 一条）；速度来源（BLE 或 ANT+）的轮速同时送 `fusion`，换来源和 16 位回绕不跳计数；手机和各传感器的连接状态由 `ble` 发布（`svc_link_view_t`，传感器一栏按种类合并 57X 自己的和 `hub` 报来的），连上过又断开的投影成「断开（重连中）」，出断开横幅。配对记录（第 8.1 节）写进键值区之前，「已配对」暂以「开机后连上过」或「在中心的名单上」代替；USB 和熄屏事件 → `fs`（`storage`）→ 存储快照 → `ui`，进 U 盘和丢盘时另发记录事件给 `ui`，保存完 `rec` 回 `fs` 继续交接；按键 → `ui`。手机消息只解到 `PhoneMsg` 并记日志：PROTOCOL 10.3 的会话状态机和各消息的处理还没写，`nav` 线程只是空转。`sens` 只探测芯片 ID，FIT 写入（W7）还没接，`rec` 收到保存就直接回「保存完成」。

2026-12-01 加的数据流：`ui` 每轮用 `core/cue` 从屏上的状态算出光边操作和提示音，发给 `light` 和 `audio`；`light` 跑光边引擎（`core/light`，动画表由 `tools/gen_light.py` 从 `docs/design/light-animations.json` 生成，改了 json 后运行 `python -I firmware/tools/gen_light.py` 重新生成，`ctest` 的 `light_table` 一项在表过期时失败，它借用 `FIT_PYTHON` 的 Python，没给就不跑），每 2 s 熄灭光边读环境光，暗 / 亮的边沿和背光亮度发回 `ui`；`ble` 收 `VoiceClip`（两个接收槽轮换，带世代号交给 `audio`）、按 `LiveSubscribe` 给手机发 `RideEvent`（`core/event`，刹车来自 `sens` 的 `core/brake`）、字段变化时发 `DeviceStatus`（含 `color_scheme_now`；没有电量计时不发，免得报 0%）；`sens` 在扬声器出声期间丢弃气压读数。没做：配件 GATT 客户端（只发给手机）、Opus 解码（`DeviceHello.audio_codecs` 只能报 IMA ADPCM）、Settings 的存储和下发（K5 分配、音量、数据色规则先用默认值）。

### 3.3 骑行模型：路线难度推算（2026-12-02 用户确认）

给屏幕左侧的难度热力条用（design/ui.md 第 7 节）。纯函数 `model_plan`（`core/model.c`），同样输入同样输出。

1. **分段**：路线按约 200 m 一段（`MODEL_SEG_M`），每段一个平均坡度。
2. **每段功率**：先用 `model_step` 现有的配速规则：基准功率 ×（1 + 2 × 坡度），夹在基准的 0.6~1.2 倍，W′bal 低于 25% 时不超过 CP；陡于 −3% 的下坡不踩（功率 0）。基准用 `base_w`，没设时用 0.75 CP。上坡再取「保持 10 km/h 所需功率」和它的较大者：再慢就只能更用力或推车。这一条让同一段坡对重、弱的骑手更难。
3. **速度**：功率方程 P × 效率 = v × m g (sin a + Crr cos a) + ½ ρ CdA v³，无风，二分法解 v。出处：Martin 等 1998（J Appl Biomech 14:276）的模型和传动效率 0.976；ρ = 1.225（海平面标准大气）；CdA 0.32 m²（握变把）、Crr 0.005（公路胎）是常用值。滑行下坡限速 50 km/h。
4. **W′bal**：段内功率恒定，高于 CP 时按 (P − CP) × t 消耗，低于 CP 时按 `coach_wbal_step` 微分式的闭式解恢复。从调用时给的 W′bal 起算。
5. **级别**：功率 ÷ CP 按 Coggan 七区间得 Z1~Z7（`model_zone`，和 3 s 功率区间同一套阈值），段末 W′bal 低于 50% 加一级，低于 25% 再加一级并标「见底」，最高 7。
6. **没有 CP / W′ 时**：退回按坡度着色，坡度 < 1%（平路和下坡）为中性，其余按 visual.md 的坡度级别（`model_grade_level`，数据格的坡度色也用它）。
7. **重算**：骑行中每进入新的一段或每 30 s，用实际的 W′bal 从当前段重算剩余路线；两次重算之间热力条只移动已骑部分。

参数来源：体重来自 `Settings.user_weight_g`，CP、W′ 来自教练参数。车重（默认 9 kg）、CdA、Crr 协议里还没有，先用默认值，进 Settings 要改协议。设备端还没接：`svc_model` 还没有路线剖面，要等 `nav` 能给出路线高程；模拟器（`sim_replay.c`）已按上面第 7 条重算。

## 4. 硬件抽象层

为换芯片留的接口。只抽象「项目用到的能力」，不做通用 HAL。每个接口一个头文件，参数用 `core/` 里的类型。

新加的线程里 `audio`、`light`、`hub`、`sensors`、`model` 已写（2026-12-01，`hub` 当天替换了 D52M 的 `ant` 线程）。`snap_sensor_t` 和雷达视图改由 `sensors` 写。还没写的：中心的复位线（`HUB_RST`：PROTOTYPE 3.2 放在 TCA9535 P03，引脚表还驱动不了扩展芯片。开发板没有中心，串口名 `OPENRIDE_HUB_UART` 默认空，`hal_hub_open` 回 false，`hub` 线程不上电）、传感器配对记录（名单只在 RAM，开机后每种类型跟第一个搜到的设备；57X 自己连的蓝牙来源仍按种类区分）、`model` 的用户参数（CP、W'、FTP、齿比、踏频习惯随 Settings 来，码表还不存）和前方坡度。

2026-12-01 已写的头文件：`hal_display.h`、`hal_keys.h`、`hal_block.h`、`hal_usb_msc.h`、`hal_uart_gnss.h`、`hal_ble.h`、`hal_hub.h`、`hal_leds.h`、`hal_als.h`、`hal_audio.h`、`hal_sensors.h`（下表的 `hal_imu`、`hal_baro`、`hal_fuel`、`hal_charger` 合在这一个文件里，四颗芯片都在同一条 I2C 上，目前只有探测和少量读数）。实现都在 `port/sifli/`，下表「SF32 实现」一列的函数名是计划，以头文件为准。`hal_leds`、`hal_als`、`hal_audio` 的 SF32 实现（`port/sifli/edge.c`）先回 false：LED 驱动和环境光芯片没选型，扬声器要等 v0.2 板和打开 SDK 的音频服务。`hal_power`、`hal_temp`、`hal_wdt`、`hal_time`、`hal_gpio_ext` 还没写，看门狗和时钟目前直接用 RT-Thread。

| 接口 | 主要函数 | SF32 实现 |
|---|---|---|
| `hal_display.h` | `init(&w, &h)`（报屏的尺寸）、`flush(rect, buf)`、`set_backlight(0..100)`、`sleep(bool)` | 57：`display_panel.c` 开机读屏型号识别脚，经 LCDC 8080 驱动 ST7789（8 位）或 ST7365（16 位），初始化序列在 `core/panel.c`。52 开发板：SDK 的 ST7789 驱动。背光是 PWM 进升压芯片的 CTRL，占空比即亮度，0 就是关断（PROTOTYPE 6.3 节）；57 上 PWM 通道跟着焊盘走，焊盘没定前只做开关。另有两个实现：开发板无屏时经 USB 镜像到电脑，模拟器里画到 Windows 窗口（第 5.6 节） |
| `hal_compose.h` | `rotate_scale_blend(src, angle_0p1deg, anchor, scale, dst)`、`fill`、`blend(fg, bg, alpha)` | ePicasso（`drv_epic`）。别的芯片可用软件实现兜底 |
| `hal_uart_gnss.h` | `open(baud)`、`rx_cb`、`write`、`power(bool)`、`reset(bool)` | USART + DMA，电源开关和 RESET_N 是引脚表的 `GNSS_PWR`、`GNSS_RST`（57 上去掉了 TCA9535，精简 S1）。1PPS 没写 |
| `hal_hub.h` | `open(rx_cb)`、`power(bool)`、`reset(bool)`、`write` | USART + DMA，1 Mbaud，RTS/CTS 硬件流控，电源和复位是引脚表的 `HUB_PWR`、`HUB_RST`。焊盘照 PROTOTYPE 3.1 原来给 D52M 的 `ANT_*`；`HUB_RTS`（3.1 没有空脚）和 `HUB_RST`（在 TCA9535 上）是占位 |
| `hal_wifi.h` | `open(ev_cb)`、`up(gen)`、`job(gen, job)`、`down()`；事件 `UP`、`DONE`、`OFF` | 思澈 SDK 的 AIC8800 驱动（SDIO），电源脚归驱动管（第 8.3 节） |
| `hal_leds.h` | `set(rgb[6])`、`current(ma)`、`sleep(bool)` | I2C LED 驱动（型号未选） |
| `hal_als.h` | `read_lux()` | I2C 环境光传感器（型号未选），由 `light` 在光边熄灭时读 |
| `hal_imu.h` | `fifo_read(samples[], n)`、`set_odr`、`wake_on_motion` | I2C + LSM6DSV16X |
| `hal_baro.h`、`hal_fuel.h`、`hal_charger.h` | 各自读数；`hal_charger` 另有 `apply_boot_config`、`feed_wdt`、`ship_mode` | I2C（BMP581、BQ27220、BQ25622E） |
| `hal_block.h` | `read/write(lba, n)`、`sync`、`present`、`power(bool)`；按分区开，分区越界直接报错 | 57：SDMMC 4 线 SD NAND，整片是数据盘，电源 SY6280 经 PA21；NOR 上的分区走 SDK 的 `rt_flash_*`，不经这一层。52 开发板：数据盘是 SPI TF 卡（SDK `spi_msd`），原始分区在板载 SPI NAND |
| `hal_usb_msc.h` | `start(block)`、`stop`、`set_ready(bool)`；事件 `CONFIGURED`、`SUSPEND`、`DISCONNECTED`、`EJECTED` | CherryUSB MSC（加第 10.3 节的补丁） |
| `hal_ble.h` | 外设：广播、GATT 服务收发、配对确认；中心：扫描、连接、订阅（只在 `OPENRIDE_BLE_SENSORS_57X` 时启动） | ZBT 或 SiFli 栈（第 8 节） |
| `hal_power.h` | `cpu_freq(level)`、`allow_sleep(mask)`、`shutdown(wake_mask)`、`wake_src` | SDK pm |
| `hal_temp.h` | 芯片温度、电池温度 | 片内温度传感器、BQ25622E TS 读数 |
| `hal_wdt.h`、`hal_time.h` | 看门狗、单调时钟和 RTC | SDK 对应驱动 |
| `hal_audio.h` | `play(pcm, n, rate)`、`stop`、`amp(bool)` | SF32 音频 DAC（DACP/DACN 差分）进 D 类功放，功放使能在 TCA9535 P06。SDK 的音频驱动没核（PROTOTYPE U24）。模拟器实现用电脑声卡 |
| `hal_keys.h` | 按键事件 | GPIO（K1 PA34，K2–K4 PA24–PA26，K5 PA05）。开发板无屏和模拟器里按键来自电脑键盘 |

### 4.1 引脚表

57X 是引脚矩阵（HW57 §2.7.1）：LCD、UART、SPI 能分配到任意焊盘。本项目自己外设的焊盘只写在 `firmware/port/sifli/board_pins.def` 一张表里，每行一个信号：名字、焊盘号、说明。驱动用 `bp_out` / `bp_in` 按信号名取，不在代码里另写焊盘号。

- 2026-12-01 硬件侧的 57X 引脚还没定，表里除 USB（PA35、PA36，取自 57X 启动 ROM 的源码）外都写 `PIN_TBD`。驱动遇到 `PIN_TBD` 什么都不做，只打一次日志，所以开发板上照常运行。原理图定了以后在同一个提交里把表填上。
- 表里要硬件配合的两条：屏型号识别脚 `PANEL_ID`（转接板上接地或接高，第 5.1 节）；`KEY5` 按下时同时经二极管拉芯片的启动模式脚，按住 K5 再按 K1 开机就进 ROM 的 USB 刷机（第 14 节）。

## 5. 显示管线

### 5.1 选型

- **LVGL v9.4**。SDK 给 v9 写了 ePicasso 绘制单元（`middleware/lvgl/lv_drivers_v9/sifli/lv_draw_epic*.c`），还有 Windows 模拟器端口（`lv_win32_v9`），界面可以先在 PC 上调。v8 不再选。
- **两种屏，开机识别**（2026-12-01，一块主板配 2.8 寸和 3.5 寸两种转接板）：转接板把屏型号识别脚接低或接高，`display_panel.c` 开机读一次。

  | 识别脚 | 屏 | 分辨率 | 总线 | 界面 |
  |---|---|---|---|---|
  | 低 | 2.8 寸 ST7789（KD028 一类） | 240×320 | 8080 8 位 | 1:1 排版 |
  | 高 | 3.5 寸 ST7365（KD035HVRPD288，主力） | 320×480 | 8080 16 位 | 4/3 排版（ui.md 1.1） |

  初始化序列是 `core/panel.c` 里的数据表，PC 上测（主机测试 `panel`）。ST7789 的值照 SDK 的 ST7789_DBI 驱动。**ST7365 的规格书没到手**：序列按同族 ST7796S 常用的写，`MADCTL`、`COLMOD`、伽马、电源各值都要拿规格书和屏厂给的代码核对（第 19 节）。
- 写时钟 14.12 MHz（240 MHz / 17），HCLK 降到 144 MHz 时用 14.4 MHz（PROTOTYPE 第 4 节）；3.5 寸先用同一个，实测再定。
- 屏有自己的显存（GRAM），不刷新时 LCDC 和总线可以全停。
- 整屏送一次：240×320×2 = 153 600 字节，8 位总线每字节一个 70.8 ns 写周期，约 10.9 ms（12 MHz 时是 12.8 ms，SDK 默认时钟）。320×480×2 = 307 200 字节，16 位总线每周期 2 字节，同样约 10.9 ms（推算）。
- SDK 的 `customer/peripherals/display/ST7789_DBI/st7789_dbi.c` 是 `LCDC_INTF_DBI_8BIT_B`、RGB565、`freq = 12000000`，改 freq 即可。

### 5.2 一帧怎么来

```
PSRAM                                   PSRAM                          屏 GRAM
┌──────────────────────────┐  ePicasso  ┌──────────────┐  LCDC 8080    ┌──────┐
│ 栅格帧（手机定尺寸）      │ ─旋转(0.1°)─▶│ 帧缓冲 240×320 │ ────────────▶ │ 屏   │
│ 或矢量画布 512×512 北朝上 │ +平移+缩放  │  RGB565 ×2    │  约 11 ms/帧  └──────┘
└──────────────────────────┘            └──────▲───────┘
                                               │ LVGL（ePicasso 绘制单元）
                            路线、箭头、矢量标签、数据格、状态栏、横幅和卡片
```

- 本车位置固定在地图区底边上方 31 单位（240×320 上是 (120, 225)，ui.md 第 7 节），不在屏中心。矢量画布绕本车旋转，要盖住的是本车到地图视口最远角的距离：240×320 约 234 px，320×480 约 359 px（MAPFORMAT 7.1）。
- 矢量画布正北朝上 RGB565，240×320 屏 512×512（512 KB），320×480 屏 720×720（约 1 MB）；两块（显示一块、后台重画一块），见 MAPFORMAT 7.1、7.4。
- 栅格帧尺寸按屏定（PROTOCOL 13.4）：码表在 `DeviceHello` 里报屏的宽高和 `map_frame_max_bytes`（边长 × 边长 × 2），边长 = ceil(对角线 × 1.1) 取 16 的倍数，240×320 是 448，320×480 是 640（`core/link.c` 的 `link_map_frame_side`，手机用同一公式）。
- ePicasso 带旋转时一次处理的范围上限 512×512，按 hal_epic.md 只算落在输出区内的部分，输出是屏，不受限（MAPFORMAT 第 1 节，未实测，M6）。
- 地图层按位置和朝向更新 1–5 Hz（MAPFORMAT 7.1），每帧目标 < 100 ms。数据格只在数值变化时局部刷。
- 帧缓冲两块：ePicasso 和 LVGL 往一块画，LCDC 从另一块送屏。

### 5.3 栅格底图（高德、OSM 栅格）

格式和收发以 PROTOCOL 13.4 为准，这里只写码表内部怎么落地。

- 手机推的是 `MapFrameMeta`（`center` WGS-84、`mm_per_pixel`、`bearing_x10`、`source`、`captured_utc_ms`）+ 按行切的条带，每条独立 LZ4 压缩。码表不做 PNG/JPEG 解码（52 没有硬件解码器，eZIP 不能旋转，见 sf32lb52.md M5）。
- 两个槽：**显示槽**（`ui` 独占读）和**接收槽**（`ble` 独占写）。`ble` 边收边按条带解压进接收槽；收齐、CRC-32 通过后给 `ui` 发「帧 #n 就绪」。`ui` 在下一帧开始、ePicasso 不在读显示槽时交换两个槽的指针，然后发 `MapFrameStatus`。交换只由 `ui` 做，因为只有 `ui` 知道 ePicasso 什么时候在读显示槽，别的线程换会在读一半时换掉源图。
- 新帧的 `TransferBegin` 到来时，接收槽里没收完的旧帧直接作废（PROTOCOL 11.1「新帧隐式取消旧帧」）。接收槽从不被显示，所以作废不影响屏。
- 「帧 #n 就绪」消息带帧号。`ui` 换帧前核对接收槽里仍是 #n（`ble` 可能已经开始收 #n+1 并覆盖了接收槽），不是就丢弃这条消息（代号核对，见第 0 节）。
- 底图来源角标取显示槽那一帧的 `source`（ui.md 3.1）。「沿用底图」的条件见 ui.md 第 7 节：手机断开、收到 `MapProviderStatus{UNSPECIFIED}`、或当前帧超过 30 s 没更新。
- 码表按自己的位置和朝向算出相对图心的偏移和角度差（PROTOCOL 13.4 的公式），交给 ePicasso。骑出图的范围：继续显示路线和箭头，底图区域填背景色（ARCHITECTURE「底图」第 3 级降级）。
- 静态地图 API 出的是正北朝上的图，码表按航向旋转，文字会跟着斜，这是已接受的代价（降级时转不转见 ui.md Q5）。
- 断线：接收槽作废，显示槽保留（PROTOCOL 10.4）。重启：PSRAM 里的帧全丢。
- 硬件 LZ4 解码：`drivers/hal/bf0_hal_ezip.c` 在 AHB 输出模式下有 `EZIP_PARA_MOD_LZ4`，HAL 存在。能否用于这条路径（输出到 PSRAM、帧格式和标准 lz4 block 是否兼容，PROTOCOL T3）没验证，先用软件 lz4（SDK `external/lz4`）。

### 5.4 矢量渲染器挂点（OSM）

离线地图是公开的 Mapsforge `.map`（2026-12-01，D2）。格式、渲染流程、内存、状态机以 MAPFORMAT 第 3、7、8 节为准：画布正北朝上，ePicasso 按车头方向转成视图，最快 1.2 s 转一次，之间只平移（MAPFORMAT 7.6）。重画只在画布不够用（快平移出范围）或出现 MAPFORMAT 8.2 的失效事件（缩放、换样式、日夜切换、地图文件变化）时发生。日夜按 `Settings.color_scheme`，自动时按 GNSS 位置算日出日落（ui.md 13.2）。

```c
/* core/map_file.h、core/map_vec.h：纯逻辑，不碰硬件，PC 上测（host_test/test_map.c） */
int map_file_open(map_file_t *f, map_read_fn read, void *rctx, uint64_t file_size, void *mem, size_t mem_len);
int map_bind(map_bind_t *b, const map_file_t *f, const map_style_t *st, void *mem, size_t mem_len);
/* 每读完一块瓦片调一次 still_current；代号过期返回 MAP_E_STALE，结果丢弃 */
int map_vec_render(const map_bind_t *b, const map_view_t *v, const map_font_t *font, map_still_current_fn cur,
                   void *cur_ctx, const map_work_t *work, map_canvas_t *out, map_stats_t *stats);
/* 可选：画布不带字，UI 旋转后把字直接贴到屏上（MAPFORMAT 6.2） */
int map_vec_labels(const map_work_t *work, const map_view_t *v, const map_font_t *font, map_canvas_t *screen, float ax, float ay);
```

- 读经 `map_read_fn`，设备上实现成「给 `fs` 发请求并等结果」（第 3.2 节规则 3），`map_vec` 线程等结果时可被取消。
- 画布边长由 UI 给：240×320 屏 512，320×480 屏 720（MAPFORMAT 7.1）。之后走和栅格相同的合成路径。
- 文字两种画法（MAPFORMAT 6.2）。现在的 `ui_map_vec_fn` 只交回画布，模拟器用「画进画布」；本节原定的「每帧在屏幕坐标上贴字、转弯不重画」要挂点多传朝向和屏幕缓冲（MAPFORMAT Q11）。
- 视图代号、文件实例号的规则见 MAPFORMAT 8.1–8.3。`map_vec` 线程和文件状态机还没写。
- 线、面用软件光栅化（ePicasso 不画线、不填多边形，MAPFORMAT 第 1 节）。隧道里给融合的道路几何是 `map_roads_near`（MAPFORMAT 第 10 节）。

### 5.5 送屏耗时

8080 14.12 MHz 下整屏约 10.9 ms（5.1 节），是每帧时间里固定的一项。

### 5.6 模拟器与无屏运行

2026-11-30 定：开发阶段不接屏（PROTOTYPE 6.2 节）。同一套 `ui/` 和 `core/` 代码有三种跑法，区别只在 `hal_display`、`hal_keys` 和数据来源的实现：

| 跑法 | 画面 | 按键 | 位置和传感器 | 用来做什么 |
|---|---|---|---|---|
| PC 模拟器（`firmware/sim/`） | Windows 窗口，LVGL 9.4 自带的 SDL2 驱动（`src/drivers/sdl`，2026-12-01 跑通；没用 SDK 的 `lv_win32_v9`） | 电脑键盘 | 手机录的回放文件（格式见 RECORDING.md），按原始时间戳喂给 `core/` 的 `nmea`、`fusion` 等 | 界面开发、自动截图、算法调试 |
| 开发板无屏 | 每次 `flush(rect, buf)` 把这块区域经全速 USB 的 CDC 虚拟串口发到电脑，`Tools/frame_viewer` 画出来 | 电脑键盘经同一个串口发回 | 同上，回放文件经串口送进来；或接真模块后用真数据 | 验证真芯片上的耗时、内存、ePicasso、BLE |
| 开发板接屏 / v0.1 | 真屏 | 真按键 | 真 GNSS、IMU | 屏驱动、阳光、低温 |

- 镜像帧格式：每块矩形一个头（帧号、矩形 x/y/w/h、像素格式 RGB565）加像素。整屏 153 600 字节，全速 USB 实际约 1 MB/s（推测）时约 6 帧/秒，开发够用。格式只在固件和查看程序之间用，不是公开契约，写在 `Tools/frame_viewer/README.md`，编解码在 `core/mirror.c`（两边编同一个文件）。LZ4 压缩没做，格式字段留了位置。
- 2026-12-01 已写：固件侧 `port/sifli/display_mirror.c` + `usb_dev.c`（CherryUSB CDC ACM），`ui` 线程用 40 行的局部缓冲，每块直接送 USB；电脑侧 `Tools/frame_viewer`（C + SDL2，随模拟器编译），用法见它的 README。回放：查看程序把 RECORDING.md 的 `nmea.txt` 按原始时间经同一个串口发给码表，固件的 `gnss` 线程分不出它和真串口。没上板，USB 实际帧率没测。
- 开发板上全速 USB 同一时刻只做一件事：画面镜像（CDC）或 U 盘（MSC）。测 U 盘模式时用编译开关关掉镜像，不做复合设备。MSC 编译里 USB 由 `fs` 线程设好事件回调后才启动（早于回调到达的「配置完成」会丢），这时没有画面镜像，也没有电脑键盘；接 ST7789 的编译照样开 CDC，按键和回放仍走它。
- 自动截图：模拟器带一个命令行参数，按脚本（按键序列 + 回放时间点）跑完后把每个界面状态存成 PNG，给 ui.md 的线框图对照和 CI 用。
- 模拟器要 PC 端 C 编译器（Q16）。
- 2026-12-01 已写，用法：

  ```bash
  . .toolchain/env.sh
  cmake -S firmware/sim -B firmware/build/sim -G Ninja -DCMAKE_C_COMPILER=clang
  cmake --build firmware/build/sim && ctest --test-dir firmware/build/sim       # test_ui、全部截图、回放检查
  cmake --build firmware/build/sim --target screenshots                         # 截图写进 firmware/sim/screenshots/
  firmware/build/sim/openride_sim.exe --replay firmware/sim/replay/synthetic --speed 4   # 窗口
  firmware/build/sim/openride_sim.exe --replay firmware/sim/replay/tunnel --speed 8      # 窗口，隧道（地图页看推算和并回）
  firmware/build/sim/openride_sim.exe --make-tunnel firmware/sim/replay/tunnel           # 改了 tunnel_ride.c 后重新生成
  ```

  - LVGL 直接编 SDK 里的 `external/lvgl_v9`（9.4.0），和设备同一份；`lv_conf.h` 在 `firmware/ui/`，模拟器和设备共用，只列和模板不同的项，设备专有的几项（LVGL 堆 2 MB 放 PSRAM）在 `OPENRIDE_DEVICE` 下。
  - `openride_sim --shots DIR --mirror DIR2` 同时把每次刷新按开发板的镜像格式写成 `DIR2/stream.bin`，最后一屏写成 `DIR2/screen.rgb565`；ctest 的 `frame_viewer` 一项用它检查查看程序。布局文件用 SDK 的 `external/cJSON-1.7.17`，它 include `rtthread.h`，PC 上由 `firmware/sim/rtthread.h` 换成 C 库。
  - 新屏使用 `--size 480x800`，默认 240×320 和 `--size 320x480` 用于回归。新尺寸的 `ui_480x800`、`shots_480x800`、`replay_480x800` 分别检查排版、截图及回放。`screenshots` 目标将四张[评审图](../firmware/sim/screenshots/480x800/)复制进仓库。
  - 按键：Esc/Q = K1，↑/W = K2，↓/S = K3，Enter/空格 = K4，←/X = K5；调试键 N 配色、U U 盘、B 电量、P 手机连接、A 插件提醒、F 存储故障、M 车动了（唤醒）、R 来车（无 / 接近 / 快速）、G 换挡建议。
  - 光边和扬声器：窗口模式另开一个「光边」窗口画机身和光边（照 `light-preview.html` 的柔光画法），声音走电脑声卡；`30-light-*` 到 `34-light-*` 和 `replay-120s-light` 截图是整个正面（光边加屏幕）。模拟器同时扮演手机发导航语音：没有 TTS，用一段合成的双音代替，经同一个 `VoiceClip` 接收槽和 IMA ADPCM 解码播放。
  - 截图不开窗口：LVGL 画进内存帧缓冲，虚拟时钟驱动，结果逐像素可复现。页面数值来自 `sim_world.c` 的 `sim_fixture`，`replay-` 开头的是回放截图。
  - 回放读解开后的 `.orrec.zip` 目录（`core/recording` 不带解压）。各行经 `core/replay`（模拟器和 `host_test` 共用的同一段喂法）进 `fusion` 和 `core/sensors`：`location.csv` 每行当一个 GNSS 历元（NMEA 解析器 W5 还没写；手机不给 HDOP，取 `h_acc_m / 4`），`imu.csv` 的 `acc`、`gyro` 合成 IMU 样本，`baro.csv` 进 `fusion`（隧道里的海拔和坡度），`ble.csv` 的心率（2A37）、速度踏频（2A5B）、功率（2A63）和 Varia 雷达（6a4e3203）经 `core/sensors` 合并，速度来源的轮圈数和踏频再交给 `fusion`；`fusion` 跟随模拟路线（设备上由 `nav` 交给它）。踏频、功率和融合速度喂 `core/model` 出换挡建议。模拟器同时扮演手机：按 30 m/5 s 判偏航发 `NavState` 给 `nav`，从合成街网画 512×512 栅格帧。`firmware/sim/replay/tunnel/` 由 `openride_sim --make-tunnel` 生成（`host_test/tunnel_ride.c`，和单测同一个生成器）：沿模拟路线 700 m 处进 3 km 隧道，隧道里三个弯，出口 4 s 多路径；ctest 的 `replay_tunnel` 检查「定位」在隧道里变「航位推算」、出隧道后回「已定位」、没有 `DR_LOST`，截图 `replay-tunnel-dr`、`replay-tunnel-rejoined`。`firmware/sim/replay/synthetic/` 由 `openride_sim --make-replay` 生成，绕错一个路口约 40 s。
  - 骑行数字（平均值、累计爬升、圈）暂由 `sim_replay.c` 算，模拟器里自动计圈固定 1 km；设备上归 `rec` 线程，搬进 `core/` 时一起写测试。
  - 软件旋转在 `hal/hal_compose_sw.c`（双线性），`ui` 经 `ui_set_rotate` 可换成 ePicasso；OSM 矢量地图经 `ui_set_map_vec` 接 `core/map_vec`（`sim/sim_map.c`，`--map FILE`，默认 `.toolchain/maps/macau.map`），没有地图文件时地图页画占位。


## 6. 协议层

链路格式、队列、传输、会话都由 PROTOCOL.md 定，这里只写固件怎么放，不另定格式。

- `proto/openride/link/*.proto` 是唯一来源，固件用 **nanopb**（zlib 许可证）生成 C 代码，生成的文件进仓库，固件编译不依赖 Python 包。生成：bash 里 `. .toolchain/env.sh && sh firmware/tools/gen_proto.sh`，输出 `firmware/core/proto/`，同时把运行时拷进 `firmware/third_party/nanopb/`。用的是 nanopb 官方的 Windows 二进制包（`nanopb_generator.exe` 自带 protoc，不需要 Python），解压在 `.toolchain\host\`。重跑输出不变（2026-12-01 核对）。
- **nanopb 版本要统一**：SDK 带的运行时是 0.4.6，没有生成器；PROTOCOL 第 7 节已用生成器 0.4.9.3 生成过。两个版本的 `PB_PROTO_HEADER_VERSION` 都是 40，混用能编译，但生成器和运行时不同版本没有官方保证。定为：固件不用 SDK 的 `external/nanopb`，把和生成器同版本（0.4.9.3）的 `pb_*.c` 放进 `firmware/third_party/nanopb/` 编译，PROTOCOL 第 7 节同步写了这个版本（2026-11-30 跨文档核对裁决，原 Q8）。
- 分片（`core/frag.c`）：每个分片 1 字节头（START、END、6 位序号）+ 消息字节；一条消息的分片连续发出，不交错；序号跳号、缺 START 时丢掉半条消息并记日志（PROTOCOL 第 5 节）。接收缓冲 `max_message` 取 8192。
- 发送队列（`core/txq.c`）：CONTROL > MAP_FRAME > FILE 三个队列严格优先，每发完一条消息从最高的非空队列取下一条（PROTOCOL 第 6 节）。`TransferChunk` 的数据长度按 MTU 算成正好一个分片，所以控制消息最多等一个分片。
- 文件传输（`core/xfer.c`）：发送方、接收方状态机按 PROTOCOL 11.4、11.5 逐格实现；窗口、Ack、2 s 回退重发、15 s 接收超时、按 `sha256` 续传都在这里。落盘类传输只确认已 `sync` 的字节。
- 会话：码表侧状态机按 PROTOCOL 10.3。断开时按 PROTOCOL 10.4 清掉每连接状态（订阅、进行中的 MAP_FRAME、`req` 计数、分片序号），保留路线、显示帧、可续传的已收部分。
- 2026-12-01 新加的消息（PROTOCOL 13.13–13.15）：`VoiceClip` 由 `ble` 按 `clip_id`、`seq` 拼好交给 `audio`；`RideEvent` 由各写者把事件发给 `ble`，`ble` 编号后同时发给订阅的手机和配件；`RadarData` 从 `sensors` 快照投影；`DeviceStatus.color_scheme_now` 由 `ui` 按当前配色报；`LiveData.shift` 从 `model` 快照投影（`LiveData` 还没发）。
- 手机端插件的两种通用消息（`CustomFields`、`Alert`）第一版就做，限频和淘汰规则按 PROTOCOL 13.10。是否把数据格写进 FIT 开发者字段是 PROTOCOL D2，本文按「写」设计（第 9 节）。
- 链路参数以 PROTOCOL 第 4 节为准：MTU 码表回复 247，2M PHY，DLE 251；连接间隔传输时短（约 15 ms），骑行中约 200 ms，熄屏约 1 s。
- 分片、队列、传输状态机、编解码都在 `core/`，PC 上测。

## 7. GNSS 与位置融合

### 7.1 GNSS

- LC29H(AA)，NMEA 0183，默认 115200 bps（PROTOTYPE 2.6）。只解析需要的句子：RMC、GGA、GSV（取 C/N0）。GSA 不用：HDOP 和参与定位的卫星数 GGA 里都有（2026-12-01 实现时改）。同一 UTC 时刻的 RMC 和 GGA 都到了（先后不限）才出一个历元；C/N0 是上一历元以来 GSV 里所有报了 C/N0 的卫星的平均值，不区分是否参与定位（多星座时 GSA 的卫星号会重叠，对应不起来）。厂家私有命令（PAIR）只用来设置输出频率和星座，命令表以 LC29H 协议手册为准（本机没有，待下载）。
- 1PPS 进 GPIO 中断，用来把 GNSS 时间和本机单调时钟对齐，记录用 GNSS 的 UTC。GNSS 没授时前用手机 `TimeSync`（PROTOCOL 13.1），都没有时用 RTC，记录里标出时间来源。
- 解析器是纯函数：输入字节流，输出 `nmea_fix_t`（WGS-84、速度、航向、HDOP、卫星数、平均 C/N0、时间）。
- **模块失联**：3 s 没收到任何字节（不是「没定位」，是没有句子），`gnss` 线程给模块断电 1 s 再上电重配，并报给 `fusion` 当作「GNSS 不达标」。连续 3 次失败记日志、开机自检项「定位」标红（ui.md 第 3 节）。
- U 盘模式时关 GNSS：USB 全速 12 MHz 命中 B1I，且此时不骑行（PROTOTYPE 第 4 节结论 4）。
- 气压计和扬声器（2026-12-01，DESIGN）：两者在外壳里不共腔，但扬声器振动仍可能改变腔内气压。`audio` 出声期间和停止后 200 ms（推测值，样机上量）的气压读数标记无效，海拔和爬升按前后有效读数插值，不用无效读数。

### 7.2 融合状态机

一个枚举（代码里是 `fusion_state_t`，常量加前缀 `FUS_`），不用几个布尔拼状态。

| 状态 | 位置来源 | 对外投影（`LocationSource`、ui.md 3.1「定位」） |
|---|---|---|
| `NO_FIX` | 无 | 不发 `DeviceLocation`；「搜星中」 |
| `PHONE` | 手机注入的 `PhoneLocation`（PROTOCOL 13.6） | `LOCATION_PHONE`；「用手机位置」 |
| `GNSS` | GNSS，轻度平滑 | `LOCATION_GNSS`；「已定位」 |
| `DR` | 航位推算 | `LOCATION_DEAD_RECKONING`；「航位推算」 |
| `REJOIN` | DR 和 GNSS 在 T 秒内线性过渡 | `LOCATION_FUSED`；「已定位」 |
| `DR_LOST` | 推算值，标为不可信 | `LOCATION_DEAD_RECKONING`，`h_accuracy_dm` 填推算误差上界；界面仍显示「航位推算」，地图上本车标记改空心（ui.md 3.1、第 7 节，2026-11-30 定） |

事件：A = GNSS 达标历元（HDOP、卫星数、C/N0 门限，数值实测后定）；B = GNSS 不达标历元，或该来的历元没来（超过 1.5 s 没有历元。1 Hz 输出有抖动，按整 1 s 判会把准点到达的历元也算成缺失，2026-12-01 改）；C = 不达标已持续 2 s（从第一个不达标历元起算；历元缺失时从它本该到达的时刻、即上一历元后 1 s 起算，两种情况都在最后一个达标历元后约 3 s 进 `DR`，2026-12-01 定）；D = 推算超限（时长或距离，见 Q7）；E = 过渡完成；F = 过渡中 GNSS 与推算的差超过门限；G = 收到 `PhoneLocation`；H = 手机位置 5 s 没更新或手机断开。

| 状态 \ 事件 | A | B | C | D | E | F | G | H |
|---|---|---|---|---|---|---|---|---|
| `NO_FIX` | 连续 N 个 → `GNSS` | 无动作 | 无动作 | 不可达 | 不可达 | 不可达 | → `PHONE` | 无动作 |
| `PHONE` | 连续 N 个 → `GNSS`（手机位置粗，不过渡，直接跳） | 无动作 | 无动作 | 不可达 | 不可达 | 不可达 | 更新位置 | → `NO_FIX` |
| `GNSS` | 更新位置，标定轮周长、估陀螺零偏 | 开始计时；从最后一个达标历元起按轮速（没有就用最后速度）和航向外推位置，状态仍是 `GNSS` | → `DR`（静止时位置不动，只计时） | 不可达 | 不可达 | 不可达 | 忽略 | 无动作 |
| `DR` | 达标历元还要过「并回门限」（见下）：连续 N 个过门限 → `REJOIN`；连续 8 个历元彼此一致却都在门限外 → `GNSS`（推算错了，直接跳，不过渡） | 继续推算 | 继续推算 | 没在贴路线推算 → `DR_LOST`；贴路线推算中不触发（有路线但进隧道时不在路线上、或中途离开路线，照样受限，2026-12-01 定） | 不可达 | 不可达 | 忽略（隧道里手机也多半没信号；它的精度不如推算） | 无动作 |
| `REJOIN` | 继续过渡 | → `DR`，从当前混合位置接着推算 | 不可达（B 已先发生） | 不可达 | → `GNSS` | → `DR`，重新计数（F 用和进 `REJOIN` 相同的门限，否则门限内、50 m 外的历元会在两态之间来回） | 忽略 | 无动作 |
| `DR_LOST` | 连续 N 个 → `GNSS`（位置已不可信，不过渡，直接跳） | 继续推算 | 继续推算 | 无动作 | 不可达 | 不可达 | 精度好于推算误差上界 → `PHONE` | 无动作 |

- `DeviceStatus.gnss_fix` 只在 `GNSS`、`REJOIN` 为真（`fusion_gnss_fix`，2026-12-01 改）。原来除 `NO_FIX` 外都为真：`PHONE` 时手机看到 `true` 就不再发 `PhoneLocation`（PROTOCOL 13.6），5 s 后 H 回 `NO_FIX`，再收到又进 `PHONE`，来回跳。
- 光边（light.md 5.7）：`DR`、`DR_LOST` 时底层是 `gnss_dr`，盖过「记录中」「自动暂停」（rank 70 高于 50、40）；手动暂停时按 light.md 5.2 由 `ride_pause` 换成 `paused`，继续骑行后回到 `gnss_dr`（`core/cue.c`）。
- 守卫：`NO_FIX`、`PHONE`、`DR_LOST` 不经 `REJOIN` 直接进 `GNSS`；`GNSS` 不能直接进 `REJOIN`；`DR` 只在过并回门限的历元上进 `REJOIN`，门限外的稳定历元直接跳 `GNSS`。每个守卫一条测试。
- `GNSS` 遇到 B 时外推而不是沿用上一位置（2026-12-01 改）：原写法在 2 s 后进 `DR` 时从 2 s 前的位置起算，8 m/s 时整条隧道都落后约 16 m，进隧道时还跳一下。`host_test/test_fusion.c` 的隧道回放用例测出来的。
- 航位推算（2026-12-01 加强，`core/fusion.c`）：
  - **速度来源**，按顺序取第一个有的（每次现算，不另存状态）：
    1. 轮速：速度传感器（BLE 或 ANT+）的轮圈数 × 轮周长。两次通知之间的圈数折合超过 40 m/s 时当作传感器重启、计数从头开始，只换基准不推进（否则 ANT+ 16 位计数归零会让位置一步跳出几十千米）。
    2. 功率计的轮数据（1/2048 s 计时）：只在没有速度传感器时用，速度传感器一出现就让位，也不能抢回（`core/sensors.c` 的速度角色）。对 `fusion` 来说和第 1 项一样是轮圈数。
    3. 踏频 × 每圈曲柄前进的米数：这个米数（档位齿比 × 轮周长）在速度已知时（轮速，或 `GNSS` 状态的速度）边骑边学，踏频不低于 30 rpm 才学。隧道里换挡会让它失准，误差按 5% 计。
    4. 滑行（有踏频传感器但踏频低于 30 rpm）：从当前速度按滚阻 0.005、风阻（CdA 0.35 m²，人车 85 kg）和气压计的坡度减速，误差按 10% 计。
    5. 只有 IMU：沿用之前的速度，误差按 15% 计。
    - 三种没有轮速的情况，IMU 判出静止（加速度没有振动、几乎不转，持续 1 s，且没有速度来源说在动）时速度为 0；再动起来时只有 IMU 的情况取静止前的速度。没有 IMU 数据时不会判静止，也不取静止前的速度：轮速停在 0 后传感器不再通知，速度保持 0。
    - 推算时长限制（事件 D 的「盲推」部分）：60 s 没有测得的速度（轮速、踩踏中的踏频）也没有静止，进 `DR_LOST`。
  - **轮周长自动标定**：`GNSS` 状态、速度 > 3 m/s 时，在同一段轮速通知间隔上累计轮圈数和 GNSS 多普勒速度 × 时间，满 1 km 算一次，和旧值 8:2 混合，差 10% 以上的不收。不用历元间的位置差（位置噪声让每步都偏长，8 m/s、1.5 m 噪声时偏 1%），也不按历元分别累加（窗口两端会差一秒的轮圈）。合成数据测出来的（`host_test/test_fusion.c`）。
  - 方向：陀螺仪绕重力方向的分量积分。用加速度计估重力方向（码表装在车把上不一定水平）。
  - **陀螺零偏**：`GNSS` 状态每个历元比较这一秒的陀螺积分和 GNSS 航向变化，前 33 个历元取平均，之后每次 1/33；IMU 0.5 s 没有数据时不标定（陀螺积分是 0，GNSS 的转弯会被当成零偏）。静止时（上面的判法）直接把陀螺读数当零偏，隧道里停车也能标。陀螺积分在每个历元清零，不论状态（原写法只在达标历元清零，出隧道后第一个历元把整条隧道的积分当一秒算，零偏被带歪）。
  - **贴路线**：有导航路线且进隧道前在路线上时，直接沿路线折线推进行驶距离，方向只用来检查是否离开路线（反向 90° 以上持续 5 s）；和路线方向差 30° 以内时把航向往路线方向拉 20%，长隧道里陀螺漂移不会误触发离开路线。推算中换了路线（`fusion_set_route`，只在路线变化时调用），贴旧路线的推算就此结束，从当前位置按航向接着推，重新受 D 的限制；新路线下次进隧道时再贴。
  - **贴道路**（没有路线时）：每步先按航向推一步，再问矢量地图模块附近的道路折线（`fusion_set_roads` 注册的回调，`core/` 只定接口，地图模块还没接），取 20 m 内、方向和航向差 30° 以内（不分正反）最近的一条，把位置投到上面，航向同样往道路方向拉。没有合适的道路就按航向推。
  - **气压计**：`GNSS` 状态下学「GNSS 海拔 − 气压海拔」的差（每读数 5%），推算时海拔 = 气压海拔 + 这个差，海拔照常有效。坡度取最近 20 m 行驶距离的气压海拔变化，给滑行模型用。
  - **误差上界**（`h_accuracy_dm`，也是 `DR_LOST` 时界面空心箭头的依据）：每推 1 m 加「沿路方向」和「横向」两项。沿路方向：轮速 1%、踏频 5%、滑行 10%、只有 IMU 15%；横向：贴路线 0、贴道路 1%、只靠陀螺 2%。都是提案，实测再定。
  - **并回门限**：`DR` 中的达标历元要同时满足两条才计入连续 N 个：和上一个达标历元的距离与速度相符（差不超过 10 m + 30%，多路径跳点过不了），离推算位置不超过 50 m + 推算误差上界。过渡时长 = max(3 s, 两者距离 ÷ 5 m/s)，位置最多比骑行快 5 m/s 地滑过去。
- **隧道场景误差**（2026-12-01，合成数据，`host_test/test_fusion.c` 每次运行打印）：真值路线上 8 m/s 骑行，GNSS 1.5 m 噪声、航向 ±1°、速度 ±0.1 m/s，出隧道后 2 s 才有定位；IMU 10 Hz 带振动，陀螺零偏 0.17°/s（进隧道前靠 GNSS 标定）；真实轮周长比默认设置小 0.4%（每 1 km 标定一次）；长隧道 2% 上坡。

  | 场景 | 推算中最大误差 | 出口误差 | 出隧道到 `GNSS` |
  |---|---|---|---|
  | 直隧道 1 km，轮速 | 5.9 m | 5.6 m | 7 s |
  | 弯隧道 1 km（半径 200 m 转 90°），轮速，只靠陀螺 | 6.0 m | 4.8 m | 7 s |
  | 同上，贴道路 | 5.2 m | 4.7 m | 7 s |
  | 长隧道 3 km，轮速，贴路线 | 14.8 m | 14.8 m | 7 s |
  | 长隧道 3 km，轮速，贴道路 | 14.2 m | 14.2 m | 7 s |
  | 长隧道 3 km，轮速，只靠陀螺 | 40.2 m | 39.5 m | 13 s |
  | 长隧道 3 km，功率计轮数据，贴路线 | 14.8 m | 14.8 m | 7 s |
  | 长隧道 3 km，踏频，贴路线 | 14.8 m | 6.7 m | 8 s |
  | 长隧道 3 km，踏频，贴道路 | 14.7 m | 6.7 m | 8 s |
  | 隧道里停车 90 s，轮速 | 8.3 m | 6.9 m | 7 s |
  | 隧道里停车 90 s，踏频（刹车按滑行算，到 IMU 判出静止为止） | 27.6 m | 10.2 m | 7 s |
  | 出口 5 s 多路径（偏 60~150 m 的「达标」历元） | 6.2 m | 5.6 m | 12 s，跳点没进发布位置 |
  | 短隧道 300 m，只有 IMU | 9.0 m | 1.8 m | 7 s |
  | 1 km，只有 IMU | 5.0 m | 4.8 m | 60 s 后 `DR_LOST`，出口直接跳回 |

  - 长隧道轮速的 15 m 主要是轮周长：进隧道前只骑了 1.4 km，标定只做了一次，0.4% 的偏差还剩约 0.3%。
  - 每个场景都有约 8 m 的「跳变」：进隧道后第一秒位置停在最后一个历元（B 要 1.5 s 没有历元才判），下一秒补上。
  - 合成数据的速度恒定，「只有 IMU」的误差偏乐观；真实骑行里沿用速度的误差取决于隧道里的车速变化，要用手机录的隧道数据核对（ROADMAP 第 4 项）。
- **航向是否可信**：速度低于门限（提案 1.5 m/s）时航向冻结在最后可信值，地图旋转角跟着冻结（MAPFORMAT 8.5、ui.md 第 7 节把这个门限交给本子项）。航向可信与否作为位置快照的一个字段发布，地图不自己判断。
- 推算出的位置经 `DeviceLocation` 发给手机，供手机端注入高德（ROADMAP「隧道航位推算」，高德是否接受外部位置待实测，PROTOCOL T7）。
- 记录：FIT 里每条记录带位置来源；推算出来的点照样写坐标，但标记来源，导出 CSV 多一列。`NO_FIX` 时不写坐标字段，不用 0 占位。

## 8. BLE

### 8.1 角色

- 外设：连手机，按 PROTOCOL 第 2、3 节：一个服务两个特征，加密且认证（LE Secure Connections + 数字比较，码表声明 DisplayYesNo），只在「配对手机」菜单打开时接受新绑定，同时只接一部手机。ZBT 支持数字比较，2026-12-03 在 DevKit 57G 上和 Android 配对通过（PROTOCOL T11）。DisplayYesNo 要同时注册 `passkey_display` 和 `passkey_confirm`，只注册后者时主机栈按 NoInputNoOutput 声明，配对失败。
- 传感器（2026-12-01 定，架构 O3）：ANT+ 和蓝牙传感器都由 nRF54L 传感器中心（亿佰特 E73-2G4M54LP(10)）扫描、连接、解析，经 UART 用 `hub.proto` 报读数（SENSOR-HUB.md）。57X 的蓝牙只连手机，外加 Wi-Fi（第 8.3 节）。

  ```
                          手机（App）
                            │ BLE：OpenRide 服务（PROTOCOL 第 2、3 节），57X 是手机唯一能看到的设备
                            ▼
   ┌─────────────────────────────┐  UART 1 Mbaud，RTS/CTS   ┌─────────────────────────┐
   │ SF32LB57X 主控               │ ─ GetInfo、SetAntKey、 ──► │ nRF54L 传感器中心         │ ◄── ANT+：心率、功率、
   │  hub：配对名单（唯一一份）    │   SetSensors、ScanStart    │  ANT 协议栈               │     速度踏频、雷达
   │  sensors：合成快照            │ ◄─ HubInfo、Reading、 ──── │  BLE 只当主机，不广播      │ ◄── BLE：HRS、CPS、
   │  ble：只连手机（默认）        │    Radar、LinkState、Found │  不存任何东西              │     CSCS、Varia
   │  Wi-Fi：模组里的 AIC8800      │ ── 电源开关、nRESET ─────► │                           │
   └─────────────────────────────┘                            └─────────────────────────┘
          ┆
          └┄┄► BLE 传感器：只在 OPENRIDE_BLE_SENSORS_57X 时由 57X 自己连，此时下发给中心的名单只含 ANT+
  ```

  - 配对名单只存在 57X（`core/hubctl`）。中心每次复位后推一条 `HubInfo{req = 0}`，57X 收到就重发 ANT+ 网络密钥和整份名单；`GetInfo` 的回复显示中心不同步时（57X 单独重启过、中心丢了密钥）也重发。名单进键值区之前只在 RAM：开机后缺哪种类型（心率、功率、速度踏频、速度、踏频、雷达），中心就一直开着扫描，每种跟第一个发现的设备，凑齐后停止扫描。
  - 编译开关 `OPENRIDE_BLE_SENSORS_57X`（Kconfig 在 `project/Kconfig.proj`；`host_test` 和模拟器是同名 CMake 选项）选蓝牙传感器由谁连。默认关：中心连（O3）。打开：57X 的中心角色（`ble_zbt.c`：扫描 0x180D、0x1816、0x1818，每种连一个，订阅测量特征）照旧工作，中心只跑 ANT+（O1），`hubctl` 下发的名单滤掉蓝牙设备、扫描不开 BLE。两条路的代码都一直编译，`host_test` 和 CI 两种开关各跑一遍（第 16 节）。
  - 57X 自己的中心角色（开关打开时）：SDK 例程 `multi_connection` 演示外设和中心同时工作，应用层数组按 8 个连接分配。ZBT 的 `central_multilink` 把 `CONFIG_BT_MAX_CONN` 设成 62，它的 README 从 Zephyr 上游原样拷来，只是主机侧配置，不代表 52 的控制器能连这么多。控制器真实上限查不到，按「手机 1 + 传感器 3–4」设计。
- ANT+：第一批功率、速度踏频、心率、雷达，灯光和电子变速第二批（[历史调研·ant-plus](https://github.com/PathGao/openride/blob/38c76fa/docs/research/ant-plus.md) 5.2 节）。BLE 和 ANT+ 读数在 `sensors` 线程合成一份快照，同一个设备两边都广播时不自动合并，用户选一个（ant-plus.md 5.3 节）。**ANT+ 网络密钥不进仓库**：编译时从仓库外的本地文件读（`OPENRIDE_ANT_KEY_FILE` 指的文件，默认 `$OPENRIDE_TOOLCHAIN/ant_key.txt`，内容是 8 个十六进制字节；指了但文件不存在时编译报错），运行时由 `hub` 线程用 `SetAntKey` 下发给中心；没有时中心只跑 BLE；发布版由 CI 的私密变量写这个文件（DESIGN、ant-plus.md Q3）。
- 历史：2026-12-01 之前的方案是 Garmin D52M 网络处理器模组（ANT 串口消息 115200 baud，`core/ant.c`、`ant_msg.c`、`port/sifli/ant.c`、`ant` 线程），蓝牙传感器由 57X 连。改成传感器中心后 D52M 的代码已删除，选型记录在 [历史调研·ant-plus](https://github.com/PathGao/openride/blob/38c76fa/docs/research/ant-plus.md)。
- 雷达：ANT+ Bike Radar 和 Varia V1 统一成 `RadarData`（PROTOCOL 13.7）。V1 第三字节含义未定，接近速度用相邻两帧距离差算。屏幕左侧显示雷达竖条（ui.md 第 7 节），光边按 design/light.md 第 4 节的优先级，扬声器在第一辆车进入、升到快速接近、全部离开时各响一声。高德云端预警不合并，由手机播报。
- 解析在 `core/sensor.c`、`antp.c`、`radar.c`（中心固件直接编译这几个文件，57X 自己的蓝牙通知也用它们），多个来源选一个在 `core/sensors.c`：中心解好的读数走 `sensors_feed_reading`、`sensors_feed_radar`，57X 自己收的蓝牙通知走 `sensors_feed_ble`。踏频按传感器各算各的（速度踏频和功率计都可能报曲柄数据，两个计数器不能混算）；轮速优先用速度传感器，没有时用功率计的轮数据（1/2048 s 计时，换成 1/1024 s 交给 `fusion`），见 7.2「速度来源」（2026-12-01 改，原来功率计的轮数据不用）。
- 传感器配对信息（地址、类型、轮周长）存 NOR 上的键值区（FlashDB，第 10.1 节）。手机绑定密钥由 ZBT 的 `CONFIG_BT_SETTINGS` 存进 SDK 的 `KVDB_BLE` 区（2026-12-03）。
- 传感器断开：每个传感器一个状态（未配对、连接中、已连接、断开重连中）。断开后按 1 s、2 s、4 s… 最长 30 s 退避重连；断开期间对应字段从传感器快照里去掉（不填 0，PROTOCOL 13.7），界面出「传感器断开」横幅（ui.md 第 11 节）。重连不需要用户操作。
- 手机断开或 App 被系统杀：`ble` 按 PROTOCOL 10.4 清连接状态，`nav` 按 PROTOCOL 13.3 转「自行跟随」，地图转「沿用底图」，插件格到 `ttl_s` 显示 `--`。App 被冻结但链路还在的情况，由 `nav` 的「5 s 没有 `NavState`」规则覆盖。

### 8.2 用哪个主机栈

| | Zephyr 主机栈（ZBT，SDK 自带源码） | SiFli 自家主机栈（默认） |
|---|---|---|
| 源码 | 有，文件头 SPDX Apache-2.0（Intel、Nordic 版权） | 二进制库 `lib_bt_gcc.a` |
| 许可证 | 文件头明确；所在的 SiFli-Bluetooth 仓库没有 LICENSE 文件 | 无许可证文件，能否随开源固件分发要问原厂 |
| 骑行传感器 | 要自己写三个 GATT 客户端（心率、CSC、功率），协议简单 | 自带 HRPC、CSCPC、CPPC collector |
| 数字比较配对 | 源码有接口，未验证 | 查不到 |
| 例程 | `example/zbt/central_multilink`、`central_hr`、`peripheral_*`；README 只写「支持 BLE 的板」，没点名 52。`central_multilink` 在 `sf32lb52-nano_n16r16` 上编译通过（未上板） | `example/ble/multi_connection`、`central_and_peripheral`、`hrpc`、`cscpc`、`cppc` |
| 出问题时 | 能读、能改、能调 | 只能等原厂 |
| 社区资料 | Zephyr 文档和经验通用 | 只有 SiFli 文档 |

**建议用 ZBT**：开源固件的主机栈应当能读能改；三个 collector 的工作量小（解析几个特征值）。控制器在两种方案下都是闭源 ROM + 补丁，不可避免。风险是 ZBT 在 52 上的多连接（外设 + 3 个中心）没有现成例程证明，第一批工作里要先在开发板上跑通 `central_multilink` + 一个外设服务 + 数字比较配对；跑不通再退回 SiFli 栈，`hal_ble.h` 不变（Q1）。

### 8.3 Wi-Fi

2026-12-01 定要加（DESIGN「Wi-Fi」），平时断电，下载 OSM 地图包、上传骑行记录、以后的 OTA。同日 16:50 主板改用思澈官方模组 SF32LB57-MOD-WF，Wi-Fi 是模组里的 AIC8800（SDIO），用思澈 SDK 自带的驱动 `customer/peripherals/wifi/aic8800d40-n`，ESP32-C3 和它的串口协议删掉。开发板 SF32LB57-DevKit-LCD 57G 版板上就是这颗模组。

- **和 GNSS 互斥**：一个状态枚举表达（`core/wifi.h`），不用布尔拼。

  | 状态 | Wi-Fi 电源 | GNSS 可上电 | 意思 |
  |---|---|---|---|
  | `OFF` | 关 | 是 | 没事做 |
  | `QUEUED` | 关 | 是 | 有任务，等这次骑行结束 |
  | `STARTING` | 开 | 否 | 已上电，等这次上电的 `UP` |
  | `ACTIVE` | 开 | 否 | 一次做一个任务，低位先做 |

  记录中来的同步请求进 `QUEUED`，骑行结束（保存完）再开 Wi-Fi；Wi-Fi 工作时开始记录，Wi-Fi 先断电，任务（包括做到一半的）留到骑行结束重来。两条规则都由状态直接推出，没有哪一步能让两个无线同时开着。「骑行中」指记录状态不是「未开始」，保存中也算，FIT 文件关好以后才开 Wi-Fi。`wifi` 线程从记录快照读「骑行中」，快照可能先变、骑行开始的边沿后到，所以 Wi-Fi 开着时来了标着「骑行中」的请求，和「开始记录」同样处理：Wi-Fi 断电，任务留着。顺序靠两个快照：`hal_wifi` 报 `OFF`（电源真的关了）后 `wifi` 才发布「GNSS 可上电」；`gnss` 报接收机已断电后，`wifi` 才给 Wi-Fi 上电。
- **代号**：每次上电换一个 `gen`。`hal_wifi_up`、`hal_wifi_job` 带着它，`UP`、`DONE` 原样带回来。骑行中途插进来以后，上一次上电迟到的回复对不上 `gen`，直接丢（工作区 L3）。测试：`host_test/test_wifi.c` 逐格、记录中请求排队（拒绝开 Wi-Fi）、Wi-Fi 进行中开始记录（Wi-Fi 先关、迟到的回复丢弃）、骑行边沿后到时的请求，再随机打乱事件顺序 2000 次检查「两个无线不同时开」「记录中不开 Wi-Fi」。换底层没改这台状态机和它的测试。
- **硬件状态**（`services/svc_wifi.c`）：`OFF`（收到 `OFF`）→ 要电且 GNSS 已断电 → `up(gen)`，`ON` → 不要电了或换了 `gen` → `down()`，`STOP` → 收到 `OFF` → `OFF`。只有 `OFF` 时 GNSS 可上电，所以断电还没做完时 GNSS 也不会开。开机从 `STOP` 起步，因为驱动开机时给芯片上过电。
- **驱动封装**（`hal/hal_wifi.h`、`port/sifli/wifi.c`）：三个调用只把命令放进队列，`wifi_hal` 线程按顺序做，结果经回调回到 `wifi` 线程。

  | 调用 | 做什么 | 回 |
  |---|---|---|
  | 开机一次 | 注册 SDIO 驱动、`wifi_driver_init`（下载芯片固件）、`aic_wifi_init_mac`，然后驱动的 PD 动作断电 | `OFF` |
  | `up(gen)` | 驱动的 PU 动作：电源断开再接通，重新初始化 | `UP(gen, 成没成)`，不成 → `WIFI_EV_FAILED` |
  | `job(gen, job)` | 没连上就先连 AP（`app_wlan_sta_start`，15 s，再等 DHCP 10 s），然后做任务 | `DONE(gen, job, 成没成)` |
  | `down()` | 断开 AP，驱动的 PD 动作：反初始化、断电 | `OFF` |

  每次 `down` 计一个数，任务开始时的计数和现在不同就提前收手，所以开始记录时不用等任务做完。所有等待都有上限，最慢的情况是正在连 AP 时来了 `down`，约 30 s 内断电。
- **电源脚**：驱动自己管，脚在覆盖配置的 `AIC8800_RTOS_WIRELESS_PWR_*` 里，不进 `board_pins.def`。开发板：I2C 扩展芯片 AW9523 的 P1_5 是 `IOEX_WF_PWREN`（WF_3V3 负载开关），P1_4 是 `IOEX_WF_PWRKEY`（官方 EasyEDA 工程的网络名，和 SDK 板级 `bsp_board.h` 一致）。自己的主板：SDK 只支持一根直连 GPIO 或 AW9523，主板的扩展芯片是 TCA9535，所以 WF_3V3 使能要接一根直连 GPIO，模组的 PWRKEY 怎么接等硬件定（第 19 节第 17 条）。
- **SDK 集成要改的配置**（都在 `sf32lb57-lcd_n16r16_qspi_hcpu/proj.conf`）：`BSP_USING_SDMMC2`、`SDIO2_CARD_MODE=2`、`BOARD_USING_WIFI`、`AIC8800_RTOS_WIRELESS_PWR_VIA_IOEXP`、lwIP 2.1.2；`DISABLE_SF_BT_LIB`（我们用 ZBT，思澈自己的 BLE 库和 AIC8800 库都带 `co_list_*`，链接冲突）；`RT_USING_MEMHEAP_AS_HEAP`。另外两处在工程里：`project/SConscript` 把 AIC8800 的头文件目录排到最后（它的 `drv_api/inc` 里有一个同名 `usb_def.h`，会顶掉 CherryUSB 的）；SRAM 不够，`audio` 的两段语音缓冲和消息队列池挪到 PSRAM，`port/sifli/wifi.c` 在 PSRAM 开 1 MB 的后备堆，SRAM 堆满了 `rt_malloc` 才用它。驱动启动时从堆里一次要约 105 KB（驱动 README 2.3 节），而 SRAM 堆剩约 85 KB。
- **开发板上手测**：Shell 命令 `wifi_ap <ssid> [密码]`（只存在内存里）、`wifi_sync <任务位>`（1 地图、2 上传、4 OTA），见 DEVKIT-TEST W1。
- **没做**：三个任务的内容（哪个地图包从哪下、哪些骑行文件传到哪、Strava 和 intervals.icu 的账号、OTA 包从哪来），现在连上 AP 后打一行「没写」并回不成；AP 账号从哪来（App 下发、存 NOR 设置）；谁发起同步（充电时、App、菜单），现在只有 Shell 命令发。
- **断电再上电**（2026-12-03 DevKit 57G，DEVKIT-TEST W1）：驱动的 PU 只重新上电，不重新枚举，接着的 CMD52 发给已复位芯片的旧地址，超时。SDK 的 `mmcsd_core` 对 SDIO 卡拔出只打印「unsupport sdio card plug out」，驱动的 `aicwf_sdio_reset` 也直接回成功。`port/sifli/wifi.c` 上电时自己丢掉旧卡（另注册一个同 ID 的 SDIO 驱动只为拿到卡指针）、重新上电、`mmcsd_change` 重新枚举，驱动的 probe 重新绑定新卡，再走 OPEN；板上 5 次都重新识别。没枚举回来时断电，下次上电再试。SDK 里有三处会被这条路径更常走到，本工程没打补丁，已提给上游（OpenSiFli/SiFli-SDK#274）：`sdio_read_cis` 每次枚举漏 88 B 系统堆；`sdio_init_card` 在 CMD5 之后失败时 `host->card` 会被释放两次；`mmcsd_detect` 不持锁读 `host->card`，和这里丢卡同时发生时会用到空指针（只有 PM 恢复发 `mmcsd_change` 时可能）。原来想的退路（选这条之前）：开机后一直供电、空闲时只做驱动的 CLOSE（不断电），或者自己补一段清掉旧卡再 `mmcsd_change` 的代码。另外：PSRAM 里的缓冲能不能直接给 SDMMC2 做 DMA，开机时 Wi-Fi 上电约 1~2 s 对功耗的影响。

## 9. 记录与导出文件

- **记录状态**：按 ui.md 3.2 的「记录状态 × 事件」表实现（未开始、记录中、自动暂停、手动暂停、保存中），`rec` 是唯一写者。对外投影按 ui.md 3.1 映射到 `RecordingState`。保存中是一个状态，期间按键无动作，插电脑、关机都等它结束。
- **相关设置**：自动计圈按 `Settings.auto_lap_m`（0 = 关）。`Settings.start_prompt` 开时，未开始状态下速度超过阈值出横幅提示「开始记录？」，不自动开始（ui.md Q10，阈值未定）。
- **FIT**：自己写编码器（`core/fit.c`），字段编号按 FIT Profile。不引入 Garmin FIT SDK 代码：`garmin/fit-c-sdk` 的 LICENSE.txt 是 Garmin 自己的「FIT Protocol License Agreement」，不是 OSI 开源许可证。Profile 的消息号、字段号按协议事实引用，不拷 SDK 文件（这样是否足够，是法律判断，没核实）。写 file_id、device_info、event、record（1 Hz）、lap、session、activity；开发者字段（`developer_data_id`、`field_description`）承载手机插件和以后 WASM 插件的数据，字段号按 `(source_id, key)` 首次出现的顺序分配（PROTOCOL D2）。
- **CSV**：同一条记录流的另一种格式，一行一秒，列名固定，单位写进列名。
- **断电保护**（R2，2026-12-01）：规则和测试见 RECORDING.md 第 4 节。`core/fit.c` 每 30 s 骑行时间、每次计圈和暂停调一次 `sink.sync`（设备上是 FatFs 的 `f_sync`），突然断电最多丢最后 30 s；电池电压到截止线时先保存再关机（第 11.1 节）。FIT 写入还没接到设备上的 `rec` 线程（W7），接的时候 sink 要带 `sync`。
- **异常结束**（掉电、死机、看门狗复位）：开机挂载后发现未结束的活动，补写 lap/session/结尾和 CRC，让文件可读（不丢已落盘的数据），然后按 ui.md 3.2 弹「上次骑行没有正常结束，已保存」。用户选「继续这次骑行」时，开一个新文件接着记（已补完的文件不再改），两个文件怎么关联看 ui.md Q12。
- **数据盘不可用或写满**：按 ui.md：数据盘不可用时能骑但不记录；记录中写满或读写出错，记录停止 → 未开始，已写入部分保留。
- **AGENTS.md**：固件每次活动结束或进入 U 盘模式前生成到根目录，内容是固定模板加当前事实：目录结构、文件命名、FIT/CSV 的字段说明和单位、坐标系（WGS-84）、位置来源列的含义、固件版本、布局和样式文件的位置。模板放 `firmware/core/agents_md.c`，PC 上测生成结果。

### 9.1 数据盘目录（唯一定义）

数据盘（SD NAND 的 FAT32 分区，U 盘模式时电脑看到的盘）上的目录只在这张表里定义。其他文档（PROTOCOL、MAPFORMAT、ANDROID、ui.md、ARCHITECTURE）只引用「FIRMWARE §9.1」，不另写一份。改目录时只改这里，再查一遍引用处的文字是否还对。

| 路径 | 放什么 | 格式由谁定 |
|---|---|---|
| `/AGENTS.md` | 给 agent 读的说明，固件生成 | 本文第 9 节 |
| `/activities/YYYY-MM-DD-HHMMSS.fit`、`.csv` | 骑行记录。文件名主干就是协议的 `ride_id`，时间是开始记录的时刻，时区见 Q15 | 本文、device.proto |
| `/maps/<pack_id>.map`、`<pack_id>.map.sha256` | OSM 离线地图（Mapsforge 格式）和 BLE 下发时的 SHA-256 旁注文件 | MAPFORMAT 第 3、4 节，8.4 |
| `/styles/default.style` | 地图样式，没有时固件写出内置样式（MAPFORMAT Q10） | MAPFORMAT 第 5 节 |
| `/routes/<文件名>` | 离线路书（GPX 或 FIT course，`TRANSFER_ROUTE_FILE`，文件名取 `TransferBegin.name`，以 `.` 开头或含 `/` 的拒绝） | PROTOCOL §11.1 |
| `/routes/.active` | 当前导航路线的备份（Q9，提案） | 本文 |
| `/config/layout.json` | 数据页布局（格式见 Q12） | 本文 |
| `/logs/` | 日志、崩溃转储副本 `crash-*.bin` | 本文第 13 节 |
| `/firmware/` | U 盘升级包，放进去后退出 U 盘模式时被发现（第 14 节） | 本文 |
| `/.incoming/` | BLE 收包中的 `<sha256>.part`、待安装的 `.ready` | PROTOCOL §11.6、MAPFORMAT 8.4 |

不在数据盘上的：设置、传感器配对、手机绑定、升级槽、崩溃转储原件、启动记录在合封 NOR 上，字库编进固件镜像（第 10.1 节），电脑都看不到。

## 10. 存储与 U 盘模式

### 10.1 存储

2026-12-01 随主控换 57X 重写：程序不再从 SD NAND 启动，SD NAND 原来的原始分区全部搬到合封 NOR 上。

| 介质 | 放什么 |
|---|---|
| 合封 NOR 16 MB | 引导、分区表、两个固件槽（第 14 节）、设置和配对的键值区、崩溃转储区、启动记录。字库、提示音编进固件镜像 |
| SD NAND（整片 FAT32） | 第 9.1 节的目录：活动记录、离线矢量地图、样式、路书、数据页布局、日志、U 盘升级包 |
| PSRAM 16 MB | 帧缓冲、地图缓冲（矢量画布两块，320×480 屏各约 1 MB；栅格帧最大 800 KB）、矢量瓦片缓冲和解码后的要素（约 6~8 MB，MAPFORMAT 7.4）、LVGL 堆 4 MB（3.5 寸的 21 px 全字表加载进去，约 1.1 MB）、FIT 写缓冲、以后的 WASM 堆 |

NOR 分区表（`firmware/project/sf32lb57-lcd_n16r16_qspi_hcpu/ptab.json`，基址 0x12000000）：

| 偏移 | 大小 | 内容 |
|---|---|---|
| 0x000000 | 32 KB | ftab（SDK 的分区表） |
| 0x010000 | 64 KB | 二级引导（SDK bootloader，烧录地址见第 1.2 节） |
| 0x020000 | 5 MB | 槽 A（`HCPU_FLASH_CODE`，SDK 的主程序区） |
| 0x520000 | 5 MB | 槽 B（`OPENRIDE_SLOT_B`） |
| 0xA20000 | 256 KB | ACPU（SDK 板级要求的区，本项目不用） |
| 0xA60000 | 512 KB | 崩溃转储（`OPENRIDE_COREDUMP`） |
| 0xAE0000 | 128 KB | 设置、传感器配对（`OPENRIDE_SETTINGS`，FlashDB） |
| 0xB00000 | 16 KB + 16 KB | SDK 的 `KVDB_DFU`、`KVDB_BLE`（手机绑定，ZBT 的 settings 后端） |
| 0xB08000 | 8 KB | 启动记录（`OPENRIDE_BOOT_RECORD`，两份各 4 KB，第 14 节） |
| 0xB0A000 | 约 4.9 MB | 空着，以后的字库分区或插件区 |

- 镜像现在 3.4 MB（两种屏的字库都在里面），槽 5 MB。
- FlashDB 跑在 NOR 上就是它的本来用法，不用块设备适配层。

- **设置不放数据盘**：`Settings` 和传感器配对、手机绑定存 NOR 的键值区，不存数据盘。PROTOCOL 13.9 规定码表持有设置的唯一真值，数据盘坏了、被电脑格式化了设置也要在。数据盘上不放设置的副本，免得两处不一致。数据页布局存数据盘（PROTOCOL 13.9：用户在电脑上改），数据盘不可用时用内置默认布局。
- 文件系统：RT-Thread DFS + elm FatFs，**只用 FAT32**（原 Q3 裁决：SD NAND 只有 8 GB，用不到 exFAT；`external/fsck` 也只修 FAT）。
- 时钟：SDMMC 16 MHz（PROTOTYPE 2.2 节），避开 24 MHz（命中北斗 B1I）。57 上 SDK 的 SD 驱动（`drv_sdio.c`）最高按 48 MHz 跑；`port/sifli/block.c` 打开卡以后把主机的 `freq_max` 改成 16 MHz 并重设时钟，以后重新初始化也不会超过。它借用了 RT-Thread `block_dev.c` 里私有结构的第一个成员（卡指针），换 SDK 版本时要核对。没上板验证。
- **开发板上**：没有 SD NAND。数据盘是 TF 卡（SPI），原始分区在板载 SPI NAND（SDK 板级 `ptab.yaml` 已有 `fs_region` 等分区）。`hal_block` 对上层一样。TF 卡的时钟要改：SDK 的 `rtos/rtthread/components/drivers/spi/spi_msd.c` 把 SPI 时钟设成卡 CSD 的 TRAN_SPEED 和 `CARD_MAX_HZ`（48 MHz）中的较小值，普通卡报 25 MHz，经 SPI 驱动分频后实际 24 MHz（PROTOTYPE 2.7），命中 B1I。`CARD_MAX_HZ` 在 `spi_msd.h` 里无条件 `#define`，不能从编译参数覆盖。不改 SDK 文件：卡初始化（`rt_msd_init`，由 `rt_device_init/open` 触发）之后，由 `port/sifli` 对同一个 SPI 设备再调一次 `rt_spi_configure`，`max_hz` 设 16 MHz，其余参数照抄 `spi_msd.c` 第 1293–1297 行。驱动之后每次传输都按设备里存的这份配置（`MSD_take_owner`），所以改一次就一直有效；每次重新初始化卡都要再调。没上板验证。开发板上没接 GNSS 时这一条可以先不做。
- 断电：「未开始」状态熄屏时 SD NAND 经 SY6280（PA21）断电（第 10.2 节 `POWERED_OFF`）。断电前必须卸载数据盘、键值区写完，断电时 SDIO 六根线设高阻或低（PROTOTYPE 2.7）。2026-11-30 定：先保留断电。值不值得断要看 SD NAND 的待机电流（型号未定，查不到），选型拿到数据后再定。
- 实际读写速度没有数据：开发板上测 TF 卡（W3），SD NAND 在 v0.1 上测。

### 10.2 存储状态机

存储只有一个状态枚举，`fs` 是唯一写者。数据盘认没认到、坏没坏、断没断电、是否交给了电脑，回答的都是「数据盘现在能不能用」，所以合成一个枚举，不分几处存。代码里是 `storage_state_t`，常量加前缀 `STO_`（第 17 节）。

2026-11-30 改成焊死的 SD NAND 后没有插拔：原来的「插卡」「拔卡」两个事件删掉，`NO_CARD` 改名 `NO_MEDIUM`，只在开机识别不到数据盘时进入（硬件故障；开发板上是没插 TF 卡）。开发板上运行中拔 TF 卡按「I/O 错误」处理。

| 状态 | 对外投影（`StorageState`，ui.md 3.1「存储」） |
|---|---|
| `NO_MEDIUM` | `STORAGE_NO_CARD`（协议沿用旧名，含义是「识别不到存储」，live.proto 注释已改） |
| `MOUNTING` | 协议没有「挂载中」，不加（2026-11-30 裁决）。挂载在 BLE 就绪前完成时不需要投影；拖到之后，期间文件类请求回 `STORAGE_BUSY`，`DeviceStatus` 等挂载结束再发 |
| `READY` | `STORAGE_OK`；剩余空间低于门限时 `STORAGE_FULL`（满是 `READY` 的一个派生量，不是单独状态） |
| `UNREADABLE` | `STORAGE_UNREADABLE` |
| `POWERED_OFF` | 待机时 SD NAND 断电。屏是熄的，对外仍报 `STORAGE_OK`，收到文件或设置请求先上电挂载 |
| `DRAINING` | `STORAGE_USB_MODE` |
| `EXPORTED` | `STORAGE_USB_MODE` |
| `REMOUNTING` | `STORAGE_USB_MODE` |

事件：挂载成功；挂载失败或运行中 I/O 错误；USB 配置完成（`USBD_EVENT_CONFIGURED`，边沿事件）；交接准备完成；主机弹出（`usbd_msc_get_popup()` 由假变真）；VBUS 断开（`USBD_EVENT_DISCONNECTED` 或 PA27）；USB 挂起（`USBD_EVENT_SUSPEND`）；待机断电请求；文件请求或亮屏。

| 状态 \ 事件 | 挂载成功 | 挂载失败 / I/O 错误 | USB 配置完成 | 交接准备完成 | 主机弹出 | VBUS 断开 | USB 挂起 | 待机断电请求 | 文件请求 / 亮屏 |
|---|---|---|---|---|---|---|---|---|---|
| `NO_MEDIUM` | 不可达 | 不可达 | MSC 报「无介质」，不进 U 盘模式（原 Q10） | 不可达 | 无动作 | 无动作 | 无动作 | 无动作 | 回 `NO_STORAGE` |
| `MOUNTING` | 扫描未完成的活动和 `/.incoming/*.ready`（第 9 节、MAPFORMAT 8.4）→ `READY`；有待交接 → `DRAINING` | → `UNREADABLE` | 记「待交接」 | 不可达 | 无动作 | 清「待交接」 | 无动作 | 记下，挂载完再断 | 排队 |
| `READY` | 不可达 | 执行「失去数据盘」（下文）→ `UNREADABLE` | → `DRAINING` | 不可达 | 不可达（MSC 未就绪时不会有读写） | 无动作 | 无动作 | 没有在途请求且记录状态是「未开始」→ 卸载、断电 → `POWERED_OFF`；否则拒绝（暂停中 FIT 文件还开着，保持上电） | 照常 |
| `UNREADABLE` | 不可达 | 无动作 | 块设备能初始化 → 置就绪 → `EXPORTED`（让电脑能格式化数据盘，提案）；否则报「无介质」 | 不可达 | 无动作 | 无动作 | 无动作 | 断电（不用卸载） | 回 `NO_STORAGE` |
| `POWERED_OFF` | 不可达 | 不可达 | 上电 → `MOUNTING`，记「待交接」 | 不可达 | 无动作 | 无动作 | 无动作 | 无动作 | 上电 → `MOUNTING` |
| `DRAINING` | 不可达 | 中止交接；没记「主机走了」→ 按 `UNREADABLE` 行的「USB 配置完成」处理，记了 → `UNREADABLE` | 清「主机走了」（拔了又插上） | 置就绪 → `EXPORTED`；期间记下了「主机走了」→ 直接 `REMOUNTING` | 记「主机走了」 | 记「主机走了」 | 无动作 | 拒绝 | 回 `STORAGE_BUSY` |
| `EXPORTED` | 不可达 | 无动作（电脑自己报错） | 无动作（电脑重新枚举，照常导出） | 不可达 | 清就绪 → `REMOUNTING` | 清就绪 → `REMOUNTING` | **保持**（见下） | 拒绝 | 回 `STORAGE_BUSY` |
| `REMOUNTING` | 重读布局、`LayoutInfo.revision` +1、地图文件重新扫描检查（MAPFORMAT 8.3）、检查 `/firmware/` 有没有新升级包（第 14 节）→ `READY`；有「待交接」→ `DRAINING` | → `UNREADABLE` | 记「待交接」 | 不可达 | 无动作 | 清「待交接」 | 无动作 | 拒绝 | 回 `STORAGE_BUSY` |

- **只在电脑枚举时进 U 盘模式**：接充电宝只有 VBUS，没有「USB 配置完成」，继续记录（ARCHITECTURE「U 盘导出」）。
- **「USB 配置完成」是边沿事件**，不能拒绝：在 `REMOUNTING` 里丢掉它，挂载完回到本地，电脑却一直以为盘在，永远进不了 U 盘模式。所以忙的时候记「待交接」，挂载完马上处理。挂载失败时（`MOUNTING`、`REMOUNTING` 遇到「挂载失败」）若记着「待交接」，按 `UNREADABLE` 行的「USB 配置完成」处理（块设备能初始化就导出给电脑），不清掉了事（2026-12-01 实现时补，表里原来没写）。`DRAINING` 同理：交接中出 I/O 错误而电脑还在，也按这一格处理；拔线后在交接完成前又插上，第二次「配置完成」清掉「主机走了」，否则交接完会回到本地，电脑却以为盘在（2026-12-01 审核时补）。
- 实现：`core/storage.c`（`storage_step`），测试 `host_test/test_storage.c` 逐格加上第 16 节的交错用例。「没有在途请求且记录状态是未开始」「块设备能初始化」两个条件由 `fs` 线程每次调用前填进 `storage_t` 的 `can_sleep`、`block_ok`。
- **电脑弹出但线没拔**：弹出后电脑不会再发 SET_CONFIGURATION，码表回到 `READY` 不会被再次拉进 U 盘模式。此时 USB 仍是已配置状态，所以 MSC 必须一直报「未就绪」：**就绪标志只在 `EXPORTED` 为真**，其余所有状态下电脑的读写都回 NOT READY，否则电脑可能读写码表正挂着的数据盘。
- **USB 挂起不退出**：电脑睡眠时总线挂起，但它的文件系统缓存里还挂着这个盘。码表这时收回去写，电脑醒来按旧缓存写回会写坏 FAT。所以挂起时保持 `EXPORTED`，只有弹出或断开才收回。不要把「挂起一段时间」当成电脑走了。
- **没弹出就拔线**：FAT 可能不完整（电脑写了一半）。`REMOUNTING` 挂载前读 FAT 表第 1 项的「干净」位：FAT32 是该项的 bit 27（字节 7 的 0x08），FAT16 是 bit 15；1 表示正常卸载过，0 表示还挂着没卸。bit 26（FAT16 为 bit 14）是「无 I/O 错误」位。出处是 SDK 自带的 `external/fsck/fat.c` 的 `checkdirty()`（Android fsck_msdos，BSD-2-Clause），没核微软 FAT 规范原文。Windows 挂载 U 盘时会不会清这一位、弹出时会不会置回，没实测。位是 0 时横幅提示「存储没有安全弹出，建议在电脑上检查」（文案以 ui.md 为准），要不要自动修复见 Q14。布局解析失败按 ui.md 用默认布局并提示，地图文件靠 MAPFORMAT 的挂载检查兜底。
- **「失去数据盘」**（I/O 错误，也用于关机前的卸载）：记录中按 ui.md 3.2 停止记录，已写部分保留；地图文件全部释放（MAPFORMAT 8.1）；进行中的落数据盘传输发 `TransferCancel{NO_STORAGE}`，`.part` 保留（PROTOCOL 11.6）；推 `DeviceStatus`。
- **`DRAINING` 里依次做**：
  1. 推 `DeviceStatus{storage: USB_MODE}`，从此文件类请求回 `STORAGE_BUSY`。
  2. 进行中的落数据盘传输发 `TransferCancel{STORAGE_BUSY}`，`.part` 保留（PROTOCOL 11.6）。`FIRMWARE` 传输写原始分区的升级暂存区，不受影响（第 3.2 节规则 3 的锁）。
  3. 地图引擎取消重画，文件全部进「释放中」，等在途读结束（MAPFORMAT 8.3）。
  4. 记录状态按 ui.md 3.2 走「保存中」，`rec` 写 FIT 结尾并关闭。插电脑时这次骑行是结束还是分段由 ui.md Q11 定，现行写法是结束。
  5. 日志强制落盘，生成 AGENTS.md，关闭所有文件，`sync`，卸载。
  6. 关 GNSS（第 7.1 节），发「交接准备完成」。
- 这些步骤在 `fs` 线程里顺序执行，期间到达的事件按表里 `DRAINING` 一行处理：只记下，等「交接准备完成」或中止时再看。
- 第 4 步的实现（2026-12-01）：`fs` 给 `ui` 发 `REC_EV_USB`，记录状态机照 ui.md 3.2 保存（没在记录就直接放行），`rec` 收到「去 U 盘」动作后回 `fs` 一条 `MSG_FS_RIDE_CLOSED`，`fs` 才做第 5、6 步。这条回复带交接序号（`storage_t.drain`，每进一次 `DRAINING` 加 1，经 `REC_EV_USB`、`ui`、`rec` 原样带回），`fs` 只认当前这次交接的（`storage_ride_closed_current`）：中止的交接迟到的回复不能让下一次交接提前卸载。5 s 没等到就照常往下走并记日志（FIT 写入 W7 接上后，保存要在这 5 s 内完成，且 `DRAINING` 期间 `fs` 仍要接受 FIT 写请求）。「失去数据盘」和「中止交接」给 `ui` 发 `REC_EV_STORAGE_FAIL`。第 2、3、5 步里的传输、地图、日志、AGENTS.md 和第 6 步关 GNSS 还没接，只打日志。
- 全速 USB 约 1 MB/s（推测），一个省级地图包几十 MB 要拷几十秒到一分钟。

### 10.3 CherryUSB 要打的补丁

CherryUSB 1.6.0 的 `usbd_msc.c` 里 `SCSI_testUnitReady` 永远回就绪，没有「未就绪」接口。要加一个就绪标志：未就绪时 TEST UNIT READY、READ、WRITE 回 sense「NOT READY」（无介质时回「MEDIUM NOT PRESENT」）。`usbd_msc_get_popup()` 是一个读取标志的函数，不是回调，`fs` 线程在 `EXPORTED` 状态下 200 ms 轮询一次（或在补丁里加回调）。补丁的放法见 Q13，记下基于的 CherryUSB 版本。

第二处：MSC 只导出数据盘那一段。SDK 例程 `sdcard_disk` 把整个块设备交给电脑（`CHERRYUSB_DEVICE_MSC_DEVNAME`），本项目的 MSC 读写回调经 `hal_block` 的数据盘分区访问：容量报数据盘的块数，LBA 加数据盘起点偏移，越界拒绝。这样电脑看不到原始分区，格式化也只格式化数据盘。开发板上数据盘是整张 TF 卡，偏移为 0。

2026-12-01 已做（Q13）：`port/sifli/cherryusb/usbd_msc.c` 是 CherryUSB 1.6.0 那份的拷贝，改动处标 `openride`。加了 `usbd_msc_set_ready(busid, ready, present)`：未就绪时 TEST UNIT READY、READ/WRITE(10/12)、READ CAPACITY、READ FORMAT CAPACITIES、VERIFY 回 NOT READY（`present` 为假时回 MEDIUM NOT PRESENT）。另修了上游的一处：弹出标志 `popup` 置位后从不清零，第二次导出时会被当成刚弹出，所以置就绪时清掉它。SDK 那份不编：`proj.conf` 里不开 `PKG_CHERRYUSB_DEVICE_MSC`，CherryUSB 的 SConscript 照样把 `class/msc` 放进头文件路径，不用从 SCons 里排除单个文件。越界检查是 `core/storage.c` 的 `storage_msc_lba`。没上板，Windows 对 NOT READY 的反应（是否反复重试、资源管理器显示什么）没看过。

## 11. 功耗与电源

| 场景 | 策略 |
|---|---|
| 骑行、亮屏 | SDK 低功耗指南 4.5 节：参考方案里亮屏时 HPSYS 只进 IDLE 不睡（sf32lb52.md M4）。这是 SDK 方案的做法，不是芯片硬限制。屏有 GRAM，两帧间能否进 light sleep 取决于背光 PWM 等外设在睡眠中能否保持，没查（推测，原型上试）。先按不睡做：`rt_pm_run_enter` 有 240/144/48/24 MHz 四档，合成和送屏时升到 240 MHz，完成后回低档；空闲时 WFI 自动降到 4 MHz（指南 4.3 节：前提是 EPIC、EZIP、LCDC、USB、SD 都空闲；52 还要把 `HPSYS_RCC_DBGR_FORCE_HP` 置 1；`hal_compose` 不经 LVGL 直接用 ePicasso 时，要自己调 `rt_pm_hw_device_start/stop` 报忙闲）。HCLK 换档时 8080 的 freq 要跟着重填。目标大核平均 3–8 mA（PROTOTYPE 第 5 节） |
| 记录中关背光 | 按 ui.md 3.2：记录中不熄屏，只关背光（半反半透屏仍可读），显示管线照常 |
| 两帧之间 | 所有外设操作按「一批做完再睡」排：GNSS 句子由 DMA 收齐再一次解析，IMU 用 FIFO 批读，SD NAND 写入攒到一个扇区以上再写 |
| 暂停或未开始、熄屏 | 按 ui.md 3.2 的超时进熄屏：屏进睡眠、LCDC 停，`map_visible = false`，BLE 连接间隔请求约 1 s（PROTOCOL 第 4 节），大核进 Deepsleep，小核维持手机连接；记录状态是「未开始」时数据盘卸载、SD NAND 断电（第 10.2 节 `POWERED_OFF`），暂停中 FIT 还开着，不断电；GNSS 暂停后保持一段时间再关（Q5）。IMU 运动唤醒、任意键、卡片类提醒唤醒 |
| 关机 | 第 11.1 节的顺序，进 Shutdown；长期存放用 BQ25622E ship 模式 |
| 光边、扬声器、传感器中心 | 光边按环境光调亮度，全灭超过 1 s 时 LED 驱动进关断（design/light.md 第 7 节）。功放只在出声时开（TCA9535 P06）。传感器中心现在有板就一直开（骑行前就能看到心率）；暂停熄屏时发 `SetPower{IDLE}`、关机时发 `SetPower{OFF}` 还没接（SENSOR-HUB.md 3.4）。中心串口收发期间大核不进会停外设的 Deepsleep |
| 片外时钟 | 8080 用 14.12/14.4 MHz、SD NAND 用 16 MHz，避开 B1I 和 L1/E1 的谐波；L5/B2a 避不开，靠布局（PROTOTYPE 第 4 节）。调频率时用 `core/clk_harmonic.c` 检查谐波，PC 上测 |

整机最大的耗电是 GNSS（跟踪时约 24 mA）。骑行中 GNSS 一直开，航位推算时也开着（要靠它判断出隧道）；暂停超过 Q5 的时长才关。

### 11.1 关机顺序与低电

K1 长按 3 s、3% 倒计时到、过热、未开始状态下熄屏 30 分钟（ui.md Q15，提案）、OTA 重启共用一条关机顺序，任何一步失败都继续往下走：

1. 记录状态不是「未开始」→ 按 ui.md 3.2 走「保存中」，`rec` 写 FIT 结尾。
2. `fs` 执行「失去数据盘」的后半段：释放地图、关文件、日志落盘、卸载，键值区写完。
3. 断开 BLE。
4. 按 PROTOTYPE 3.1：从唤醒源里去掉 PA24–PA26（K2–K4）、PA38（IMU）、PA44（电量计），只留 PA34（电源键）、PA27（插 USB）和 RTC。SD NAND 经 PA21 断电（Shutdown 后 IO 高阻，PA21 的 100 kΩ 下拉保证断电），进 Shutdown。

- **不响应关机的状态**：保存中、升级中（ui.md 第 4 节），U 盘模式下 K1 无动作。3% 倒计时在 OTA 的 `REBOOTING` 期间推迟（PROTOCOL 13.12 的提案），所以 `OtaApply` 的电量门槛要留够一次升级。
- **3% 怎么判**：ui.md 第 10 节说低温下电量会从 20% 直接跳到 3%。BQ27220 的电量百分比在电压骤降时可能滞后，所以除了百分比，电池电压低于门限（按电池规格书的放电截止电压加余量，待定）也触发倒计时。倒计时中接上 USB 电源，倒计时取消（ui.md 第 10 节）。
- **电压到截止线**（R2，2026-12-01）：电量计的电压连续 3 次低于 3400 mV（`core/power.h`，电池规格书到手前的提案：保护板截止 3.0 V 加 0.4 V 余量）就不等 3% 卡片的 30 s 倒计时，直接走关机顺序：先保存并关闭 FIT，保存完才断电（`rec` 状态机保证，`host_test/test_power.c`）。接近截止线时电量计改成每 2 s 读一次。短暂的压降（扬声器、Wi-Fi 上电）不算。未完成：充电芯片的状态寄存器还没读（`port/sifli/i2c_sensors.c` 只有探测），`sens` 把每次读数都当放电，所以插着 USB 给深度放电的电池充电时，电压在截止线下也会触发关机。写充电芯片驱动时把真实的「放电中」传给 `power_reading`，充电时它已经会清零（`test_power.c`）。
- **来不及保存就掉电**：靠第 9 节的「异常结束」恢复，最多丢最后一个 `sync` 周期（30 s）的记录（RECORDING.md 第 4 节）。
- **电源键 10 s 以上**：会触发 PA34 硬件复位和 BQ25622E 的整机断电复位，固件不把它用作别的功能（PROTOTYPE 2.4）。

## 12. 温度保护

- 来源：片内温度传感器（-40~125 °C，0.2 °C 分辨率，UM5201 8.2.2；SDK 的 `HAL_TSEN_Read` 返回整数 °C）；电池温度只有一个 NTC，接在 BQ25622E 的 TS 上，BQ27220 测的是板温，或由固件把 TS 读数写给它（PROTOTYPE 2.4）。
- 充电侧由 BQ25622E 按 JEITA 自己管，不依赖固件运行，但要固件每次开机写配置（PROTOTYPE 2.4）：
  - 把 `TS_ISET_WARM` 写成 00（45 °C 以上停充；默认只降电压不降电流）。
  - 停充用 `EN_CHG` 寄存器。它会被充电芯片的看门狗（默认 50 s）复位回「允许」，所以固件要定期喂充电芯片的看门狗，或者在不需要停充时关掉它。固件死机后最迟约 50 s 恢复充电，这是预期行为。
  - BQ27220 的参数存在 RAM 里，电量计每次上电都要由主控写入（CEDV 参数还没生成）。
- 固件只做充电芯片管不到的部分：放电侧高温时降背光、降大核档位、降 BLE 发射功率；超过上限时走第 11.1 节关机；低温时 `DeviceStatus.charge = CHARGE_PAUSED_TEMPERATURE`（停充时），电量读数可能跳变（ui.md 第 10 节）。
- 门限按 BOM Q11（工作 -20~60 °C、充电 0~45 °C）和电池规格书定，规格书还没拿到，具体数值待定。低温下屏和 SD NAND 的表现查不到（MAPFORMAT M12），冷柜实测前不做降级。

## 13. 看门狗、日志、崩溃转储

- 看门狗超时：开机时 `rt_hw_watchdog_init`（`rtos/rtthread/components/drivers/watchdog/watchdog.c`）用 `WDT_TIMEOUT`（Kconfig 默认 30）。`BSP_WDT_TIMEOUT`（默认 10）在 C 代码里没找到使用处。超时值自己设。
- **SDK 默认在空闲钩子里喂狗**：同一函数末尾调 `rt_hw_watchdog_hook(1)`，把喂狗挂进 idle 钩子。只要空闲线程能跑就一直喂，高优先级线程阻塞死锁查不出来。所以开机后调 `rt_hw_watchdog_hook(0)` 摘掉，改成只有 `wdt_mon` 喂。开了 PM 时还有 `iwdt_sleep` 定时器每 290 s 喂一次（`IWDT_SLEEP_TIMEOUT` 300 s），给睡眠期间用，保留。
- **`wdt_mon` 怎么判卡住**：不能要求每个线程每秒报到，因为 `fs`、`ble` 这类线程没有消息时本来就该一直阻塞，Deepsleep 时所有线程都不跑。所以按两类判：
  - 周期线程（`gnss`、`fusion`、`rec`、`ui` 亮屏时）：在「应该在跑」的状态下超过各自时限没报到，算卡住。熄屏或 U 盘模式时 `ui` 不算。
  - 事件线程（`fs`、`ble`、`nav`、`map_vec`）：队列里最老的一条消息等了超过时限还没被取走，算卡住。队列空不算。
  - 时限按线程定，`fs` 要容得下 SD NAND 的 `sync` 和键值区写入（实测前提案 10 s）。卡住时先把卡住的线程名和它的队列深度写进 NOR 的转储区，再停止喂狗。
- 复位原因（看门狗、崩溃、低电、正常）在下次开机时记进日志和 FIT 的 device_info 事件。
- 日志：RT-Thread ulog，环形缓冲在 RAM，`log` 线程空闲时交给 `fs` 写 `/logs/`，按大小轮转。U 盘模式前和关机前强制落盘。数据盘不可用时日志只留在 RAM 环形缓冲里，丢最旧的。
- 崩溃转储：SDK `middleware/coredump`（例程 `example/system/coredump`，支持分区模式和 minidump）+ CmBacktrace。转储写 NOR 的转储区（崩溃时不碰文件系统，也不经 `fs` 线程），下次开机由 `fs` 拷成 `/logs/crash-*.bin`，供 U 盘导出。转储不经 SD NAND，所以崩溃时 SD NAND 断电或正在 U 盘导出都不影响。程序在同一片 NOR 上原地执行，擦写时代码要在 RAM 里（第 19 节第 15 条）。

### 13.1 协处理器卡死（R1）

GNSS（LC29H）、传感器中心（nRF54L）各有自己的电源开关和复位脚，各配一个 `core/copro`。Wi-Fi 换成模组里的 AIC8800 以后不用它：驱动自己有超时，起不来时 `hal_wifi` 回 `UP` 不成（第 8.3 节）。

| 状态 | 电源 | 复位脚 | 离开 |
|---|---|---|---|
| `OFF` | 关 | — | 要用 → `UP` |
| `UP` | 开 | 放开 | 收到字节：重试次数清零。静默超过时限：第一次 → `RESET`，第二次 → `CYCLE`，再一次 → `FAILED` |
| `RESET` | 开 | 按住 20 ms | → `UP` |
| `CYCLE` | 关 500 ms | — | → `UP` |
| `FAILED` | 关 | — | 不用了再要用时从头来 |

- 静默时限：GNSS 3 s（每秒都有 NMEA），传感器中心 4 s（提案，实测再调）。中心没连上传感器时本来就不说话，所以半个时限没字节就发一条 `GetInfo`，回复的 `HubInfo` 算活着。
- 只动出问题的那一颗，记录不中断：GNSS 断了 `fusion` 进航位推算；中心断了，它连的传感器全部报断开（`OPENRIDE_BLE_SENSORS_57X` 时 57X 自己的蓝牙传感器照常）。每次复位或重新上电后中心推 `HubInfo`，`hub` 线程重发密钥和名单。放弃时发给 `ui` 出一条故障横幅（第 13.2 节的文字）。
- 测试：`host_test/test_copro.c` 测升级的阶梯、复位后应答就恢复、探测节奏；再跑一段 120 s 的骑行：GNSS 30 s 时卡住、复位后恢复，中心 60 s 起一直不应答被放弃，全程记录状态一直是「记录中」，FIT 每秒一条记录不缺。`test_hubctl.c` 测中心复位、57X 复位中心后名单重发。

### 13.2 开机自检（R4）

开机逐个检查，坏一个只关和它有关的功能，其余照常（`core/selftest.h`）：

| 器件 | 怎么查 | 坏了关什么 | 横幅 |
|---|---|---|---|
| IMU | 读 LSM6DSV16X 的 ID | 运动唤醒、航位推算的陀螺（推算照常，只是转弯跟不上，按路线或原方向直走）、刹车事件 | 运动传感器故障：刹车提示关闭，推算位置不跟转弯 |
| 气压计 | 读 BMP581 的 ID | 气压海拔、坡度、爬升（改用卫星海拔） | 气压计故障：海拔改用卫星定位 |
| GNSS | 上电后静默时限内有 NMEA（第 13.1 节） | 自己的定位（改用手机的 `PhoneLocation`） | 定位模块故障：改用手机定位 |
| ANT（传感器中心） | 中心的 `HubInfo`（上电推送或 `GetInfo` 的回复） | 中心连的传感器：ANT+，默认还有蓝牙的 | ANT+ 模块故障：只连接蓝牙传感器（D52M 时的文字，O3 下不准，待改 `ui/text.def`） |
| 存储 | 卡应答、能读扇区 0 | 记录、地图、日志 | 沿用存储故障的横幅（ui.md 3.2） |

- 各线程本来就按探测结果决定用不用这颗器件（`sens` 的 `imu`、`baro`，`gnss`、`hub` 的串口），自检只把结果告诉界面，不另存一份开关。
- 只有 `OPENRIDE_PRODUCT_BOARD` 打开时报故障（开发板上这些器件本来就没有）。
- 测试：`sim/test_ui.c` 的 `selftest_banners`（每个坏的器件一条横幅，好的不出）；IMU 不出数据时的推算在 `host_test/test_fusion.c`，协处理器放弃在 `test_copro.c`。2026-12-01 删了 `selftest_features()` 功能屏蔽表：产品代码不读它，它的测试守不住任何行为。

## 14. OTA

2026-12-01 改（R3，用户定）：**双分区，新固件启动失败自动退回；按键组合开机必进 USB 刷机**。

- **两个槽**：NOR 上槽 A、槽 B 各 5 MB（第 10.1 节）。升级包写进没在用的那个槽，原来的固件不动。57 的程序在 NOR 上原地执行，镜像要按运行地址链接，所以升级包里带两份镜像（链接到槽 A 的和链接到槽 B 的），写哪个槽就用哪份。这是 MCUboot「direct-xip」模式的做法。
- **启动记录**（`core/boot.h`，NOR 的 `OPENRIDE_BOOT_RECORD`）：哪个槽已确认、哪个槽在试用、试了几次。写完新槽：试用槽 = 它、次数清零。每次开机二级引导：有试用槽且次数没到 3 → 次数加 1，从试用槽启动；到了 3 → 丢掉试用槽，从已确认的槽启动。新固件所有被 `wdt_mon` 监视的线程正常跑满 60 s 就确认自己（`port/sifli/bootrec.c`）。新固件死机或卡住会被看门狗复位，算一次试用，3 次后旧固件自己回来。记录写成两份交替的副本，带序号和 CRC，写到一半掉电时用旧的那份。测试：`host_test/test_boot.c`。
- **按键进 USB 刷机**：按住 K5 再按 K1 开机。K5 同时经二极管拉芯片的启动模式脚，芯片的启动 ROM 看到启动模式就不跑闪存里的程序，直接进 USB（CDC）和串口的下载模式。这条路径在掩膜 ROM 里，闪存里的程序和引导怎么坏都能用。依据：SDK `example/boot_loader/project/sf32lb57x/board/main.c` 的 ROM 版（`CFG_BOOTROM`）在 `hwp_hpsys_cfg->BMR` 置位时进 `cdc_acm_init` 加串口的下载循环（推测量产芯片的 ROM 就是这份源码，没上板核实）。要硬件配合：K5 到启动模式脚的接法写进引脚表（第 4.1 节）。
- **没做**：二级引导里读启动记录、选槽的那段（要从 SDK 的 `example/boot_loader/project/sf32lb57x` 复制一份引导工程改 `boot_images_help`，现在用的是 SDK 原样的引导，只会从槽 A 启动）；升级包带两份镜像的打包；BLE 和 U 盘写槽 B。

下面是换 57 之前按单暂存区写的流程，入口和用户确认照用，写入目标从「暂存区」改成「另一个槽」：

- **SDK 现成的升级不是 A/B**：DFU V2 由 bootloader、用户固件、独立的升级子程序（`DFU_V2_LOADER` 分区）组成，把镜像直接写进目标分区，没有暂存区和回滚（PROTOCOL 13.12 引 `dfu_v2.md`；`example/ble/peripheral_with_ota` README 写的是「包下到下载区 → 重启进 `dfu.bin` → 解压覆盖原位置 → 再重启」）。SDK 另有 pingpong 方案（`example/ble/central_and_peripheral_with_pingpong_ota`）：ptab 里多划一块和主程序一样大的区，bootloader 里自己加跳转逻辑；例程演示的是 58 系列 NAND，52 上没有例程，SD NAND 上也没有。52 的 bootloader 有源码（`example/boot_loader/project/sf32lb520/board/`），能改。
- **两条入口，一个状态机**：
  - BLE：`TRANSFER_FIRMWARE` 写升级暂存分区，状态按 PROTOCOL 13.12 的表（`IDLE → RECEIVING → VERIFIED → WAITING_USER → REBOOTING`）。
  - U 盘：用户把升级包放进 `/firmware/`。退出 U 盘模式、挂载完成后，`fs` 发现新包就校验并拷进同一个暂存区，进 `VERIFIED`，再按同一张表走 `WAITING_USER`，屏上弹的是同一张「现在升级？」卡片（ui.md 第 3 节「固件升级」）。拷完后把 `/firmware/` 里的包删掉，免得下次挂载又被发现。
  - 两条入口同时来时，暂存区只有一个，后到的按 PROTOCOL 表里 `RECEIVING`、`VERIFIED` 行处理（BUSY 或替换）。
- **重启后谁来写**：`OtaApply` 确认后写触发标志重启，升级子程序从暂存区读包、交给 DFU V2 引擎写目标分区（PROTOCOL 13.12 的方案，推测，未验证，T6）。暂存区里的包在新固件自确认前保留，写入中断电时升级子程序下次开机从暂存区重写。
- **自确认**：新固件启动后所有被 `wdt_mon` 监视的线程正常运行 60 s（提案），就清暂存区、回到 `IDLE`，下次手机连上时上报 `OtaStatus`。不以「连上手机」为条件，因为 U 盘升级时可能没有手机（PROTOCOL 13.12 已按此改）。
- **BLE 升级的另一条路**：SDK 有 `dfu_v2` 中间件和 `example/ble/peripheral_with_ota` 例程，走 SiFli 自己的 GATT 服务，不走本项目协议，不用。升级包制作工具 `imgtoolv37.exe` 只有 Windows 可执行文件。
- LCPU 补丁和固件一起打包，版本绑定。
- 升级包要不要签名：PROTOCOL D1。

## 15. WASM 插件运行时（预留，后做）

- 运行时选 **WAMR**（Apache-2.0 WITH LLVM-exception，与 Apache-2.0 兼容）。它的仓库有 RT-Thread 平台层，本次没有在 SDK 里编译验证。
- 解释器模式即可（插件 1 Hz 算一个数），不开 AOT/JIT。
- 不做权限限制（2026-12-01 定）：宿主接口（公开契约，带版本号）开放全部固件能力：骑行数据快照、数据格、提醒、光边动画、无线、文件系统、电源。光边动画只过 design/light.md 第 9 节的两条全局安全规则。插件数据由 `rec` 写进 FIT 开发者字段。
- 现在只做两件事：`plugin` 线程的位置留好；第 17 节各快照结构设计时考虑以后按版本号暴露给插件（暴露的是一份合成的只读视图，不是内部快照本身）。

## 16. PC 上的单元测试

`core/` 全部在 PC 上编译（CMake + Ninja + 宿主机 clang/gcc）。断言用自写的 `host_test/check.h`（四个宏，不引入测试框架；原计划的 Unity 用不上）。工具链见 Q16（2026-12-01 已装）。

```bash
. .toolchain/env.sh
cmake -S firmware/host_test -B firmware/build/host -G Ninja -DCMAKE_C_COMPILER=clang -DFIT_PYTHON="$FIT_PYTHON"
cmake --build firmware/build/host && ctest --test-dir firmware/build/host
# 蓝牙传感器由 57X 连的那一种（第 8.1 节），CI 两种都跑
cmake -S firmware/host_test -B firmware/build/host-57x -G Ninja -DCMAKE_C_COMPILER=clang -DFIT_PYTHON="$FIT_PYTHON" -DOPENRIDE_BLE_SENSORS_57X=ON
cmake --build firmware/build/host-57x && ctest --test-dir firmware/build/host-57x
```

同一套构建还编进了传感器中心的帧、消息编解码和主控侧客户端（`sensor-hub/common`、`sensor-hub/host`），以及中心逻辑的电脑测试 `hub_frame`、`hub_flow`（源码在 `firmware/sensor-hub/test/`，那里的 CMake 也能单独跑）。

工具链由 `bash Tools/setup.sh host sim`（重新生成字库再加 `fonts`）装进 `.toolchain/`，版本、来源和 SHA-256 写在脚本里，`.toolchain/env.sh` 设好 `PATH`、`NANOPB_DIR`、`FIT_PYTHON`、`SDL2_DIR` 和 `OPENRIDE_TOOLCHAIN`（DEVELOPMENT.md）。

界面字体由 `python -I firmware/tools/gen_fonts.py` 生成到 `firmware/ui/fonts/`（生成物进仓库，改了 `ui/text.def` 或 `ui/fields.def` 后重跑），体积见 ui.md 14.3。

Linux 上用系统的 gcc、cmake、ninja，把上面命令里的 `clang` 换成 `gcc`（还没在 Linux 上跑过）。

`FIT_PYTHON` 指向装了 fitdecode（MIT，只在测试里用）的 Python，`fit_readback` 用它把 `test_fit` 写出的 FIT 文件读回核对；不给就跳过这一项。

查内存越界时另建一份带 AddressSanitizer 的构建：`cmake -S firmware/host_test -B firmware/build/asan -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all -g" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"`，再 build 和 ctest。llvm-mingw 自带运行时（2026-12-01 跑通）。`-fno-sanitize-recover=all` 不能省：不加时 UBSan 只打印报告，测试照样通过。

| 模块 | 测什么 |
|---|---|
| `link` | 信封编解码往返；乱码解码失败；满载的 `TransferChunk` 加分片头放得进一个 ATT 包；最大的 `PhoneMsg` 放得进重组缓冲；底图边长 240×320 → 448、320×480 → 640（和 App 同一组数） |
| `vectors` | `proto/testdata` 的共享向量（App 的 protoc lite 写出）：nanopb 解开、抽查字段、编回去字节相同；MTU 23 的分片重组后等于原消息 |
| `geo` | 距离；路线匹配（偏离距离、沿线距离、所在段方向）；按沿线距离取点，超出终点时停在终点 |
| `coach` | 参数版本不符被拒；W'bal 消耗与恢复；NP、IF、TSS 的已知值 |
| `recording` | `meta.json` 的格式版本和时间锚；各流的行解析，坏行被跳过并计数；多流按 `t_ns` 合并 |
| `frag`、`txq` + nanopb 生成代码 | 编解码往返；分片跳号、缺 START、超 `max_message`；三队列严格优先，控制消息最多等一个分片 |
| `xfer` | PROTOCOL 11.4、11.5 逐格；交错用例（测试手动控制各异步结果的到达顺序）：旧帧的块在新帧 Begin 之后到达、断线后同 sha256 续传、`VERIFYING` 中断开 |
| `fit` | 生成的文件用公开的 FIT 解析工具读回（测试时可用 Python `fitdecode` 一类读，读工具只在测试里用，不进固件）；断电恢复后文件可读；任意时刻断电最多丢 30 s，计圈和暂停立刻落盘（RECORDING.md 第 4 节） |
| `power` | 电压到截止线：短暂压降不算，持续低才触发一次；记录中先保存再关机 |
| `copro` | 第 13.1 节的阶梯：静默 → 复位 → 重新上电 → 放弃；复位后应答就恢复；探测节奏；120 s 骑行里 GNSS 卡住又恢复、传感器中心一直不应答，记录不中断 |
| `hubctl` | 中心复位（`HubInfo{req 0}`）后先发密钥再发名单，连上的传感器报断开；回复显示缺密钥或 57X 不同步时重发；57X 复位中心时只报断开、等中心开口；探测是 `GetInfo`；不兼容的中心什么都不发；名单按开关过滤（`OPENRIDE_BLE_SENSORS_57X` 时只含 ANT+）；没有名单时开扫描、每种类型只收第一个、凑齐后停，被拒的扫描隔 10 s 再要；没有密钥时不收 ANT+ 设备；名单变更时移出的传感器报断开。两种开关各编一遍跑 |
| `hub_frame`、`hub_flow` | 见 SENSOR-HUB.md 第 8 节 |
| `wifi` | 第 8.3 节逐格；记录中请求开 Wi-Fi → 排队；Wi-Fi 进行中开始记录 → Wi-Fi 先关、迟到回复丢弃；随机顺序下两个无线不同时开 |
| `boot` | A/B 槽：好的新固件被确认，坏的试 3 次后退回，写到一半掉电用旧副本 |
| `panel` | 识别脚选屏；两份初始化序列放进控制器模型：醒来、开显示、16 位色、SLPOUT 后等够 120 ms、解锁成对；坏表停在半截；窗口越界被拒 |
| `csv`、`agents_md` | 固定输入下的输出 |
| `layout` | 布局文件解析：正常、缺字段、未知字段名、`plugin:` 字段、语法错时报出行号。代码在 `ui/ui_fields.c`（要 cJSON），测试在 `firmware/sim/test_ui.c` |
| `ui`（`firmware/sim/test_ui.c`） | 文案表和字段名的每个字在各中文字库里都有；ui.md 第 4 节的按键规则：暂停页 K3 结束即保存并显示骑行摘要、保存中按键无动作、未记录时长按 K4 不计圈、K5 的短按 / 双击 / 长按和它在菜单、卡片、熄屏时无动作、长按 K1 3 s 先保存再关机；3% 卡片 K1 关不掉、插电取消倒计时；同 id 的插件提醒替换不重复排队；横幅从第一次显示起计时，偏航卡片一次偏航只弹一次；ui.md 第 3.2 节：存储故障时不能开始记录、记录被存储停止的卡片排在转向卡片前，5 分钟熄屏、唤醒键不执行动作、未开始时再过 30 分钟关机；手机、传感器、到达横幅随 model 变化，没显示就恢复的删掉；传感器掉线的格显示 `--`；手机断开时地图角标「沿用底图」 |
| `nmea` | 校验错、半句、超长句、跨缓冲边界（逐字节喂）、RMC 和 GGA 先后不限地配对、时间不同的不配对、没定位的历元照样输出、GSV 的 C/N0。2026-12-01 用的是 NMEA 规范里的经典例句和拼出来的句子；手机录的真实句子（RECORDING.md 的 `nmea.txt`）和 LC29H 的真实句子还没有，有了再加 |
| `mirror`（USB 画面镜像） | 矩形在任意切分和前置乱码下都能还原；超大矩形被跳过；按键和 NMEA 包 |
| `sensor` | 心率、CSC、功率特征值按 SIG 布局解析，截断的包被拒；踏频和轮速跨计数器回绕，连续 3 次同一事件时间后归零 |
| `fusion` | 第 7.2 节状态 × 事件逐格，每个守卫一条（例如 `DR_LOST` 收到达标历元不进 `REJOIN`）；合成隧道骑行（`host_test/tunnel_ride.c`）写成 RECORDING.md 格式再经 `core/replay` 回放，逐场景打印位置误差并检查门限（7.2「隧道场景误差」）；手机录的真实隧道回放还没有 |
| `map`（`map_file`、`map_style`、`map_vec`） | 见 MAPFORMAT 第 15 节。真实文件部分要先跑 `firmware/tools/fetch_testmap.sh` 下载 `macau.map`；没有文件时 ctest 把 `map` 记为跳过，合成文件部分照跑，失败照报 |
| `nav` | PROTOCOL 13.3 码表侧表格逐格；5 s 没有 `NavState`；`route_id` 对不上时每个只发一次 `RouteRequest` |
| `rec` | ui.md 3.2 逐格和三条守卫（保存中 K4 不触发第二次保存等） |
| `storage` | 逐格；交错用例：`REMOUNTING` 中来「配置完成」、`DRAINING` 中拔线、`DRAINING` 中拔线又插上、`DRAINING` 中 I/O 错误、中止的交接的保存回复在下一次交接中迟到、弹出未拔线时电脑读写被拒；MSC 读写越过数据盘分区被拒 |
| `ota` | PROTOCOL 13.12 表逐格；BLE 和 U 盘两个入口同时来 |
| `voice` | PROTOCOL 13.13 的片段拼接：跳号丢弃、超长丢弃、新导航片段取代旧的；交错用例：旧片段的最后一条在新片段 `seq 0` 之后到达、播放中断开 |
| `antp` | 功率、速度踏频、速度、踏频、心率、雷达数据页解码（解码器在中心上跑）。D52M 驱动（`ant`、`ant_msg`）的测试随驱动删掉 |
| `radar` | Varia V1：按跟踪号用相邻两帧距离差算接近速度、快速接近带回差、心跳包清空、断流判断开；ANT+：左右侧换成协议的取值、第 49 页不来时那 4 个槽过期；`RadarData` 里接近速度未知时不填 |
| `sensors` | 每个角色一个来源；默认 ANT+ 顶替 BLE；用户选定后只认那一个来源；静默 5 s 值从快照去掉；心率 0（没贴皮肤）不算读数；ANT+ 16 位轮转计数回绕；送 `fusion` 的轮转计数只取速度来源，换来源不跳；中心的雷达视图不变时不算静默，中心报 `connected = false` 或断开时立刻让出角色 |
| `model` | W'bal 恢复时间常数可调；功率区间；按前方坡度的目标功率（上限、下坡不给）；换挡建议：保持 4 s 才出、换档后静默再判、下一档离习惯更远时不提示、冲刺、下坡、停车、滑行不提示；电子变速没齿数时只给方向；踏频习惯慢慢学 |
| `event` | `RideEvent` 编号连续；持续类事件有始有终（转向、来车、刹车的 `active = false` 一定发）；重连后补发当前状态；编码不超过 26 字节 |
| `light` | 内置动画在 6 颗和 12 颗下都过安全校验，插件反例被拒；design/light.md 第 4 节的裁决：转向抢走肩膀时换挡整个丢弃、快速接近 > 转向 > 一般接近、coach 层排队超过 3 s 丢弃；drop / restart / resume / follow / defer 各一条；同 id 循环只改参数；数据色交叉淡化；交错：同一组触发不同顺序结果相同、排队中的动画在占位者取消后开始；输出的灯珠平均、gamma、环境光下限、夜间系数 |
| `cue` | 转向按距离换节奏、近转向提示音只响一次；开始、暂停、保存、计圈的边沿；偏航接重算、回到路线；来车接近被长时间转向挡住后仍会显示；放电跌破 20%、10% 各一次低电量光边和不受提示音开关影响的三短，充电时不提示；已配对传感器掉线和重连；航位推算的底层光边盖过记录中、自动暂停，手动暂停后继续骑行时回来 |
| `key5` | 短按、双击、长按；分配了双击时短按等 300 ms，没分配不等；唤醒屏幕那一下的松开不算；按满 0.8 s 后在下一次轮询前松开仍算长按 |
| `audio` | IMA ADPCM 块（505 个样本）往返；提示音不被打断、导航语音取代旧的并打断插件语音、车铃打断一切；音量 0、语音关、Opus 不播；出声期间和之后 200 ms 气压读数无效 |
| `als`、`brake`、`status` | 环境光的暗 / 亮边沿有回差、一次阴影不算；刹车：急停开始和结束各一次，颠簸、慢速不算；`DeviceStatus` 的重发规则和 `color_scheme_now` |
| `map_vec` | 按规范逐字节写出的小 `.map` 解码、损坏与截短；样式解析；渲染出的颜色、代号过期被丢弃、车头朝上文字逐像素一致；道路取数；真实 `.map` 全部瓦片解码（`host_test/test_map.c`，MAPFORMAT 第 15 节） |
| `clk_harmonic` | 已知命中和不命中的频率 |

状态机都写成 `<模块>_step(&状态, 事件, &动作表)`：只改状态、填动作表，不碰硬件，动作由线程执行。测试只喂事件、看状态和动作表。

PC 模拟器（第 5.6 节）用来看界面和自动截图，不算单元测试。

## 17. 第一批要写的模块

按依赖顺序。开发板只有一块 DevKit-LCD-1-A128R16，不接屏、不接 GNSS 和 IMU（PROTOTYPE 第 6 节），所以「板」一列多数是「PC」或「开发板（无屏）」。每项做完的标准是「交付」一列能演示，且第 16 节对应模块的测试通过。

| 编号 | 模块 | 交付 | 在哪做 |
|---|---|---|---|
| W1 | 工程骨架：`firmware/project` + `boards/devkit_lcd`，分区表，`host_test/` CMake 空跑，`sim/` 空窗口；看门狗改由 `wdt_mon` 喂（第 13 节）；FlashDB 在块设备上的适配层 | 开发板能编译、下载、打印日志；PC 上模拟器能开窗口 | 开发板 + PC |
| W2 | `hal_display` 的模拟器实现和 USB 镜像实现、`Tools/frame_viewer`、`hal_compose`：ePicasso 旋转一张 512×512 测试图 | 模拟器和电脑查看程序显示同一画面；测得每帧合成耗时 | PC + 开发板（无屏） |
| W3 | `hal_block` + `fs` 线程 + 记录写入：TF 卡改 16 MHz 后的连续写速度；存储状态机 + CherryUSB MSC 两处补丁 + 拷贝速度；崩溃转储写原始分区 | 数据盘和 U 盘实测速度 | 开发板 |
| W4 | `hal_ble` 选栈验证：ZBT 外设 1 + 中心 3 同时连接，数字比较配对，测连接稳定性和推图吞吐 | 决定第 8.2 节 | 开发板 |
| W5 | `nmea` + `fusion` 的 `NO_FIX`/`PHONE`/`GNSS`，用手机录的回放数据 | 模拟器里回放一段骑行，打印定位和融合状态 | PC |
| W6 | `frag` + `txq` + `xfer` + nanopb 生成 + 底图接收、换帧、显示 | 手机推一张图，码表平移旋转（需要 App 的推图功能） | 开发板（无屏） |
| W7 | `rec` + `fit` + `csv` + `agents_md` + `layout` | 回放一段骑行后导出，电脑上能读 | PC，再上开发板 |
| W8 | `fusion` 的 `DR`/`REJOIN`/`DR_LOST` + 轮速、IMU | 回放手机录的「进隧道—出隧道」数据，测试通过 | PC |
| W9 | `hal_uart_gnss` + 1PPS、IMU 和气压计驱动 | 接真模块，串口日志打印定位 | 开发板 + 模块（v0.1 定型前，PROTOTYPE 6.4 节） |
| W10 | 真屏：KD028 一类屏经转接板 8080 点亮，14.12 MHz | 真屏显示，和模拟器截图一致 | 开发板 + 转接板 |
| W11 | 2026-12-01 新定的硬件对应的模块：`sensors` 合并线程、`model`（换挡建议）、`audio`（模拟器里用电脑声卡放 `VoiceClip`）、`light`（模拟器里画光边）、`RideEvent` 广播、自定义键 K5 | 模拟器回放一段骑行，光边、提示音、换挡建议、雷达竖条都能看到 | PC |
| W12 | 传感器中心（nRF54L）、扬声器、LED 驱动、环境光、TCA9535 的驱动 | 真机经中心收到 ANT+ 和蓝牙的功率、雷达数据，扬声器放语音片段 | v0.2 板 |

进度（2026-12-01）：W1 除下载、打印日志（没有板子）和 FlashDB 块设备适配层外完成：工程、看门狗由 `wdt_mon` 喂、线程骨架，`sf32lb52-lcd_a128r16` 编译通过。W2 的镜像和查看程序完成（模拟器样本流测过），ePicasso 和每帧耗时要上板。W3 的状态机、MSC 补丁、TF 卡 16 MHz 写好，速度要上板测。W4 的 ZBT 外设 + 中心代码写好并编译通过，连接、配对、吞吐要上板。W5 的 `nmea` 写好并接进 `gnss` 线程。

核心接口（第一批固定下来，后面只加不改）。类型名里的 `xxx_t` 没列出定义的，由实现者在对应头文件里定。

```c
/* core/fusion.h —— 第 7 节 */
typedef enum { FUS_NO_FIX, FUS_PHONE, FUS_GNSS, FUS_DR, FUS_REJOIN, FUS_DR_LOST } fusion_state_t;
void fusion_on_gnss(fusion_t *f, const nmea_fix_t *fix);         /* fix 无效也要喂，驱动事件 B、C */
void fusion_on_imu(fusion_t *f, const imu_sample_t *s, size_t n);
void fusion_on_wheel(fusion_t *f, uint32_t cum_revs, uint16_t last_evt_1024s);
void fusion_on_cadence(fusion_t *f, uint32_t now_ms, float rpm);  /* 每个踏频读数；3 s 没有 = 无踏频（2026-12-01 加） */
void fusion_on_baro(fusion_t *f, uint32_t now_ms, float hpa);
float fusion_baro_alt_m(float hpa);                               /* 标准大气的气压海拔，模拟器显示海拔也用它 */
void fusion_set_roads(fusion_t *f, fusion_roads_fn fn, void *ctx);  /* 矢量地图的道路几何，NULL 表示没有 */
fusion_speed_t fusion_speed_source(const fusion_t *f);            /* 7.2「速度来源」，现算 */
void fusion_on_phone(fusion_t *f, const phone_loc_t *loc);       /* NULL 表示手机位置失效（事件 H） */
void fusion_set_route(fusion_t *f, const route_t *r);            /* NULL 表示无路线 */
void fusion_tick(fusion_t *f, uint32_t now_ms);                  /* 至少 1 Hz：历元缺失、手机位置过期、无轮速时的推算（2026-12-01 加） */
fusion_state_t fusion_get(const fusion_t *f, snap_pos_t *out);
int fusion_location_source(fusion_state_t s);   /* 7.2 表的 LocationSource 投影；NO_FIX 返回 UNSPECIFIED，不发 DeviceLocation（2026-12-01 加） */

/* core/snap.h —— 快照发布，每份快照一个写者（第 3.2 节） */
typedef struct {                  /* 写者：fusion */
    int64_t  utc_ms;
    double   lat, lon;            /* WGS-84；FUS_NO_FIX 时无意义 */
    float    alt_m, speed_mps, heading_deg, hacc_m;
    bool     heading_valid;       /* 低速时 false，地图冻结旋转角 */
    bool     alt_valid;           /* 2026-12-01 加：没有海拔时 FIT/CSV 不写 */
    fusion_state_t state;
    uint32_t dist_m;
} snap_pos_t;

typedef struct {                  /* 写者：ble。每个量带「有没有」，没连上不是 0 */
    uint8_t  present;             /* SNAP_HAS_HR | SNAP_HAS_POWER | SNAP_HAS_CADENCE | SNAP_HAS_SPEED */
    uint16_t hr_bpm, power_w, cadence_rpm;
    float    wheel_speed_mps;
} snap_sensor_t;

void snap_publish(snap_slot_t *slot, const void *src, size_t n);   /* 关调度拷贝。要关调度，实现放 port/，core/snap.h 只有类型 */
void snap_read(const snap_slot_t *slot, void *dst, size_t n);

/* core/rec.h —— ui.md 3.1、3.2 */
typedef enum { REC_IDLE, REC_ACTIVE, REC_AUTO_PAUSED, REC_PAUSED, REC_SAVING } rec_state_t;   /* 2026-12-01 去掉 PENDING_SAVE：结束即保存 */

/* core/nmea.h —— 第 7.1 节。回调带 ctx，调用方传自己的上下文进来 */
void nmea_feed(nmea_t *p, const uint8_t *buf, size_t n,
               void (*on_fix)(void *ctx, const nmea_fix_t *fix), void *ctx);

/* core/frag.h、core/txq.h、core/xfer.h —— PROTOCOL 第 5、6、11 节 */
/* 返回 1 表示收齐一条消息，*msg 指向 rx 内部缓冲，下次调用前有效；0 表示还没收齐；负数是错误 */
int  frag_feed(frag_rx_t *rx, const uint8_t *att_payload, size_t n, const uint8_t **msg, size_t *msg_len);
int  txq_push(txq_t *q, txq_class_t cls, const uint8_t *msg, size_t n);
int  txq_next_fragment(txq_t *q, uint16_t mtu, uint8_t *out, size_t *n);
xfer_state_t xfer_rx_step(xfer_rx_t *x, const xfer_event_t *ev, xfer_actions_t *out);   /* PROTOCOL 11.5 */
xfer_state_t xfer_tx_step(xfer_tx_t *x, const xfer_event_t *ev, xfer_actions_t *out);   /* PROTOCOL 11.4 */

/* core/fit.h —— 第 9 节 */
int  fit_begin(fit_t *e, const fit_file_info_t *info, fit_sink_t sink);
int  fit_record(fit_t *e, const snap_pos_t *p, const snap_sensor_t *s, const fit_dev_field_t *extra, size_t n_extra);
int  fit_timer(fit_t *e, bool running, int64_t utc_ms);   /* 暂停、继续写 timer 事件（2026-12-01 加） */
int  fit_lap(fit_t *e);
int  fit_end(fit_t *e);
int  fit_recover(fit_source_t src, fit_sink_t sink, uint16_t ftp_w);   /* 断电后补结尾；ftp_w 用于 session 的 IF/TSS */

/* core/storage.h —— 第 10.2 节，枚举前缀 STO_ */
typedef enum { STO_NO_MEDIUM, STO_MOUNTING, STO_READY, STO_UNREADABLE, STO_POWERED_OFF,
               STO_DRAINING, STO_EXPORTED, STO_REMOUNTING } storage_state_t;
typedef enum { STO_EV_MOUNT_OK,
               STO_EV_FAILED,           /* 挂载失败或运行中 I/O 错误 */
               STO_EV_USB_CONFIGURED, STO_EV_DRAINED, STO_EV_HOST_EJECT, STO_EV_VBUS_OFF,
               STO_EV_USB_SUSPEND, STO_EV_SLEEP_REQ, STO_EV_WAKE } storage_event_t;
typedef struct { storage_state_t state; bool pending_export, host_left, pending_sleep; } storage_t;
/* 只改 *st 和 *out，不碰硬件；out 里的动作由 fs 线程执行 */
storage_state_t storage_step(storage_t *st, storage_event_t e, storage_actions_t *out);
```

## 18. 待定项

没定之前按「建议」一列做。

| 编号 | 问题 | 建议和依据 |
|---|---|---|
| Q1 | BLE 主机栈用 ZBT 还是 SiFli 闭源栈 | ZBT（第 8.2 节）。W4 跑不通再退回，`hal_ble.h` 不变 |
| Q4 | A/B 双槽 + 启动失败自动回滚，什么时候做 | 2026-12-01 用户定现在做（R3），见第 14 节；二级引导的选槽还没写 |
| Q5 | 暂停多久后关 GNSS | 10 分钟，可设置。依据：暂停不久就重新出发时 GNSS 不用重新搜星；一直开着待机电流高两个数量级（PROTOTYPE 第 5 节） |
| Q6 | 地图刷新频率 | 先 1 Hz，原型上看效果，MAPFORMAT 的上限是 5 Hz |
| Q7 | 航位推算最长距离 | 5 km 后进 `DR_LOST`，贴路线推算时不限（误差小）；不在路线上就不贴，照样受限 |
| Q9 | 当前导航路线是否存卡（PROTOCOL 14 节「路线是否存卡由固件定」） | 存 `/routes/.active`，重启后恢复，重连时 `RouteRequest` 带它的 `route_id`。依据：死机重启后不用等手机重发就能继续导航 |
| Q11 | 线程优先级的具体数值 | 按第 3.2 节表里的数值。依据见表前一段。W4 测推图吞吐时如果 `ui` 卡顿或 BLE 掉线，再调 |
| Q12 | 数据页布局文件的格式 | `/config/layout.json`，JSON，用 SDK 自带的 cJSON 1.7.17（MIT）解析，和样式文件用同一个解析器。结构：`{"version":1,"pages":[{"cells":6,"fields":["speed","hr",...]}]}`；`cells` 取 ui.md 6.1 的格数；字段用固定的英文键，每个 ui.md 6.2 的字段一个，插件格写 `plugin:<source_id>/<key>`。字段键表是 App 和固件共用的公开契约，唯一来源是 ui.md 6.2 的「布局键」列，只加不改（2026-11-30 定，DESIGN.md） |
| Q13 | 要改 SDK 自带代码的几处（开发板 SPI 卡 16 MHz 上限、CherryUSB「未就绪」和分区偏移、SD NAND 启动的板级配置）怎么放 | SPI 卡：不改 SDK，卡初始化后由 `port/sifli` 再调 `rt_spi_configure`（第 10.1 节，`block.c` 已写）。CherryUSB：把 `usbd_msc.c` 复制到 `port/sifli/cherryusb/`，文件头记 CherryUSB 版本和改了什么；SDK 那份靠 Kconfig 不开 `PKG_CHERRYUSB_DEVICE_MSC` 排除（2026-12-01 已做并编译通过，第 10.3 节）。依据：SDK 不进仓库，改 SDK 目录里的文件换机器就丢 |
| Q14 | 发现卡没有安全弹出（第 10.2 节「干净」位是 0）时自动修复吗 | 先只提示，不自动修。SDK 有 `external/fsck`（Android fsck_msdos，BSD-2-Clause，Kconfig `USING_FAT_CHECK`，可在 FINSH 里跑 `fsck`），但大卡上的耗时和内存没测。W3 时在开发板的 TF 卡上测一次耗时，v0.1 上用 8 GB 数据盘再测 |
| Q15 | 活动文件名用本地时间还是 UTC | 本地时间（GNSS 的 UTC 加手机 `TimeSync` 给的时区偏移），用户在电脑上按日期找文件更直观。从没连过手机、不知道时区时用 UTC。同名时在末尾加 `-2`、`-3`。文件里的时间戳照 FIT 规范一律 UTC |
| Q16 | PC 单元测试用哪个 C 编译器 | 便携版 LLVM-MinGW（clang），不装进系统。依据：免安装、不写用户目录，和 SiFli 工具链同样放项目内。CI（Linux）用系统 gcc。**2026-12-01 已装**：LLVM-MinGW 20261117（clang 23.1.6，ucrt x86_64）在 `.toolchain/host/`；CMake 3.30.2、Ninja 1.13.2 不另装，复用 SiFli 工具目录里的；都写进 bash 的 `.toolchain/env.sh`（`env.ps1` 没加） |

Q2 已撤销：骑行中插电脑怎么处理由 ui.md Q11 定。Q3（exFAT）、Q8（nanopb 版本）、Q10（没插卡时连电脑）已在 2026-11-30 跨文档核对中裁决，结论分别在第 10.1 节、第 6 节、第 10.2 节表的 `NO_MEDIUM` 行。

## 19. 没做的和查不到的

1. 没上板：本项目工程和示例只编译过（2026-12-01 起主目标 `sf32lb57-lcd_n16r16_qspi`，52 开发板 `sf32lb52-lcd_a128r16` 照旧能编）。启动、画面镜像、屏驱动、数据盘速度、MSC 拷贝速度、ZBT 多连接、数字比较配对都没实测。
2. ZBT 在 52 上同时做外设和多个中心，没有现成例程证明（`central_multilink` 只证明能编译）。
3. LC29H 的 PAIR 命令表本机没有，输出频率、星座设置未定。
4. WAMR 的 RT-Thread 平台层没有在 SiFli SDK 里编译验证。
5. 硬件 LZ4 解码能否用于底图路径没验证。
6. Garmin FIT SDK 是专有许可证，不用它的代码；只引用 Profile 字段编号是否足够，没做法律核实。
7. 控制器层 BLE 最大连接数查不到。
8. 要改 SDK 自带代码的地方：CherryUSB MSC「未就绪」和数据盘偏移补丁、开发板 `spi_msd` 的 16 MHz 上限有建议（Q13），都没上板验证；OTA 升级子程序读本地暂存区（PROTOCOL T6）改法未定。
9. 亮屏两帧间能否让 HPSYS 睡（背光 PWM 在睡眠中是否保持）没查。
10. FAT「干净」位的位置取自 SDK 的 fsck 源码，没核微软规范原文；Windows 挂载、弹出时会不会改这一位没实测。
11. SD NAND 断电再上电挂载的耗时、待机电流都没有数据（型号未定）；太慢的话熄屏期间的 BLE 文件请求要等，太省就不值得断电。拿到数据前先保留断电（第 10.1 节）。
12. （2026-12-01 已解决）PC 端编译器见 Q16，`core/` 的单测已在 PC 上跑通；模拟器 2026-12-01 已写（第 5.6 节）。
13. （2026-12-01 起不适用）SD NAND 启动：换 57X 后程序、FlashDB 键值区和崩溃转储都在合封 NOR 上（第 10.1 节），SD NAND 只做数据盘。
14. 回放文件：`core/recording` 已能解析 `meta.json` 的时间锚点和各个流的行，并按时间合并（2026-12-01）。解 zip 不在 `core/` 里，留给 `sim/`（可用 miniz，MIT），还没写。
15. **57X 已知未验证**（2026-12-01）：ZBT 在 57 上没有例程，LCPU 补丁只编译过；ST7365 的初始化序列是 ST7796S 的常用值，规格书没到手；16 位 8080 下 `HAL_LCDC_WriteU8Reg` 发命令的位宽、写时钟能否到 14.12 MHz；SDMMC1 的 4 线模式和 16 MHz 限速；`rt_flash_erase/write` 擦写自己正在执行的 NOR（启动记录在另一个扇区，SDK 应当把擦写代码放 RAM，没核实）；启动 ROM 的 USB 下载模式；引脚表除 USB 外全是 `PIN_TBD`；57X 规格书是 V0.2.3 初版，参数可能变。
16. 2026-12-01 起 3.5 寸的 21 px 全字表拆成两个文件（`ui_font_cn21a.bin`、`b.bin`），第二个是第一个的 fallback：LVGL 字形描述里位图偏移只有 20 位（`lv_font_fmt_txt.h`），一个字库的位图超过 1 MiB 后面的字形会花（模拟器里实测：全角逗号花了）。`gen_fonts.py` 在任何一份超过 1 MiB 时报错。
17. **AIC8800 Wi-Fi**（2026-12-01 晚）：2026-12-03 DevKit 57G 上驱动在 SRAM 加 PSRAM 后备堆下起来了，能连 AP 拿 IP；断电再上电要自己重新枚举 SDIO 卡，已写（DEVKIT-TEST W1，第 8.3 节）。自己主板的 Wi-Fi 电源脚未定：SDK 只支持一根直连 GPIO 或 AW9523，主板用的是 TCA9535。

## 20. 和其他文档的对照

2026-11-30 跨文档核对后，原来列在这里的 X1–X10 都已在对应文档里改掉或裁决：

| 编号 | 结论 |
|---|---|
| X1、X2 | ARCHITECTURE 已重写（SF32LB52、ePicasso 任意角度旋转、只用 FAT32） |
| X3 | nanopb 统一 0.4.9.3（第 6 节、PROTOCOL 第 7 节） |
| X4 | PROTOCOL 13.12 改成新固件自确认不依赖手机 |
| X5 | 协议不加「挂载中」，按第 10.2 节 `MOUNTING` 行处理 |
| X6 | `DR_LOST` 界面上仍显示「航位推算」，本车标记改空心，不加新叫法（2026-11-30 定，原 ui.md Q16）；协议用 `LOCATION_DEAD_RECKONING` + `h_accuracy_dm` 表达，不加枚举值 |
| X7 | MAPFORMAT 第 1 节、8.5 改为引用本文第 5.5 节和第 10.1 节 |
| X8、X10 | 目录只在第 9.1 节定义，PROTOCOL 11.1、ui.md 6.1 改为引用 |
| X9 | 没有可拔卡后「没插卡连电脑」不再存在；U 盘升级包的确认用同一张升级卡片（第 14 节、ui.md 第 3 节） |

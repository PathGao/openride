# 开发指南

从零搭好各部分的开发环境、跑测试、提交改动。各部分的设计在各自的文档里（文档地图见 [ARCHITECTURE.md](ARCHITECTURE.md#文档地图)），本文只讲怎么动手。

## 1. 准备

**Windows 10/11**（主力开发环境）：

| 要先装的 | 用来做什么 | 从哪装 |
|---|---|---|
| Git for Windows | 克隆仓库；自带的 Git Bash 跑本文所有 `bash` 命令（带 `curl`、`unzip`、`tar`、`sha256sum`） | [git-scm.com](https://git-scm.com/download/win) |
| 7-Zip | 只在装 KiCad 时用：从官方安装包里解出文件 | [7-zip.org](https://www.7-zip.org) |
| Node.js | 只在重新生成界面字体时用（`fonts`） | [nodejs.org](https://nodejs.org) |

其余工具都由安装脚本下载到仓库里的 `.toolchain/`（已在 `.gitignore`），不写注册表、不要管理员权限、不往用户主目录装东西。

仓库要放在短路径下，例如 `D:\src\openride`（`.toolchain` 的完整路径不超过约 90 个字符）。Gradle 缓存里有的文件路径本身就有 160 多个字符，加上前缀超过 Windows 默认的 260 字符上限时，安卓构建报 `CreateProcess error=2`（找不到文件）。

**Linux（Ubuntu 24.04）**：编译器、CMake、Ninja、SDL2、JDK 17、KiCad 9 用发行版的包，脚本缺什么会报出包名：

```bash
sudo apt install build-essential cmake ninja-build libsdl2-dev openjdk-17-jdk-headless curl unzip git
sudo add-apt-repository ppa:kicad/kicad-9.0-releases && sudo apt install kicad   # 只在做硬件时
```

Linux 上的流程还没实际跑过，第一次验证是 CI（ubuntu-latest，见第 7 节）在 GitHub 上运行。

## 2. 一键安装

```bash
git clone https://github.com/PathGao/openride
cd openride
bash Tools/setup.sh                 # 默认装 host sim android hw cad
. .toolchain/env.sh                 # 每个新终端一次
```

可以只装要用的部分，例如 `bash Tools/setup.sh host sim`。脚本可以重跑：装好的部分跳过，下载的文件留在 `.toolchain/dl/`，每个都按脚本里写死的 SHA-256 校验，对不上就停下。所有下载只来自各工具的官方发布页。

| 部分 | 装什么（Windows） | 用来做什么 |
|---|---|---|
| `host` | uv、LLVM-MinGW（clang）、CMake、Ninja、nanopb 生成器、带 fitdecode 的 Python | `firmware/core` 单元测试、重新生成 nanopb 代码 |
| `sim` | SDL2、SiFli SDK 里的 LVGL 9.4 和 cJSON（稀疏检出）、测试用的澳门 `.map` | PC 模拟器、截图、回放 |
| `android` | JDK 17、Android 命令行工具、platform 35、build-tools、platform-tools | 安卓 App |
| `hw` | KiCad 9.0.9（从安装包解出，不注册）、Freerouting 1.9.0、JDK 17 | 主板和屏幕转接板 |
| `cad` | uv 管的 Python 3.12 和 CadQuery 2.5.2 环境 | 外壳 |
| `fonts` | lv_font_conv 1.5.3、Noto Sans SC、Roboto Condensed | 改了界面文字后重新生成字库 |
| `sifli` | SiFli SDK v2.5.2 全量、arm-none-eabi-gcc、SCons、sftool | 编译、烧录设备固件（几个 GB） |

`android` 第一次装时，脚本运行 `sdkmanager --licenses`，逐条显示 Android SDK 的许可协议，你自己读完输入 `y`。脚本不替你接受。

`sifli` 在 Windows 上调用 `Tools/setup.ps1`（SiFli SDK 的安装程序只支持 PowerShell），也可以直接在 PowerShell 里跑它：

```powershell
powershell -ExecutionPolicy Bypass -File Tools\setup.ps1
. .toolchain\sifli\env.ps1          # 每个新 PowerShell 窗口一次
```

国内下载慢时，可以在跑 `setup.ps1` 之前设 `$env:SIFLI_SDK_MIRROR_CHINA = "1"`，让 SDK 安装程序改用它自带的国内镜像（其中 Python 包和 Python 本体来自第三方镜像，不是官方源，按需决定）。

**装到别处、在 worktree 里用**：`.toolchain/` 的位置由 `OPENRIDE_TOOLCHAIN` 决定，默认是仓库根目录下。多个 worktree 共用一份工具链时，在主 checkout 里装好，在 worktree 里 `. <主 checkout>/.toolchain/env.sh`，`env.sh` 会设好 `OPENRIDE_TOOLCHAIN`，构建脚本和 CMake 都按它找工具。

## 3. 固件

### 3.1 单元测试

```bash
. .toolchain/env.sh
cmake -S firmware/host_test -B firmware/build/host -G Ninja -DCMAKE_C_COMPILER=clang -DFIT_PYTHON="$FIT_PYTHON"
cmake --build firmware/build/host && ctest --test-dir firmware/build/host
```

Linux 上把 `clang` 换成 `gcc`。测了什么见 [FIRMWARE §16](FIRMWARE.md#16-pc-上的单元测试)。`map` 一项要用测试地图 `macau.map`（`sim` 部分会下载，只跑单元测试时用 `bash firmware/tools/fetch_testmap.sh`），没有时记为跳过。

### 3.2 模拟器、截图、回放

```bash
cmake -S firmware/sim -B firmware/build/sim -G Ninja -DCMAKE_C_COMPILER=clang
cmake --build firmware/build/sim && ctest --test-dir firmware/build/sim             # 界面测试、截图、回放检查
cmake --build firmware/build/sim --target screenshots                               # 截图写进 firmware/sim/screenshots/
firmware/build/sim/openride_sim --replay firmware/sim/replay/synthetic --speed 4     # 开窗口看
firmware/build/sim/openride_sim --size 320x480 --replay firmware/sim/replay/tunnel --speed 8
```

- 两种屏：默认 2.8 寸 240×320，`--size 320x480` 是 3.5 寸。
- 按键：Esc/Q = K1，↑/W = K2，↓/S = K3，Enter/空格 = K4，←/X = K5。调试键和其余参数见 [FIRMWARE §5.6](FIRMWARE.md#56-模拟器与无屏运行)。
- 截图是逐像素可复现的。改了界面后跑 `screenshots`，把变了的 PNG 和代码一起提交，评审直接看图。

**回放手机录的数据**：安卓 App 的「录骑行数据」页录一段、导出 `ride-*.orrec.zip`（格式见 [RECORDING.md](RECORDING.md)），在电脑上解压成一个目录，然后：

```bash
firmware/build/sim/openride_sim --replay path/to/ride-20261201-080000
```

### 3.3 设备固件

开发板是 SF32LB57-DevKit-LCD（16 MB NOR + 16 MB PSRAM 版）。先装 `sifli` 部分，然后在 PowerShell 里：

```powershell
. .toolchain\sifli\env.ps1
cd firmware\project
scons --board=sf32lb57-lcd_n16r16_qspi -j8
.\build_sf32lb57-lcd_n16r16_qspi_hcpu\uart_download.bat    # 问串口号时输开发板 USB 转串口那个 COM 口的数字
```

- 编译选项（真屏、U 盘模式、GNSS 串口）在 `firmware/project/proj.conf`，表见 [FIRMWARE 1.2 节](FIRMWARE.md#12-用法)。
- 接线、看日志、开发板上的逐项测试见 [DEVKIT-TEST.md](DEVKIT-TEST.md)。

**无屏运行**：默认编译下，开发板经芯片的全速 USB 把画面发到电脑，电脑键盘当按键（不接屏也能调界面）：

```bash
firmware/build/sim/frame_viewer/frame_viewer COM5                          # 开发板芯片 USB 那个 COM 口
firmware/build/sim/frame_viewer/frame_viewer COM5 --nmea ride/nmea.txt     # 同时把手机录的 NMEA 当 GNSS 送进去
```

### 3.4 ANT+ 网络密钥

ANT+ 网络密钥不进仓库（DESIGN「传感器与配件」）。没有密钥时固件照常编译和运行，只是不开 ANT+。

1. 在 [Garmin ANT 开发者页](https://developer.garmin.com/ant-program/) 注册账号，以个人身份接受 ANT+ 采用者协议。
2. 在[网络密钥页](https://developer.garmin.com/ant-program/ant-ant-plus/network-keys/)取 ANT+ 网络密钥（8 个字节）。协议限制它只能用于 ANT+ 设备，不能转发、不能公开。
3. 写进不提交的本地文件，8 个十六进制字节，空格或逗号分隔，例如 `0x01 0x02 …`：默认工具链目录里的 `ant_key.txt`（`$OPENRIDE_TOOLCHAIN`，`env.ps1` 会设好，没设时是仓库根目录的 `.toolchain/`），或用环境变量 `OPENRIDE_ANT_KEY_FILE` 指到别处。`scons` 时读入（`firmware/project/SConscript`）。`OPENRIDE_ANT_KEY_FILE` 指的文件不存在，或密钥文件不是 8 个字节时，编译报错停下。

ANT 协议栈不用另外下载：码表用的 Garmin D52M 模组出厂就带 ANT 网络处理器固件，固件只经串口和它对话。仓库不分发任何 ANT 协议栈二进制和 ANT+ 规范原文（[research/ant-plus.md](research/ant-plus.md) 第 3 节）。

### 3.5 改了 proto 或界面文字之后

- 改 `proto/`：`bash firmware/tools/gen_proto.sh` 重新生成 nanopb 代码，和 `.proto`、PROTOCOL.md、App 代码在同一个提交里（ARCHITECTURE「仓库布局」）。CI 的 `proto` 任务检查生成代码没过期。
- 改 `firmware/ui/text.def` 或 `fields.def`：装 `fonts` 部分，`"$FIT_PYTHON" -I firmware/tools/gen_fonts.py` 重新生成 `firmware/ui/fonts/`，生成物一起提交。
- 改 `docs/design/light-animations.json`：`"$FIT_PYTHON" -I firmware/tools/gen_light.py` 重新生成 `core/light_table.*`，单元测试里的 `light_table` 一项检查它没过期。

## 4. 安卓 App

```bash
. .toolchain/env.sh
cd android
./gradlew assembleDebug testDebugUnitTest lint checkConventions
```

APK 在 `app/build/outputs/apk/{full,foss}/debug/`。`foss` 只有 OSM；`full` 带高德，只有 ARM 的库，x86_64 模拟器上装 `foss`。没有开发板时，debug 包「码表设置」页点「连接演示码表」。细节见 [ANDROID 第 17 节](ANDROID.md#17-构建与-ci)。

### 4.1 高德 Key

不带 Key 也能构建和跑测试，只是 `full` 里的高德功能运行时报 Key 无效。要调高德功能时申请自己的 Key：

1. 在 [lbs.amap.com](https://lbs.amap.com) 注册账号，进「控制台 → 应用管理」创建一个应用。
2. 在应用上「添加 Key」，绑定服务选「Android 平台 SDK」，填：
   - PackageName：`io.github.pathgao.openride`（`android/app/build.gradle.kts` 的 `applicationId`，不一致会报 `INVALID_USER_SCODE`）；
   - 调试版安全码 SHA1、发布版安全码 SHA1：见下面。
3. 同一个应用里再「添加 Key」，绑定服务选「Web 服务」：静态地图降级用（ANDROID 7.5）。
4. 写进 `android/local.properties`（已在 `.gitignore`）：

   ```properties
   amap.key=<Android 平台 Key>
   amap.webKey=<Web 服务 Key>
   ```

**SHA1 怎么取**：高德 Key 绑签名证书的 SHA1，所以调试签名要固定。先在 `android/` 里生成一个只给自己用的调试 keystore（`*.keystore` 已在 `.gitignore`，构建时有它就用它）：

```bash
cd android
keytool -genkeypair -keystore debug.keystore -storepass android -alias androiddebugkey -keypass android \
  -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US"
keytool -list -v -keystore debug.keystore -storepass android -alias androiddebugkey | grep SHA1
```

发布版的 SHA1 用同样的 `keytool -list -v` 读你自己的发布 keystore。

**Key 的使用边界**：没买高德的「技术服务许可」时，个人 Key 只能用于短期、少量的测试（高德控制台建 Key 页面）。所以：

- 每个开发者用自己的 Key，不共用、不发给别人；
- Key 不提交、不写进代码、不贴进 issue 或 PR（`checkConventions` 会拦下 `android/`、`proto/`、`.github/` 里紧跟 key、token、secret 的 32 位十六进制串，别处不查）；
- App 不内置任何 Key，用户在设置里填自己的（ANDROID 6.6）。

### 4.2 Strava、intervals.icu

自动同步还没写，现在不需要任何开发者账号。按 ANDROID 10.3 的方案（待用户确认 U4），做的时候：Strava 由每个用户在 [strava.com/settings/api](https://www.strava.com/settings/api) 注册自己的 API 应用，把 client id 和 secret 填进 App；intervals.icu 用用户在其设置页生成的个人 API Key。两者都不进仓库，CI 也不需要。

## 5. 硬件与外壳

```bash
bash hardware/adapter/build.sh        # 两块屏幕转接板（a28、a35）：生成、布线、ERC、DRC、嘉立创文件
bash hardware/devkit-bridge/build.sh  # 开发板桥接板，步骤同上
bash hardware/enclosure/build.sh      # 两种外壳（28 短壳、35 长壳）：装配检查、STEP/STL/GLB、渲染图、三视图和外轮廓检查
bash hardware/mainboard/build.sh      # 主板：生成器测试、ERC、网表检查、摆位 DRC（不布线）
```

- 都用 KiCad 9.x，不用 10：9 打不开 10 保存的工程。
- 原理图、PCB 都由各目录的 `gen.py` 生成，改设计改脚本，不在 KiCad 里手改（手改会在下次生成时丢掉）。
- 主板布线暂停到改板完成、屏规格书到手（ROADMAP）。`build.sh` 的摆位 DRC 只允许未连接项。CI 只跑生成器测试和 ERC，本地等价命令：

  ```bash
  . .toolchain/env.sh && cd hardware/mainboard
  export KICAD_SHARE="$(dirname "$(command -v kicad-cli)")/../share/kicad"
  PY="$(dirname "$(command -v kicad-cli)")/python.exe"; [ -x "$PY" ] || PY=python3
  "$PY" test_gen.py && "$PY" gen.py sch && mkdir -p out
  kicad-cli sch erc --severity-all --exit-code-violations -o out/erc.rpt mainboard.kicad_sch
  ```

- 器件规格书放 `hardware/datasheets/`，PDF 不提交（有版权），README 里记来源链接。
- 设计依据见 [PROTOTYPE.md](PROTOTYPE.md)，下单见 [JLCPCB.md](JLCPCB.md)。

## 6. 分支与 PR

- `main` 只接受 PR，合并方式只有 squash；不能直接推 `main`、不能强推。
- 一个 PR 一个主题。较大的功能方向先开 issue 讨论。
- 提交信息和 PR 说明用英文，写清问题、改后的行为、取舍，以及跑了什么、结果如何、什么没验证（[CONTRIBUTING](../.github/CONTRIBUTING.md)）。
- 开 PR 前在本地跑过相关部分的测试。改界面附截图（`screenshots` 目标的输出），改硬件附 ERC/DRC 结果。
- 协议是固件和 App 的共同契约：改协议在同一个 PR 里同时改 `.proto`、PROTOCOL.md 和两端代码。
- 密钥（高德 Key、ANT+ 网络密钥、签名 keystore）一律不进仓库。
- 第三方代码的许可证要和 Apache-2.0 兼容才能进产品代码；GPL 的工具可以用，但不能进固件或 App。

## 7. CI

`.github/workflows/` 里的任务，每一步都能在本地照着跑：

| 工作流 | 任务 | 做什么 | 什么时候跑 |
|---|---|---|---|
| `firmware` | `host-test` | `Tools/setup.sh host` 加 `fetch_testmap.sh`，`firmware/core` 单元测试（gcc） | 每个 PR、推 main |
| | `sim` | 模拟器构建、`ctest`、截图，截图作为 artifact 上传 | 同上 |
| | `proto` | 重新生成 nanopb 代码，和提交的不一致就失败 | 同上 |
| `android` | `android` | `:core:test`、两个变体构建、单测、lint、`checkConventions`，debug APK 作为 artifact | 同上 |
| `hardware` | `adapter` | KiCad 9.0.9 官方镜像里跑 `hardware/adapter/build.sh` 和 `hardware/devkit-bridge/build.sh` | 改了 `hardware/` 时 |
| | `mainboard` | 生成器测试、原理图、ERC | 同上 |
| | `enclosure` | `hardware/enclosure/build.sh`，渲染图作为 artifact | 同上 |
| `sifli` | `build` | 装 SiFli SDK，编 57 开发板的镜像 | 只手动触发（Actions 页「Run workflow」） |

哪些任务是 `main` 的必需检查，见 [GOVERNANCE.md](../.github/GOVERNANCE.md) 的 E1。

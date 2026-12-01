# frame_viewer

电脑上显示开发板（DevKit-LCD-1-A128R16，不接屏）的画面，电脑键盘当 5 个按键，还能把手机录的 NMEA 回放给码表当 GNSS（FIRMWARE §5.6）。随模拟器一起编译：

```bash
. .toolchain/env.sh
cmake -S firmware/sim -B firmware/build/sim -G Ninja -DCMAKE_C_COMPILER=clang
cmake --build firmware/build/sim
firmware/build/sim/frame_viewer/frame_viewer.exe COM5                       # 开发板的 USB 虚拟串口
firmware/build/sim/frame_viewer/frame_viewer.exe COM5 --nmea ride/nmea.txt  # 同时回放 RECORDING.md 的 nmea.txt
```

按键：Esc/Q = K1，↑/W = K2，↓/S = K3，Enter/空格 = K4，←/X = K5，和模拟器一样。

固件要用默认配置编译（`OPENRIDE_USB_MSC` 关）：全速 USB 同一时刻只做画面镜像或 U 盘中的一件。查看程序打开串口时置 DTR，码表只在 DTR 置位时发画面，没人看时不占 USB。

## 流格式

只在固件和本程序之间用，不是公开契约。编解码都在 `firmware/core/mirror.c`，两边编译同一个文件。整数一律小端。

码表 → 电脑，每块矩形：

| 字节 | 字段 |
|---|---|
| 0–3 | `ORFB` |
| 4–7 | 帧号 u32，同一帧的矩形相同 |
| 8–15 | x、y、w、h，各 u16 |
| 16 | 像素格式：0 = RGB565 |
| 17 | 标志：bit0 = 本帧最后一块 |
| 18–21 | 像素字节数 u32，等于 w × h × 2 |
| 22… | 像素，逐行 |

码表的 LVGL 用 40 行的局部缓冲，整屏一帧是 8 块。接收端遇到不是 `ORFB` 开头的字节就逐字节跳过，直到再次对上。

电脑 → 码表：`类型 u8`、`长度 u8`、内容。`K`：按键号 0–4（K1–K5）、按下 1 / 松开 0。`N`：原样的 NMEA 字节（一句加 CRLF）。

## 测试

`ctest --test-dir firmware/build/sim` 里的 `mirror_sample` 让模拟器把所有截图页面按上表写成流（`--mirror`），`frame_viewer --check` 解码后和模拟器最后一屏逐像素比较。

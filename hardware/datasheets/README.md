# 器件文档

下载日期 2026-11-30。器件范围按 `docs/BOM.md` 和 `docs/PROTOTYPE.md` 里已选定型号的条目。「未选型」的通用件（转接板、USB 转 TTL、晶振、阻容等）和已被裁决删掉的料（TPS62840、TPS7A0218、USBLC6、MLT-8530、MAX17055）不在内。

来源只用原厂官网、开发板厂商官网，以及立创（datasheet.lcsc.com）的规格书 PDF。版本栏是 PDF 里能看到的版本号或日期，看不到的写「—」。

## mcu

| 器件 | 文件 | 来源 URL | 版本/日期 | 状态 |
|---|---|---|---|---|
| ESP32-S31 芯片 | mcu/ESP32-S31_datasheet.pdf | https://documentation.espressif.com/esp32-s31_datasheet_en.pdf | Pre-release v0.6 | 已下载 |
| ESP32-S31 硬件设计指南（含原理图检查表 Schematic Checklist 一章） | mcu/ESP32-S31_hardware-design-guidelines.pdf | https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s31/esp-hardware-design-guidelines-en-master-esp32s31.pdf | master，生成于 2026-11-27 | 已下载 |
| ESP32-S31-WROOM-1 模组（v0.1 用） | mcu/ESP32-S31-WROOM-1_datasheet.pdf | https://documentation.espressif.com/esp32-s31-wroom-1_wroom-1u_datasheet_en.pdf | Pre-release v0.5（WROOM-1 与 WROOM-1U 合册） | 已下载 |
| ESP32-S31-WROOM-3 模组（CoreBoard 上的） | mcu/ESP32-S31-WROOM-3_datasheet.pdf | https://documentation.espressif.com/esp32-s31-wroom-3_datasheet_en.pdf | Pre-release v0.7 | 已下载 |
| ESP32-S31-Function-CoreBoard-1 原理图 | mcu/ESP32-S31-Function-CoreBoard-1_schematic.pdf | https://dl.espressif.com/schematics/esp32-s31-function-coreboard-1-schematics.pdf | 图框日期 2026-05-13 | 已下载 |
| ESP32-S31-Function-CoreBoard-1 PCB 布局 | mcu/ESP32-S31-Function-CoreBoard-1_pcb-layout.pdf | https://dl.espressif.com/schematics/esp32-s31-function-coreboard-1-pcb-layout.pdf | — | 已下载 |
| ESP32-S31-Function-CoreBoard-1 尺寸图 | mcu/ESP32-S31-Function-CoreBoard-1_dimensions.pdf | https://dl.espressif.com/schematics/esp32-s31-function-coreboard-1-dimensions.pdf | — | 已下载 |
| ESP32-S31-Function-CoreBoard-1 用户指南 | mcu/ESP32-S31-Function-CoreBoard-1_user-guide.pdf | https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-dev-kits-en-master-esp32s31.pdf | master，生成于 2026-11-24。这是乐鑫 S31 全部开发板合订本（41 MB），CoreBoard 在第 1 章 | 已下载 |
| ESP32-S31-Function-CoreBoard-1 参考设计 | — | https://documentation.espressif.com/ESP32-S31-Function-CoreBoard-1_Reference_Design_EN.zip | — | 未下载：是 zip，按规则不下载压缩包，需要时手动取 |
| Waveshare ESP32-S31-Zero 原理图 | mcu/ESP32-S31-Zero_schematic.pdf | https://github.com/waveshareteam/ESP32-S31-Zero/raw/main/hardware/schematic/ESP32-S31-Zero-schematic.pdf（微雪文档 Resources 页链接的官方仓库） | — | 已下载 |

## display

| 器件 | 文件 | 来源 URL | 版本/日期 | 状态 |
|---|---|---|---|---|
| Focus LCDs E28GA-T-CW250-N 屏 | — | https://focuslcds.com/wp-content/uploads/2025/09/E28GA-T-CW250-N_Spec.pdf | — | 拒绝下载：站点 Cloudflare 返回 403，未绕过。需要用浏览器手动下载 |
| Sitronix ST7789 控制器 | — | https://www.sitronix.com.tw/en/products/small-sized-tft-lcd-driver-ic/ | — | 找不到：原厂官网只列产品、要走「联系我们」，不公开规格书。网上流传的副本都在第三方站点，按规则不用 |
| Hirose FH12-40S-0.5SH(55) FPC 座 | display/FH12-40S-0.5SH55_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/6e8da5fecf0f520788a618d6da1919a1.pdf?productCode=C202114 | 2013.11（Hirose FH12 系列目录） | 已下载 |

背光驱动 TPS61169 与泛光灯共用料号，文件放在 power/。

## gnss

| 器件 | 文件 | 来源 URL | 版本/日期 | 状态 |
|---|---|---|---|---|
| 移远 LC29H 规格书 | gnss/LC29H_specification.pdf | https://quectel.com/content/uploads/sites/3/2022/06/Quectel_LC29H_GNSS_Specification_V1.2.pdf | V1.2 | 已下载。较旧（2022），官网当前列表里没有更新的公开规格书 |
| 移远 LC29H 硬件设计手册 | — | https://www.quectel.com/product/gnss-lc29h/（Quectel_LC29H_Series_Hardware_Design_V1.4） | V1.4 | 需登录：移远官网下载要账号 |
| 移远 LC29H 参考设计 | — | 同上（Quectel_LC29H_Series_Reference_Design_V1.4） | V1.4 | 需登录 |
| 微雪 LC29H GPS HAT 原理图 | — | https://files.waveshare.com/wiki/LC29H(XX)-GPS-RTK-HAT/LC29H(XX)_GPS_RTK_HAT_Sch.pdf | — | 失败：files.waveshare.com 在本机 TLS 握手失败（重试 3 次）。files.waveshare.net 返回 404。链接本身来自微雪官方 wiki，换网络后可重下 |
| 中科微 ATGM336H-F8N76（评估板 2、备选） | gnss/ATGM336H-F8N76_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/634811cc75352d43fbcb4d09e6284933.pdf?productCode=C46955980 | — | 已下载 |
| Taoglas GVLB258.A 天线 | gnss/GVLB258.A_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/367297b40882c9df53d9c192a1f2d882.pdf?productCode=C3285465 | Taoglas 文档号 SPE-21-8-082-E | 已下载 |

GNSS 负载开关 TPS22917 在 power/，电平转换 SN74LVC1T45 在 misc/。

## sensors

| 器件 | 文件 | 来源 URL | 版本/日期 | 状态 |
|---|---|---|---|---|
| ST LSM6DSV16X IMU | sensors/LSM6DSV16X_datasheet.pdf | https://www.st.com/resource/en/datasheet/lsm6dsv16x.pdf | DS13510 Rev 4，2023-05 | 已下载 |
| Bosch BMP581 气压计 | sensors/BMP581_datasheet.pdf | https://www.bosch-sensortec.com/media/boschsensortec/downloads/datasheets/bst-bmp581-ds004.pdf | Rev 1.13，2025-04 | 已下载 |
| MEMSIC MMC5603NJ 磁力计（只留焊盘） | sensors/MMC5603NJ_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/04cae59a31e0e5a1a28fd793c4cbc8bd.pdf?productCode=C404328 | Rev.B，2018-07-12 | 已下载 |

## power

| 器件 | 文件 | 来源 URL | 版本/日期 | 状态 |
|---|---|---|---|---|
| TI BQ25622E 充电 | power/BQ25622E_datasheet.pdf | https://www.ti.com/lit/ds/symlink/bq25622e.pdf | SLUSFA3C，2025-02 修订 | 已下载 |
| TI BQ27220 电量计 | power/BQ27220_datasheet.pdf | https://www.ti.com/lit/ds/symlink/bq27220.pdf | SLUSCB7A，2016-04 修订 | 已下载 |
| TI TPS63802 3.3 V 升降压 | power/TPS63802_datasheet.pdf | https://www.ti.com/lit/ds/symlink/tps63802.pdf | SLVSEU9D，2021-01 修订 | 已下载 |
| TI TPS22917 负载开关 | power/TPS22917_datasheet.pdf | https://www.ti.com/lit/ds/symlink/tps22917.pdf | SLVSDW8B，2021-12 修订 | 已下载 |
| TI TPS61169 背光和泛光灯驱动 | power/TPS61169_datasheet.pdf | https://www.ti.com/lit/ds/symlink/tps61169.pdf | SNVSA40B，2024-06 修订 | 已下载 |
| Silergy SY6280AAAC SD 负载开关 | power/SY6280AAAC_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/0bb6d32dcc3617db282edbab086c64b5.pdf?productCode=C207620 | Rev1.0C | 已下载 |
| Murata DFE322512F-1R0M 充电电感 | power/DFE322512F-1R0M_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/0a18406640b15a9d3bbbc263f5f245ec.pdf?productCode=C3224227 | — | 已下载 |
| Murata DFE252012F-R47M 3.3 V 电感 | power/DFE252012F-R47M_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/71f211ccda62c72737059be4705a2e87.pdf?productCode=C703140 | — | 已下载 |
| Vishay WSL0805R0100FEA18 采样电阻 | power/WSL0805R0100FEA18_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/db67490cd56b028cf53bb77aa3421def.pdf?productCode=C844478 | 2022-03-31，文档号 31057 | 已下载 |
| Murata NCP15XH103F03RC 板载 NTC（备用焊盘） | power/NCP15XH103F03RC_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/c9e5c9a36e405340079034c7608ac4b6.pdf?productCode=C77131 | — | 已下载 |
| SMF12A VBUS TVS | power/SMF12A_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/82c461b905225ff344e885083d94bbf3.pdf?productCode=C123800 | Rev 2025A5 | 已下载 |
| DW01A 保护 IC | power/DW01A_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/0d2b2b5e8d1207bf276387cb4ff3a495.pdf?productCode=C351410 | Rev B，2016-04-12 | 已下载 |
| FS8205A 保护 MOS | power/FS8205A_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/5d5d336ed528176185784e3faf8fb551.pdf?productCode=C908265 | — | 已下载 |
| B5819W 续流二极管 | power/B5819W_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/4ac2c059be7c462694ab0715ce987a85.pdf?productCode=C8598 | — | 已下载 |
| PH-2AWT 电池座（软包） | power/PH-2AWT_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/e541c1bd078bcd44f8d124999e61d122.pdf?productCode=C2763693 | — | 已下载 |
| Molicel INR-18650-M35A 电芯 | power/Molicel-M35A_datasheet.pdf | https://www.molicel.com/wp-content/uploads/INR18650M35A_1.4_Product-Data-Sheet-of-INR-18650-M35A-80096.pdf | Version 1.4 | 已下载 |

## usb-storage

| 器件 | 文件 | 来源 URL | 版本/日期 | 状态 |
|---|---|---|---|---|
| XUNPU TYPEC-315DSL-ACP16X7 防水 USB-C 座 | usb-storage/XUNPU-TYPEC-315DSL-ACP16X7_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/3ec01f6e8b801ca5b0679a6b23d2d7f1.pdf?productCode=C2909604 | — | 已下载 |
| HRO TYPE-C-31-M-12 调试 USB-C 座 | usb-storage/HRO-TYPE-C-31-M-12_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/9e56b777c022540fcce7c7f67825f55e.pdf?productCode=C165948 | — | 已下载 |
| TI TPD2EUSB30 USB ESD | usb-storage/TPD2EUSB30_datasheet.pdf | https://www.ti.com/lit/ds/symlink/tpd2eusb30.pdf | SLVSAC2G，2021-06 修订 | 已下载 |
| LCKELEC LCK-TF-027H30008-WLG microSD 卡座 | usb-storage/LCK-TF-027H30008-WLG_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/26f0a443d6bcd66e9a7b4cf785778fcb.pdf?productCode=C50380692 | — | 已下载 |
| Kingston SDCIT2 工业 microSD 卡 | usb-storage/Kingston-SDCIT2_datasheet.pdf | https://www.kingston.com/datasheets/SDCIT2_us.pdf | MKD-02122026 | 已下载 |

## misc

| 器件 | 文件 | 来源 URL | 版本/日期 | 状态 |
|---|---|---|---|---|
| TI SN74LVC1T45 电平转换 | misc/SN74LVC1T45_datasheet.pdf | https://www.ti.com/lit/ds/symlink/sn74lvc1t45.pdf | SCES515N，2024-06 修订 | 已下载 |
| XKB TS-FS66T-C-E 按键 | misc/TS-FS66T-C-E_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/02da1a69a1174f504c7a5a147985b8fc.pdf?productCode=C380990 | — | 已下载 |
| XHXDZ SMD1230 压电蜂鸣器（v0.1 用，2026-12-01 蜂鸣器删除） | misc/SMD1230_datasheet.pdf | https://datasheet.lcsc.com/datasheet/pdf/09880fedd970688b8fcb329315ea3df8.pdf?productCode=C49246959 | 2022-04-19 | 已下载 |

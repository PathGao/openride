# OpenRide 硬件

**当前为工程评审样件，不能投产。** [新主板](mainboard/README.md)采用 ESP32-S31 裸芯片，按 480 × 800 单屏 RGB 并口设计。[嘉立创 EDA 专业版](mainboard/easyeda)为离线转换快照，KiCad 原理图用于核对连接，PCB 只有板框和定位参考。屏幕总成、天线和电池仍须核对[物料候选](sourcing/parts.csv)。

## 在仓库根目录验证

```bash
python3 -B -m unittest discover -s hardware/mainboard
python3 -B -m unittest discover -s hardware/sourcing
python3 -B hardware/mainboard/build.py
bash hardware/enclosure/build.sh
```

主板生成器会覆盖连接表、原理图和板框。外壳构建用 uv 和锁文件运行 Python 3.12，默认环境是仓库内的 `.toolchain/cad`。可通过 `UV_PROJECT_ENVIRONMENT` 指定已有项目环境。

[外壳](enclosure/enclosure.py)与主板共享[机械尺寸](mainboard/mechanical.json)。检查通过后，`hardware/enclosure/out/v3/` 下生成整机 STEP、GLB、六件 STL 和三张评审图。另导出插线状态 usb-plugged.step 与 usb-plugged.glb。[渲染](enclosure/review.py)使用固件模拟器的 480 × 800 截图。几何相交检查不覆盖未建模的焊盘、接插件和密封结构。

[历史硬件](https://github.com/PathGao/openride/tree/38c76fa/hardware)保留思澈模组、双屏转接板、开发板桥接和旧外壳工程。旧版下单脚本与发布流程已退役。

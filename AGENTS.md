# openride 约定

开始工作前读 `docs/ARCHITECTURE.md`。改界面或用户可见行为前读 `docs/DESIGN.md`。

- 码表与手机之间的 BLE 协议是公开契约。改协议要同步改协议文档和版本号，不能只改一端。
- 码表端插件接口（WASM 宿主接口）同样是公开契约，带版本号，改动保持向后兼容。
- 码表内部和导出文件一律用 WGS-84 坐标。GCJ-02 只存在于手机端的高德模式里，转换在手机端做。
- 不把任何地图服务的 Key 提交进仓库。
- 软件依赖必须与 Apache-2.0 兼容。不引入 GPL 代码。

改硬件前读 [主板说明](hardware/mainboard/README.md)和[验证入口](docs/PROTOTYPE.md)。板框及器件位置改 [mechanical.json](hardware/mainboard/mechanical.json)，同步验证主板和外壳。原理图、PCB 和连接表由主板脚本生成。思澈固件回归、PC 模拟器画面与新板实测分开记录。

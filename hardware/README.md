# 硬件工具

**硬件准备中（2026-12-03）**：主板原理图是现行电路；主板摆放和 `enclosure/` 的外壳还是 v4 外形之前的版本（2.8 寸短壳、3.5 寸长壳、顶部光边），按 v4（docs/DESIGN.md「外形当前草案 v4」）重画前不要下单。

板子、外壳和光学模型都由脚本生成和检查。设计说明在 [docs/PROTOTYPE.md](../docs/PROTOTYPE.md)，物料在 [docs/BOM.md](../docs/BOM.md)，下单步骤在 [docs/JLCPCB.md](../docs/JLCPCB.md)。

| 目录 | 是什么 | 入口 |
|---|---|---|
| `mainboard/` | v0.3 主板（SF32LB57-MOD-WF），4 层 | `bash hardware/mainboard/build.sh [slow]` |
| `adapter/` | 屏转接板 a28、a35，Freerouting 布线 | `bash hardware/adapter/build.sh` |
| `devkit-bridge/` | 开发板桥接板，生成器和转接板同一个 | `bash hardware/devkit-bridge/build.sh` |
| `enclosure/` | 两种外壳（CadQuery），读主板和转接板的 PCB | `bash hardware/enclosure/build.sh` |
| `optics/` | 光边光学模型（蒙特卡洛） | `bash hardware/optics/run.sh [--quick]` |
| `datasheets/` | 规格书的来源链接（文件本身不进仓库） | — |
| `export_fab.sh` | 从已提交的板图导出嘉立创生产文件 | `bash hardware/export_fab.sh [板名]` |

所有命令在仓库根目录跑。工具链在主 checkout 的 `.toolchain/`（KiCad 9.0.9，见 ARCHITECTURE「工具链」）。在 worktree 里先设 `export OPENRIDE_TOOLCHAIN=/d/Code_Projects/openride/.toolchain`。脚本用 KiCad 自带的 Python（有 `pcbnew`）。`out/`、`fab/` 是构建产物，不进仓库。

## 主板：两份源数据

| 文件 | 管什么 | 谁改 |
|---|---|---|
| `mainboard/gen.py` | 器件表：每个器件、值、封装、每个脚接哪个网络。生成原理图、网表检查、封装；板文件不存在时生成第一块板（`gen.py pcb`） | 改原理图就改它 |
| `mainboard/pinmap.json` | 模组每个 PA 接哪个信号 | `place.py optimize` 写，或手改；规则在 `pins.py` |
| `mainboard/mainboard.kicad_pcb` | 摆放和铜（走线、过孔、铺铜） | 人在 KiCad 里改，提交进仓库 |

板文件一旦存在就不再重新生成。`sync.py` 按器件身份把它和 gen.py 对齐，不动布局：

- 器件身份：gen.py 的 `key`；没有 key 的用「页 + 位号前缀 + 脚→网络表」。存在封装的 symbol path 里，所以位号重排后器件留在原位。
- 器件删了：封装移走。新器件：放到板外右边（x 160 起）等摆放。封装换了：新封装放在原位置，保留旋转、正反面和锁定。封装没变：更新位号、值、字段、DNP 和焊盘网络。
- 走线、过孔、铺铜都保留。网络没了的走线改用它碰到的焊盘的网络，碰不到就没有网络。
- gen.py 画的禁布区（天线净空、2.8 寸排线条）原地改形状；手画的禁布区不动。
- 先写临时文件再替换，中途崩了不会截断板文件。

`test_sync.py` 守这些：手画的一段走线在改电阻值、换封装、删器件、加器件后还在；位号重排后器件位置不变；旧的禁布区被替换；从零生成的第一块板放得下所有器件。

## 改主板的步骤

1. 改 `gen.py`（器件、网络），引脚规则变了改 `pins.py`。
2. `bash hardware/mainboard/build.sh`：生成原理图，把改动同步到板上，给摆放打分。
3. 在 KiCad 里摆放、布线。手摆的器件锁定：`place.py` 从不挪锁定的器件。
4. 再跑一次 `build.sh`，通过后提交 `gen.py` 和 `mainboard.kicad_pcb`。

## build.sh 两档

| 档 | 命令 | 做什么 | 耗时 |
|---|---|---|---|
| 快（默认） | `bash hardware/mainboard/build.sh` | `test_gen.py`、`test_place.py`、`check_docs.py`（PROTOTYPE 3.1/3.2/3.4 和 gen.py 一致）、生成原理图和封装、ERC（必须 0）、导出网表并逐脚核对器件表、`sync.py`、`test_sync.py`、`place.py score` 对照 `placement-gate.json` | 约 20–30 s |
| 慢 | `bash hardware/mainboard/build.sh slow` | 先跑快档，再出原理图 PDF、BOM、DRC。没布完线时 DRC 只许「未连接」一类（`drc_summary.py --placement`）；布完后调 `export_fab.sh mainboard` 出生产文件 | 几分钟 |

agent 只跑快档。慢档在要看 PDF、BOM 或下单时由人跑。

## 摆放和引脚分配（place.py）

```
python place.py score [板文件]       打分，写 out/placement-score.json，没过 placement-gate.json 就退出 1
python place.py optimize [--seed N]  引脚分配和摆放轮流优化 3 轮，写 pinmap.json 和新位置；之后重跑 build.sh
python place.py quilter <目录>        给 Quilter「Placement Only」的上传包：第 3 层放板外，其余锁定
```

- 分三层：第 1 层是 gen.py `FIXED` 的定点器件（机械、射频、连接器、按键、光边 LED）；第 2 层是带 `near` 的器件，放在锚点器件的指定脚外（去耦、串阻）；第 3 层是其余器件，在各自的 `REGIONS` 框里退火。
- 引脚分配在 `pins.py` 的规则里退火交换信号，和第 3 层摆放交替进行。
- 代价：HPWL（每个信号网络焊盘外接框的半周长，GND、+3V3 是整层平面不算）+ 每个估计交叉 3 mm（每个网络的最小生成树飞线，不同网络之间的真相交）。
- 分数还报 RUDY 拥挤度（2.5 mm 网格）、每个区域的填充率和合法性（courtyard 重叠，容差 0.1 mm，斜放或非矩形的按真实外形；出板框或离板边不到 0.3 mm；压进禁布区）。
- 门槛在 `placement-gate.json`：HPWL、交叉数上限，不合法必须 0。

## 生产文件

`bash hardware/export_fab.sh` 导出 a28、a35、桥接板；`bash hardware/export_fab.sh mainboard` 导出主板（4 层铜）。从已提交的板图直接导出，不重新生成、不重新布线，同一个提交总是出同样的文件。ERC 0、DRC 0（含未连接，带原理图一致性检查）才导出。打 `hw-v*` tag 时 CI 跑同一个脚本，结果附在 GitHub Release 上。主板布完线前不在默认列表里。

## 不用 atopile

评估过，没采用，理由和什么时候再看见 [docs/research/hw-audit.md](../docs/research/hw-audit.md) 第 7 节。

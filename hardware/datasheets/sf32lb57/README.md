# SF32LB57 资料

主板用思澈官方模组 SF32LB57-MOD-WF（2026-12-01 定）。本目录下的文件不进仓库（`.gitignore` 排除了 `hardware/datasheets/**`，只留各级 README）。

| 文件 | 内容 | 来源 | 版本/日期 |
|---|---|---|---|
| DS5702-SF32LB57X-Datasheet_V0.2.3_zh.pdf | 57X 芯片规格书 | downloads.sifli.com | V0.2.3 |
| UM5701-SF32LB57x-UserManual_V0.1.1_zh.pdf | 57X 用户手册 | downloads.sifli.com | V0.1.1 |
| devkit/ProPrj_SF32LB57-DevKit-LCD_2026-11-04.epro2 | 官方开发板 EasyEDA Pro 工程：模组符号与封装（`PAD_MODULE_LCC72_LGA36_P110_2400X2400`、`PAD_MODULE_LCC72_P110_2400X2250`）、开发板原理图与 4 层 PCB | 思澈提供给项目，未公开发布，不要外传或提交 | 工程日期 2026-11-04 |
| devkit/SF32LB57-DevKit-LCD.md | 开发板说明，含「SF32LB57-MOD-WD 模组 GPIO 分配」72 脚表 | [SiFli-Wiki](https://github.com/OpenSiFli/SiFli-Wiki/blob/main/source/zh_CN/board/sf32lb57x/SF32LB57-DevKit-LCD.md)（MIT） | main@479a2f1，2026-12-01 取 |
| devkit/SF32LB57-DevKit-Core-3p3.md | 小核心板说明（57ZUN 系列，无 PSRAM，未采用） | SiFli-Wiki 同目录 | 同上 |
| devkit/SF32LB57x-HW-Application.md | 57X 硬件设计指南（封装、供电、启动脚、PCB 叠层） | [SiFli-Wiki](https://github.com/OpenSiFli/SiFli-Wiki/blob/main/source/zh_CN/hardware/SF32LB57x-HW-Application.md)（MIT） | 同上 |

Wiki 页面只存了 Markdown 正文，图片在原仓库 `assets/` 下，需要时在线看。

## 待思澈提供

- 16 MB PSRAM 版模组料号（对应开发板 57G 档）
- 模组单价、起订量
- 无线认证（SRRC、FCC）
- 模组规格书与推荐布局（电流、天线净空）

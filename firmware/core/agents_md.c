#include "agents_md.h"
#include <stdio.h>
#include "csv.h"

static const char *const SOURCE_MEANING[] = {
    "没有定位，这一行没有坐标",
    "手机注入的位置（码表 GNSS 还没定位）",
    "码表 GNSS 定位",
    "航位推算（隧道等没有卫星信号时，用轮速和陀螺仪推算）",
    "从航位推算过渡回 GNSS 的几秒",
    "航位推算已超出可信范围，坐标仅供参考",
};
_Static_assert(sizeof SOURCE_MEANING / sizeof *SOURCE_MEANING == FUS_DR_LOST + 1, "one meaning per fusion_state_t");

size_t agents_md_write(char *buf, size_t cap, const agents_md_info_t *in)
{
    char cols[256];
    size_t cl = csv_header(cols, sizeof cols);
    if (cl < 2) return 0;
    cols[cl - 2] = 0;   /* drop CRLF */

    int k = snprintf(buf, cap,
        "# openride 码表数据盘\n\n"
        "这是 openride 自行车码表的数据盘，本文件由码表固件 %s 在 %s 自动生成，改了也会被覆盖。\n"
        "当前有 %u 次骑行记录。\n\n"
        "## 目录\n\n"
        "| 路径 | 内容 |\n|---|---|\n"
        "| `/activities/YYYY-MM-DD-HHMMSS.fit` | 骑行记录（FIT 活动文件），文件名是开始记录的本地时间；同名时末尾加 `-2`、`-3` |\n"
        "| `/activities/YYYY-MM-DD-HHMMSS.csv` | 同一次骑行的 CSV，一行一秒 |\n"
        "| `/maps/<名字>.map` | 离线地图（Mapsforge 格式，© OpenStreetMap contributors，ODbL），旁边的 `.sha256` 是 BLE 下发时的校验值 |\n"
        "| `/styles/default.style` | 地图样式，纯文本，可在电脑上改 |\n"
        "| `/routes/` | 离线路书（GPX 或 FIT course） |\n"
        "| `/config/layout.json` | 数据页布局，可在电脑上改 |\n"
        "| `/logs/` | 日志和崩溃转储 |\n"
        "| `/firmware/` | 放固件升级包，退出 U 盘模式后码表提示升级 |\n\n"
        "以 `.` 开头的目录和文件由码表自己管理，不要改动。\n\n"
        "## 坐标和时间\n\n"
        "- 坐标一律 WGS-84（GPS 坐标系），没有做 GCJ-02 偏移。\n"
        "- FIT 里的时间戳按 FIT 规范是 UTC；CSV 的 `time_utc` 也是 UTC（ISO 8601）。\n\n"
        "## FIT\n\n"
        "标准 FIT 活动文件（协议 2.0），含 file_id、device_info、event、record（每秒一条）、lap、session、activity。\n"
        "开发者字段（developer_data_index 0）：`position_source` 是本行位置来源的编号（见下表）；"
        "其余开发者字段由手机插件写入，字段名是 `<来源>/<键>`。\n"
        "session 里有 `normalized_power`、`intensity_factor`、`training_stress_score`、`threshold_power`（设置了 FTP 时）。\n"
        "没有的数值（没定位、传感器没连上）写成 FIT 的无效值，不是 0。\n\n"
        "## CSV\n\n"
        "列（单位写在列名里）：\n\n`%s`\n\n"
        "空单元格表示这一秒没有该数值，不是 0。距离 `distance_m` 是从开始记录起的累计米数。\n\n"
        "## 位置来源\n\n"
        "| FIT 编号 | CSV 值 | 含义 |\n|---|---|---|\n",
        in->fw_version, in->generated_utc, in->activities, cols);
    if (k < 0 || (size_t)k >= cap) return 0;
    size_t n = (size_t)k;
    for (int i = 0; i <= FUS_DR_LOST; i++) {
        k = snprintf(buf + n, cap - n, "| %d | `%s` | %s |\n", i, csv_source_name((fusion_state_t)i), SOURCE_MEANING[i]);
        if (k < 0 || (size_t)k >= cap - n) return 0;
        n += (size_t)k;
    }
    return n;
}

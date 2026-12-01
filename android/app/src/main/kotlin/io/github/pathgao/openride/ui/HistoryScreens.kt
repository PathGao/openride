package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.hub.DemoData
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.RidesHub
import io.github.pathgao.openride.link.StorageState
import io.github.pathgao.openride.ui.components.Banner
import io.github.pathgao.openride.ui.components.BannerAction
import io.github.pathgao.openride.ui.components.BannerKind
import io.github.pathgao.openride.ui.components.ButtonKind
import io.github.pathgao.openride.ui.components.EmptyState
import io.github.pathgao.openride.ui.components.IconAction
import io.github.pathgao.openride.ui.components.ListRow
import io.github.pathgao.openride.ui.components.MetaItem
import io.github.pathgao.openride.ui.components.MetricChart
import io.github.pathgao.openride.ui.components.MiniChart
import io.github.pathgao.openride.ui.components.Note
import io.github.pathgao.openride.ui.components.SectionCard
import io.github.pathgao.openride.ui.components.Stat
import io.github.pathgao.openride.ui.components.StatusBadge
import io.github.pathgao.openride.ui.components.TileGrid
import io.github.pathgao.openride.ui.components.TileSize
import io.github.pathgao.openride.ui.components.Tone
import io.github.pathgao.openride.ui.components.ZoneBreakdown

/** 「记录」标签（docs/design/app.md F6）：本月汇总 + 按月分组的骑行列表 */
@Composable
fun HistoryScreen(nav: Nav) {
    val sync by RidesHub.sync.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    TabPage("记录") {
        when {
            link.status?.storage == StorageState.STORAGE_USB_MODE -> Banner("码表正连着电脑，断开后继续同步", BannerKind.INFO)
            sync == RidesHub.Sync.SYNCING -> Banner("正在从码表同步骑行记录…", BannerKind.INFO)
            sync == RidesHub.Sync.FAILED -> Banner("同步失败：码表没有回复", BannerKind.WARN) { BannerAction("重试", or.onWarn) { RidesHub.sync.value = RidesHub.Sync.DONE } }
            link.session != Session.State.READY && sync != RidesHub.Sync.NEVER -> StatusBadge("码表未连接 · 显示手机上的记录", Tone.NEUTRAL, icon = OrIcons.Offline)
        }
        if (sync == RidesHub.Sync.NEVER) {
            EmptyState("还没有骑行记录", Modifier.padding(top = 48.dp), icon = OrIcons.History, body = "码表上结束一次骑行，连上手机后自动同步")
            return@TabPage
        }
        val rides = DemoData.rides
        TileGrid(listOf(Stat("${rides.size}", "次", "本月骑行", OrIcons.Ride), Stat("%.0f".format(rides.sumOf { it.distanceKm }), "km", "距离", OrIcons.Distance),
            Stat(hm(rides.sumOf { it.movingS }), "", "时长", OrIcons.Timer)), columns = 3, size = TileSize.S)
        SectionCard("2026 年 11 月") {
            rides.forEach { r -> RideRow(r) { nav.open(Page.RideDetail(r.id)) } }
        }
        DemoTag()
    }
}

/** 一次骑行：迷你路线 + 标题 + 日期，尾部是同步徽章和距离 */
@Composable
private fun RideRow(r: DemoData.Ride, onClick: () -> Unit) {
    ListRow(r.title, subtitle = r.date + if (r.fromPhone) " · 手机" else "", chevron = false, onClick = onClick,
        leading = { MiniChart(DemoData.miniRoute(r.seed), or.road, Modifier.size(48.dp).clip(RoundedCornerShape(or.radius)).background(or.block).padding(8.dp), stroke = 2.5.dp) }) {
        Column(horizontalAlignment = Alignment.End, verticalArrangement = Arrangement.spacedBy(4.dp)) {
            SyncBadge(r)
            MetaItem(OrIcons.Distance, "%.1f km".format(r.distanceKm), or.ink)
        }
    }
}

@Composable
private fun SyncBadge(r: DemoData.Ride) = when (r.strava) {
    DemoData.Upload.DONE -> StatusBadge("已上传", Tone.OK, icon = OrIcons.Uploaded)
    DemoData.Upload.FAILED -> StatusBadge("上传失败", Tone.ERROR, icon = OrIcons.SyncProblem)
    else -> StatusBadge("已下载", Tone.NEUTRAL, icon = OrIcons.Download)
}

/** 单次详情：地图、摘要指标块、分图曲线、区间分布、AI 解读、上传 */
@Composable
fun RideDetailScreen(nav: Nav, id: String) {
    val r = DemoData.rides.firstOrNull { it.id == id } ?: return nav.back()
    var deleting by remember { mutableStateOf(false) }
    StatusBarIcons(darkIcons = !or.dark)
    Column(Modifier.fillMaxSize().background(or.bg)) {
        Box(Modifier.fillMaxWidth().height(220.dp)) {
            MapCanvas(Modifier.fillMaxSize(), DemoData.routePoints(2), me = DemoData.routePoints(2).first())
            Row(Modifier.statusBarsPadding().padding(8.dp).fillMaxWidth()) {
                IconAction(OrIcons.Back, "返回", nav::back, kind = ButtonKind.STRONG)
                Box(Modifier.weight(1f))
                IconAction(OrIcons.Delete, "删除", { deleting = true }, kind = ButtonKind.STRONG)
            }
        }
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(Dims.page), verticalArrangement = Arrangement.spacedBy(Dims.sectionGap)) {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(r.title, style = MaterialTheme.typography.headlineSmall, color = or.ink)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                    MetaItem(OrIcons.Schedule, r.date)
                    StatusBadge(if (r.fromPhone) "手机" else "码表", Tone.NEUTRAL, icon = if (r.fromPhone) OrIcons.Phone else OrIcons.Device)
                }
            }
            val hrZone = r.hrZonesS?.withIndex()?.maxByOrNull { it.value }?.index?.plus(1) ?: 0
            val pwZone = r.powerZonesS?.withIndex()?.maxByOrNull { it.value }?.index?.plus(1) ?: 0
            TileGrid(listOfNotNull(
                Stat("%.1f".format(r.distanceKm), "km", "距离", OrIcons.Distance), Stat(hms(r.movingS), "", "骑行时间", OrIcons.Timer),
                Stat("${r.ascentM}", "m", "爬升", OrIcons.Ascent), Stat("%.1f".format(r.avgSpeedKmh), "km/h", "均速", OrIcons.Speed),
                r.avgHr?.let { Stat("$it", "bpm", "均心率", OrIcons.Heart, zone = hrZone) }, r.avgPowerW?.let { Stat("$it", "W", "均功率", OrIcons.Power, zone = pwZone) },
            ), size = TileSize.S)
            SectionCard("曲线") {
                Column(Modifier.padding(vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(18.dp)) {
                    val km = listOf("0", "%.0f".format(r.distanceKm / 2), "%.0f km".format(r.distanceKm))
                    MetricChart("海拔", OrIcons.Ascent, or.ink2, DemoData.elevation(r.seed), "m", area = true, showAvg = false, xLabels = km, height = 72.dp)
                    if (r.avgHr != null) MetricChart("心率", OrIcons.Heart, ZONES[4], DemoData.heartRate(r.seed), "bpm", xLabels = km)
                    if (r.avgPowerW != null) MetricChart("功率", OrIcons.Power, or.blue, DemoData.power(r.seed), "W", xLabels = km)
                }
            }
            r.hrZonesS?.let { z -> SectionCard("心率区间（按时间）") { ZoneBreakdown(z, Modifier.padding(vertical = 10.dp)) } }
            r.powerZonesS?.let { z -> SectionCard("功率区间（按时间）") { ZoneBreakdown(z, Modifier.padding(vertical = 10.dp)) } }
            if (r.hrZonesS == null && r.powerZonesS == null) Note("这次没有心率和功率数据，没有区间分布")
            SectionCard("AI 教练") {
                ListRow(r.coach ?: "这次没有功率数据，只能按心率粗略估计负荷", icon = OrIcons.Coach, titleMaxLines = 6) {
                    r.tss?.let { StatusBadge("TSS $it", Tone.NEUTRAL, dot = false) }
                }
            }
            SectionCard("上传") {
                UploadRow("Strava", r.strava)
                UploadRow("intervals.icu", r.intervals)
            }
            DemoTag()
        }
    }
    if (deleting) AlertDialog(
        onDismissRequest = { deleting = false },
        title = { Text("删除这次骑行？") },
        text = { Text(if (r.onDevice) "可以只删手机上的副本，或同时删掉码表上的记录。删码表上的不能恢复。" else "码表上已经没有这次记录，删除手机上的副本后不能恢复。") },
        confirmButton = { TextButton(onClick = { deleting = false; nav.back() }) { Text(if (r.onDevice) "同时删码表上的" else "删除", color = or.err) } },
        dismissButton = {
            Row {
                TextButton(onClick = { deleting = false }) { Text("取消", color = or.ink) }
                if (r.onDevice) TextButton(onClick = { deleting = false; nav.back() }) { Text("只删手机上的", color = or.ink) }
            }
        },
    )
}

@Composable
private fun UploadRow(name: String, u: DemoData.Upload) {
    ListRow(name, icon = OrIcons.Upload, onClick = if (u == DemoData.Upload.FAILED) ({}) else null, chevron = false) {
        when (u) {
            DemoData.Upload.NOT_LINKED -> StatusBadge("未连接", Tone.NEUTRAL, icon = OrIcons.Link)
            DemoData.Upload.UPLOADING -> StatusBadge("上传中", Tone.INFO, icon = OrIcons.Sync)
            DemoData.Upload.DONE -> StatusBadge("已上传", Tone.OK, icon = OrIcons.Uploaded)
            DemoData.Upload.FAILED -> StatusBadge("失败 · 点此重试", Tone.ERROR, icon = OrIcons.Refresh)
        }
    }
}

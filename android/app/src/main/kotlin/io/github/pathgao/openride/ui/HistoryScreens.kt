package io.github.pathgao.openride.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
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
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.hub.DemoData
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.RidesHub
import io.github.pathgao.openride.link.StorageState
import kotlin.math.sin

/** 「记录」标签（docs/design/app.md F6）：按月分组的骑行列表 */
@Composable
fun HistoryScreen(nav: Nav) {
    val sync by RidesHub.sync.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    TabPage("记录") {
        when {
            link.status?.storage == StorageState.STORAGE_USB_MODE -> Banner("码表正连着电脑，断开后继续同步", BannerKind.INFO)
            sync == RidesHub.Sync.SYNCING -> Banner("正在从码表同步骑行记录…", BannerKind.INFO)
            sync == RidesHub.Sync.FAILED -> Banner("同步失败：码表没有回复", BannerKind.WARN) {
                Text("重试", Modifier.clickable { RidesHub.sync.value = RidesHub.Sync.DONE }.padding(8.dp), color = or.onWarn, fontWeight = FontWeight.Bold)
            }
            link.session != Session.State.READY && sync != RidesHub.Sync.NEVER -> Hint("码表没连上，下面是手机上已有的记录")
        }
        if (sync == RidesHub.Sync.NEVER) {
            Column(Modifier.fillMaxWidth().padding(vertical = 48.dp), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Icon(OrIcons.History, null, Modifier.size(40.dp), tint = or.ink2)
                Text("还没有骑行记录", style = MaterialTheme.typography.titleMedium, color = or.ink)
                Text("在码表上结束一次骑行，连上手机后会自动同步过来", color = or.ink2, style = MaterialTheme.typography.bodyMedium)
            }
            return@TabPage
        }
        Text("2026 年 11 月", fontSize = 13.sp, color = or.ink2)
        DemoData.rides.forEach { r -> RideRow(r) { nav.open(Page.RideDetail(r.id)) } }
        DemoTag()
    }
}

@Composable
private fun RideRow(r: DemoData.Ride, onClick: () -> Unit) {
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).background(if (or.dark) or.block else or.bg).clickable(onClick = onClick).padding(vertical = 10.dp, horizontal = if (or.dark) 12.dp else 0.dp),
        verticalAlignment = Alignment.CenterVertically) {
        MiniRoute(r.seed, Modifier.size(56.dp).clip(RoundedCornerShape(or.radius)).background(or.block))
        Column(Modifier.weight(1f).padding(start = 12.dp)) {
            Text(r.title, style = MaterialTheme.typography.titleMedium, color = or.ink)
            Text(r.date + if (r.fromPhone) " · 手机记录" else "", fontSize = 12.sp, color = or.ink2)
            Text("%.1f km · %s · 爬升 %d m".format(r.distanceKm, hms(r.movingS), r.ascentM), fontSize = 14.sp, color = or.ink)
        }
        SyncMark(r)
    }
}

@Composable
private fun SyncMark(r: DemoData.Ride) {
    val (t, c) = when {
        r.strava == DemoData.Upload.DONE -> "已上传" to or.ok
        r.strava == DemoData.Upload.FAILED -> "上传失败" to or.err
        else -> "已下载" to or.ink2
    }
    Text(t, fontSize = 12.sp, color = c)
}

@Composable
private fun MiniRoute(seed: Int, modifier: Modifier) {
    val road = or.road
    Canvas(modifier.padding(8.dp)) {
        val p = Path()
        for (i in 0..20) {
            val t = i / 20f
            val x = t * size.width
            val y = size.height * (0.5f + 0.35f * sin(t * 6.2f + seed).toFloat() * (if (seed % 2 == 0) 0.6f else 1f))
            if (i == 0) p.moveTo(x, y) else p.lineTo(x, y)
        }
        drawPath(p, road, style = Stroke(3.dp.toPx()))
    }
}

/** 单次详情：地图、摘要、曲线、区间分布、AI 解读、上传 */
@Composable
fun RideDetailScreen(nav: Nav, id: String) {
    val r = DemoData.rides.firstOrNull { it.id == id } ?: return nav.back()
    var deleting by remember { mutableStateOf(false) }
    StatusBarIcons(darkIcons = !or.dark)
    Column(Modifier.fillMaxSize().background(or.bg)) {
        Box(Modifier.fillMaxWidth().height(240.dp)) {
            MapCanvas(Modifier.fillMaxSize(), DemoData.routePoints(2), me = DemoData.routePoints(2).first())
            Row(Modifier.statusBarsPadding().padding(8.dp).fillMaxWidth()) {
                IconButton(onClick = nav::back, Modifier.clip(CircleShape).background(or.bg)) { Icon(OrIcons.Back, "返回", tint = or.ink) }
                Box(Modifier.weight(1f))
                TextButton(onClick = { deleting = true }, Modifier.clip(RoundedCornerShape(20.dp)).background(or.bg)) { Text("删除", color = or.ink) }
            }
        }
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp), verticalArrangement = Arrangement.spacedBy(20.dp)) {
            Column {
                Text(r.title, style = MaterialTheme.typography.headlineSmall, color = or.ink)
                Text(r.date + if (r.fromPhone) " · 来源：手机" else " · 来源：openride 码表", fontSize = 13.sp, color = or.ink2)
            }
            Stats(listOf(Triple("%.1f".format(r.distanceKm), "km", "距离"), Triple(hms(r.movingS), "", "骑行时间"),
                r.avgPowerW?.let { Triple("$it", "W", "平均功率") } ?: Triple("%.1f".format(r.avgSpeedKmh), "km/h", "平均速度")))
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text("海拔 · 心率 · 功率", fontSize = 13.sp, color = or.ink2)
                Series(r, Modifier.fillMaxWidth().height(120.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                    Legend(or.line, "海拔"); if (r.avgHr != null) Legend(ZONES[4], "心率"); if (r.avgPowerW != null) Legend(or.blue, "功率")
                }
            }
            r.hrZonesS?.let { ZoneBar(it, "心率区间 Z1–Z5（按时间）") }
            r.powerZonesS?.let { ZoneBar(it, "功率区间 Z1–Z7（按时间）") }
            if (r.hrZonesS == null && r.powerZonesS == null) Hint("这次没有心率和功率数据，没有区间分布")
            Section("AI 教练") {
                Text(r.coach ?: "这次没有功率数据，只能按心率粗略估计负荷。", color = or.ink, style = MaterialTheme.typography.bodyMedium)
                r.tss?.let { Text("训练负荷 TSS $it", fontSize = 13.sp, color = or.ink2) }
            }
            Section("上传") {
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
private fun Legend(c: androidx.compose.ui.graphics.Color, t: String) = Row(verticalAlignment = Alignment.CenterVertically) {
    Box(Modifier.size(10.dp, 3.dp).background(c)); Text(" $t", fontSize = 12.sp, color = or.ink2)
}

@Composable
private fun UploadRow(name: String, u: DemoData.Upload) {
    val (t, c) = when (u) {
        DemoData.Upload.NOT_LINKED -> "未连接账号" to or.ink2
        DemoData.Upload.UPLOADING -> "上传中…" to or.ink2
        DemoData.Upload.DONE -> "已上传" to or.ok
        DemoData.Upload.FAILED -> "上传失败，点此重试" to or.err
    }
    Row(Modifier.fillMaxWidth().heightIn(min = 44.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(name, Modifier.weight(1f), color = or.ink); Text(t, color = c, fontSize = 14.sp)
    }
}

@Composable
private fun Series(r: DemoData.Ride, modifier: Modifier) {
    val elevFill = or.line; val elevLine = or.ink2; val hr = ZONES[4]; val pw = or.blue
    Canvas(modifier) {
        fun path(f: (Float) -> Float): Path = Path().apply {
            for (i in 0..60) { val t = i / 60f; val x = t * size.width; val y = size.height * (1 - f(t)); if (i == 0) moveTo(x, y) else lineTo(x, y) }
        }
        val elev = path { t -> 0.15f + 0.3f * (sin(t * 4f + r.seed) * 0.5f + 0.5f) * t + 0.1f * sin(t * 13f) }
        drawPath(Path().apply { addPath(elev); lineTo(size.width, size.height); lineTo(0f, size.height); close() }, elevFill)
        drawPath(elev, elevLine, style = Stroke(1.dp.toPx()))
        if (r.avgHr != null) drawPath(path { t -> 0.55f + 0.18f * sin(t * 9f + 1) + 0.05f * sin(t * 37f) }, hr, style = Stroke(1.5.dp.toPx()))
        if (r.avgPowerW != null) drawPath(path { t -> 0.5f + 0.25f * sin(t * 15f) * sin(t * 3f + r.seed) + 0.08f * sin(t * 51f) }, pw, style = Stroke(1.2.dp.toPx()))
    }
}

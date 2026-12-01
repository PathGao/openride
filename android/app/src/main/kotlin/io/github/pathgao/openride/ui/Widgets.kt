package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shadow
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.pathgao.openride.hub.DemoData
import io.github.pathgao.openride.hub.RidesHub

private val NearBlack = Color(0xFF141414)

/**
 * 页眉。白天是方向 C 的黑色粗页眉（白字），夜间按 B 和页面同底。状态栏也铺同一个颜色
 */
@Composable
fun Header(title: String, onBack: (() -> Unit)? = null, actions: @Composable RowScope.() -> Unit = {}) {
    StatusBarIcons(darkIcons = false)
    val bar = if (or.dark) or.bg else NearBlack
    val fg = if (or.dark) or.ink else Color.White
    Row(Modifier.fillMaxWidth().background(bar).statusBarsPadding().height(56.dp).padding(start = if (onBack == null) 16.dp else 4.dp, end = 4.dp),
        verticalAlignment = Alignment.CenterVertically) {
        onBack?.let { IconButton(onClick = it) { Icon(OrIcons.Back, "返回", tint = fg) } }
        Text(title, Modifier.weight(1f), style = MaterialTheme.typography.titleLarge, color = fg, maxLines = 1, overflow = TextOverflow.Ellipsis)
        actions()
    }
}

/** 二级页：页眉带返回，内容可滚动 */
@Composable
fun SubPage(title: String, onBack: () -> Unit, actions: @Composable RowScope.() -> Unit = {}, content: @Composable ColumnScope.() -> Unit) =
    TabPage(title, onBack, actions, content)

/** 标签页或二级页的骨架：页眉 + 可滚动内容 */
@Composable
fun TabPage(title: String, onBack: (() -> Unit)? = null, actions: @Composable RowScope.() -> Unit = {}, content: @Composable ColumnScope.() -> Unit) {
    Column(Modifier.fillMaxSize().background(or.bg)) {
        Header(title, onBack, actions)
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 16.dp).padding(top = 16.dp, bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(20.dp), content = content)
    }
}

/** 状态栏图标深浅跟着页面顶部：黑色页眉上用浅色图标，白天的地图上用深色图标 */
@Composable
fun StatusBarIcons(darkIcons: Boolean) {
    val view = androidx.compose.ui.platform.LocalView.current
    if (!view.isInEditMode) androidx.compose.runtime.SideEffect {
        val window = (view.context as? android.app.Activity)?.window ?: return@SideEffect
        androidx.core.view.WindowCompat.getInsetsController(window, view).isAppearanceLightStatusBars = darkIcons
    }
}

/** 列表行：最小 56 dp，整行可点 */
@Composable
fun NavRow(title: String, value: String? = null, valueColor: Color = or.ink2, sub: String? = null, onClick: (() -> Unit)?) {
    Row(Modifier.fillMaxWidth().heightIn(min = 52.dp).clip(RoundedCornerShape(or.radius)).then(if (onClick != null) Modifier.clickable(onClick = onClick) else Modifier).padding(vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.bodyLarge, color = or.ink)
            sub?.let { Text(it, style = MaterialTheme.typography.bodySmall, color = or.ink2) }
        }
        value?.let { Text(it, style = MaterialTheme.typography.bodyMedium, color = valueColor) }
        if (onClick != null) Icon(OrIcons.Chevron, null, Modifier.padding(start = 4.dp).size(18.dp), tint = or.ink2)
    }
}

@Composable
fun Hint(text: String, color: Color = or.ink2) = Text(text, style = MaterialTheme.typography.bodySmall, color = color)

/** 横条提示：断开、偏航、过期。颜色从不单独表意，条上总有文字 */
enum class BannerKind { ERROR, WARN, ROAD, INFO }

@Composable
fun Banner(text: String, kind: BannerKind, modifier: Modifier = Modifier, action: (@Composable () -> Unit)? = null) {
    val (bg, fg) = when (kind) {
        BannerKind.ERROR -> or.err to Color.White
        BannerKind.WARN -> or.warn to or.onWarn
        BannerKind.ROAD -> or.road to NearBlack
        BannerKind.INFO -> or.block to or.ink
    }
    Row(modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).background(bg).heightIn(min = 44.dp).padding(horizontal = 14.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Text(text, Modifier.weight(1f), color = fg, style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.Medium))
        action?.invoke()
    }
}

@Composable
fun DemoTag(modifier: Modifier = Modifier) {
    Text("演示数据", modifier.clip(RoundedCornerShape(4.dp)).background(or.bg.copy(alpha = .9f)).padding(horizontal = 6.dp, vertical = 2.dp),
        style = MaterialTheme.typography.labelSmall, color = or.ink2)
}

/** 夜间读数的橙色柔光（方向 B） */
@Composable
fun glow(): Shadow? = if (or.dark) Shadow(or.road.copy(alpha = .55f), Offset.Zero, 18f) else null

/**
 * 数据格。白天（C）：有区间时整格铺区间色、黑字，区间号写在黑底小签上；夜间（B）：深色圆角块、橙色发光读数、底边区间色。
 * 区间号总写出来，颜色不单独表意（ui.md 13.2 规则 1）。
 */
@Composable
fun LiveCell(name: String, unit: String, value: String, zone: Int, modifier: Modifier = Modifier, height: Dp = 96.dp, stale: Boolean = false) {
    val zc = if (zone > 0) ZONES[zone - 1] else null
    if (!or.dark) {
        Column(modifier.height(height).clip(RoundedCornerShape(2.dp)).background(if (stale) or.block else zc ?: or.block).padding(horizontal = 10.dp, vertical = 8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(name, Modifier.weight(1f), fontSize = 13.sp, color = NearBlack)
                if (zc != null && !stale) Text("Z$zone", Modifier.background(NearBlack).padding(horizontal = 5.dp), style = Numeric, fontSize = 13.sp, color = Color.White)
                else Text(unit, fontSize = 13.sp, color = if (stale) or.ink2 else NearBlack)
            }
            Box(Modifier.fillMaxWidth().weight(1f), contentAlignment = Alignment.Center) {
                Text(value, style = Numeric, fontSize = 40.sp, color = if (stale) or.ink2 else NearBlack, maxLines = 1)
            }
        }
    } else {
        Column(modifier.height(height).clip(RoundedCornerShape(or.radius)).background(or.block)
            .drawBehind { if (zc != null && !stale) drawRect(zc, Offset(0f, size.height - 4.dp.toPx()), androidx.compose.ui.geometry.Size(size.width, 4.dp.toPx())) }
            .padding(horizontal = 10.dp, vertical = 8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(name, fontSize = 13.sp, color = or.ink2)
                if (zc != null) Text(" Z$zone", style = Numeric, fontSize = 13.sp, color = zc)
                Spacer(Modifier.weight(1f))
                Text(unit, fontSize = 13.sp, color = or.ink2)
            }
            Box(Modifier.fillMaxWidth().weight(1f), contentAlignment = Alignment.Center) {
                Text(value, style = Numeric.copy(shadow = if (stale) null else glow()), fontSize = 40.sp, color = if (stale) or.ink2 else or.road, maxLines = 1)
            }
        }
    }
}

/** 摘要一排：大数字 + 单位 + 名称。白天细线分隔，夜间圆角块 */
@Composable
fun Stats(items: List<Triple<String, String, String>>, modifier: Modifier = Modifier) {
    Row(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(if (or.dark) 8.dp else 0.dp)) {
        items.forEachIndexed { i, (v, u, n) ->
            Column(Modifier.weight(1f).then(
                if (or.dark) Modifier.clip(RoundedCornerShape(or.radius)).background(or.block).padding(horizontal = 10.dp, vertical = 8.dp)
                else Modifier.drawBehind { if (i > 0) drawLine(Day.line, Offset(0f, 4f), Offset(0f, size.height - 4f), 1.dp.toPx()) }.padding(start = if (i > 0) 12.dp else 0.dp, top = 2.dp, bottom = 2.dp))) {
                Row(verticalAlignment = Alignment.Bottom) {
                    Text(v, style = Numeric, fontSize = 26.sp, color = or.ink, maxLines = 1)
                    if (u.isNotEmpty()) Text(" $u", Modifier.padding(bottom = 4.dp), fontSize = 12.sp, color = or.ink2)
                }
                Text(n, fontSize = 12.sp, color = or.ink2)
            }
        }
    }
}

/** 区间分布条：按时间占比分段，段下写区间号（占比太小的段不写） */
@Composable
fun ZoneBar(seconds: List<Int>, label: String, modifier: Modifier = Modifier) {
    val total = seconds.sum().coerceAtLeast(1)
    Column(modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth().height(12.dp), horizontalArrangement = Arrangement.spacedBy(2.dp)) {
            seconds.forEachIndexed { i, s ->
                if (s > 0) Box(Modifier.weight(s.toFloat()).fillMaxSize().clip(RoundedCornerShape(if (or.dark) 4.dp else 0.dp)).background(ZONES[i]))
            }
        }
        Row(Modifier.fillMaxWidth().padding(top = 2.dp), horizontalArrangement = Arrangement.spacedBy(2.dp)) {
            seconds.forEachIndexed { i, s ->
                if (s > 0) Text(if (s * 100 / total >= 9) "Z${i + 1}" else "", Modifier.weight(s.toFloat()), fontSize = 11.sp, color = or.ink2, textAlign = TextAlign.Center)
            }
        }
        Text(label, fontSize = 12.sp, color = or.ink2)
    }
}

fun hms(s: Int) = if (s >= 3600) "%d:%02d:%02d".format(s / 3600, s / 60 % 60, s % 60) else "%d:%02d".format(s / 60, s % 60)
fun hm(s: Int) = "%d:%02d".format(s / 3600, s / 60 % 60)
fun relativeDay(days: Int) = when (days) { 0 -> "今天"; 1 -> "昨天"; 2 -> "前天"; in 3..6 -> "$days 天前"; else -> "${days / 7} 周前" }

/**
 * 首页「上次骑行」卡（用户 2026-12-01：以 visual-directions.html 方向 C 的 App 首页四格为底，加时长和心率区间分布条）。
 * 白天：四格整格上色（距离橙底、时长黑底、均心率和均功率铺各自的区间色）；夜间按 B：深色圆角块、橙色发光读数、底边区间色。
 * 没有心率时分布条改用功率；都没有时不画条，四格里换成平均速度和爬升。
 */
@Composable
fun LastRideCard(sync: RidesHub.Sync, ride: DemoData.Ride?, onOpen: () -> Unit, onConnect: () -> Unit, onRetry: () -> Unit) {
    Column(Modifier.fillMaxWidth()) {
        Row(Modifier.padding(bottom = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(if (ride != null) "上次骑行 · ${relativeDay(ride.daysAgo)}" else "上次骑行", fontSize = 13.sp, color = or.ink2, modifier = Modifier.weight(1f))
            // 具体开始时刻放在相对时间旁边（用户 2026-12-01）：「昨天」一眼看出隔了多久，具体时刻分得清是哪一次
            if (sync == RidesHub.Sync.SYNCING) Text("正在从码表同步…", fontSize = 13.sp, color = or.ink2)
            else ride?.let { Text(it.startedAt, fontSize = 13.sp, color = or.ink2) }
        }
        when {
            ride == null && sync == RidesHub.Sync.NEVER -> EmptyRide(onConnect)
            ride == null && sync == RidesHub.Sync.SYNCING -> Box(Modifier.fillMaxWidth().height(120.dp).clip(RoundedCornerShape(or.radius)).background(or.block), Alignment.Center) {
                Text("正在从码表读取骑行记录", color = or.ink2)
            }
            ride != null -> {
                RideGrid(ride, onOpen)
                if (sync == RidesHub.Sync.FAILED) Banner("同步失败：码表没有回复。显示的是手机上已有的最近一次", BannerKind.WARN, Modifier.padding(top = 8.dp)) {
                    Text("重试", Modifier.clickable(onClick = onRetry).padding(8.dp), color = or.onWarn, fontWeight = FontWeight.Bold)
                }
            }
            else -> Banner("同步失败：码表没有回复", BannerKind.WARN) { Text("重试", Modifier.clickable(onClick = onRetry).padding(8.dp), color = or.onWarn, fontWeight = FontWeight.Bold) }
        }
    }
}

@Composable
private fun EmptyRide(onConnect: () -> Unit) {
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).background(or.block).padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Text("还没有骑行记录", style = MaterialTheme.typography.titleMedium, color = or.ink)
        Text("连上码表，在码表上开始并结束一次骑行，记录会自动同步到这里。", color = or.ink2, style = MaterialTheme.typography.bodyMedium)
        Surface(onClick = onConnect, shape = RoundedCornerShape(or.radius), color = or.strong) {
            Text("连接码表", Modifier.padding(horizontal = 18.dp, vertical = 12.dp), color = or.onStrong, fontWeight = FontWeight.Bold)
        }
    }
}

@Composable
private fun RideGrid(r: DemoData.Ride, onOpen: () -> Unit) {
    val hrZone = r.avgHr?.let { zoneOf(r.hrZonesS) }
    val pwZone = r.avgPowerW?.let { zoneOf(r.powerZonesS) }
    data class C(val v: String, val n: String, val bg: Color?, val zone: Int = 0)
    val third = r.avgHr?.let { C("$it", "均心率", hrZone?.let { z -> ZONES[z - 1] }, hrZone ?: 0) } ?: C("%.1f".format(r.avgSpeedKmh), "均速 km/h", null)
    val fourth = r.avgPowerW?.let { C("$it", "均功率", pwZone?.let { z -> ZONES[z - 1] }, pwZone ?: 0) } ?: C("${r.ascentM}", "爬升 m", null)
    val cells = listOf(C("%.1f".format(r.distanceKm), "km", or.road), C(hm(r.movingS), "时长", NearBlack), third, fourth)
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).clickable(onClick = onOpen)) {
        if (!or.dark) {
            // C：四格整格上色，格间无缝；底色为空的格是白底黑字
            Column {
                cells.chunked(2).forEach { row ->
                    Row {
                        row.forEach { c ->
                            val bg = c.bg ?: Day.bg
                            val fg = if (bg == NearBlack) Color.White else NearBlack
                            Column(Modifier.weight(1f).background(bg).padding(horizontal = 14.dp, vertical = 10.dp)) {
                                Text(c.v, style = Numeric, fontSize = 32.sp, color = fg, maxLines = 1)
                                Text(c.n + if (c.zone > 0) " · Z${c.zone}" else "", fontSize = 12.sp, color = fg)
                            }
                        }
                    }
                }
            }
        } else {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                cells.chunked(2).forEach { row ->
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        row.forEachIndexed { i, c ->
                            val zc = if (c.zone > 0) ZONES[c.zone - 1] else null
                            Column(Modifier.weight(1f).clip(RoundedCornerShape(or.radius)).background(or.block)
                                .drawBehind { if (zc != null) drawRect(zc, Offset(0f, size.height - 4.dp.toPx()), androidx.compose.ui.geometry.Size(size.width, 4.dp.toPx())) }
                                .padding(horizontal = 14.dp, vertical = 10.dp)) {
                                val accent = c.bg == or.road
                                Text(c.v, style = Numeric.copy(shadow = if (accent) glow() else null), fontSize = 32.sp, color = if (accent) or.road else or.ink, maxLines = 1)
                                Text(c.n + if (zc != null) " · Z${c.zone}" else "", fontSize = 12.sp, color = or.ink2)
                            }
                        }
                    }
                }
            }
        }
        val bar = r.hrZonesS?.let { it to "心率区间分布 Z1–Z5" } ?: r.powerZonesS?.let { it to "功率区间分布 Z1–Z7" }
        bar?.let { (z, label) -> ZoneBar(z, label, Modifier.padding(top = 10.dp)) }
    }
}

/** 时间最多的区间当作「这次的区间」，只用于给均值格上色 */
private fun zoneOf(seconds: List<Int>?): Int? = seconds?.withIndex()?.maxByOrNull { it.value }?.index?.plus(1)

/** 小圆点 */
@Composable
fun Dot(color: Color, size: Dp = 10.dp) = Box(Modifier.size(size).background(color, CircleShape))

@Composable
fun Gap(h: Dp) = Spacer(Modifier.height(h).width(1.dp))

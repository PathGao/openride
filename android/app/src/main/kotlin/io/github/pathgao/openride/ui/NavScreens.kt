package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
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
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.BuildConfig
import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.core.nav.RoutePlan
import io.github.pathgao.openride.core.nav.RoutePlan.Event
import io.github.pathgao.openride.core.nav.RoutePlan.State
import io.github.pathgao.openride.hub.DemoData
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.PhoneRideHub
import io.github.pathgao.openride.hub.PlanHub
import io.github.pathgao.openride.hub.RidesHub
import io.github.pathgao.openride.ui.components.ActionButton
import io.github.pathgao.openride.ui.components.ActionDock
import io.github.pathgao.openride.ui.components.Banner
import io.github.pathgao.openride.ui.components.BannerAction
import io.github.pathgao.openride.ui.components.BannerKind
import io.github.pathgao.openride.ui.components.BigAction
import io.github.pathgao.openride.ui.components.BusyLine
import io.github.pathgao.openride.ui.components.ButtonKind
import io.github.pathgao.openride.ui.components.Chip
import io.github.pathgao.openride.ui.components.Choice
import io.github.pathgao.openride.ui.components.Dot
import io.github.pathgao.openride.ui.components.EmptyState
import io.github.pathgao.openride.ui.components.IconAction
import io.github.pathgao.openride.ui.components.ListRow
import io.github.pathgao.openride.ui.components.MetaItem
import io.github.pathgao.openride.ui.components.MetricChart
import io.github.pathgao.openride.ui.components.Note
import io.github.pathgao.openride.ui.components.SectionCard
import io.github.pathgao.openride.ui.components.SegmentedChoice
import io.github.pathgao.openride.ui.components.Stat
import io.github.pathgao.openride.ui.components.StatusBadge
import io.github.pathgao.openride.ui.components.TileFill
import io.github.pathgao.openride.ui.components.TileGrid
import io.github.pathgao.openride.ui.components.TileSize
import io.github.pathgao.openride.ui.components.Tone
import io.github.pathgao.openride.ui.components.ZoneBar

/** 首页（方向 1「路线优先」）：地图在底层，顶部码表状态，底部抽屉在「没在骑」和「骑行中」之间切换 */
@Composable
fun HomeScreen(nav: Nav) {
    val plan by PlanHub.plan.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val sync by RidesHub.sync.collectAsStateWithLifecycle()
    StatusBarIcons(darkIcons = !or.dark)
    Box(Modifier.fillMaxSize()) {
        MapCanvas(Modifier.fillMaxSize(), route = plan.route?.points?.takeIf { plan.navigating })
        Column(Modifier.statusBarsPadding().padding(horizontal = 12.dp, vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                DevicePill(link) { nav.go(Tab.DEVICE) }
                Box(Modifier.weight(1f))
                Surface(onClick = { nav.open(Page.AppSettings) }, shape = CircleShape, color = or.bg, shadowElevation = 3.dp, modifier = Modifier.size(Dims.touch)) {
                    Box(contentAlignment = Alignment.Center) { Icon(OrIcons.Gear, "设置", Modifier.size(Dims.icon), tint = or.ink) }
                }
            }
            if (plan.navigating) TurnBanner()
        }
        Sheet(Modifier.align(Alignment.BottomCenter), if (plan.navigating) null else .62f) {
            if (plan.navigating) RidePanel(plan, link) else IdlePanel(nav, plan, sync, link)
        }
    }
}

/** 地图上的码表胶囊：连接点 + 名字 + 电量 */
@Composable
fun DevicePill(link: LinkClient.State, onClick: () -> Unit) {
    val (dot, text) = when (link.session) {
        Session.State.READY -> or.blue to "openride 码表"
        Session.State.SECURING, Session.State.SUBSCRIBING, Session.State.HELLO_SENT -> or.ink2 to "正在连接码表…"
        Session.State.NEED_PAIRING -> or.err to "需要重新配对"
        Session.State.OTA_ONLY -> or.warn to "码表需要升级固件"
        Session.State.DISCONNECTED -> if (link.settings != null) or.err to "码表已断开" else or.ink2 to "添加码表"
    }
    Surface(onClick = onClick, shape = CircleShape, color = or.bg, shadowElevation = 3.dp) {
        Row(Modifier.heightIn(min = Dims.touch).padding(horizontal = 14.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Icon(if (link.session == Session.State.DISCONNECTED && link.settings == null) OrIcons.Plus else OrIcons.Device, null, Modifier.size(20.dp), tint = or.ink)
            Text(text, color = or.ink, style = MaterialTheme.typography.bodyMedium, fontWeight = FontWeight.Medium)
            if (link.session == Session.State.READY) {
                Dot(dot, 8.dp)
                MetaItem(OrIcons.Battery, "${link.status?.batteryPercent?.takeIf { it > 0 } ?: 82}%", or.ink)
            } else if (link.settings != null || link.session != Session.State.DISCONNECTED) Dot(dot, 8.dp)
        }
    }
}

/** 下一转向（演示数据）。白天黑底（C 的黑色页眉），夜间深色块；箭头橙色 */
@Composable
private fun TurnBanner() {
    Row(Modifier.fillMaxWidth().shadow(4.dp, RoundedCornerShape(or.radius)).clip(RoundedCornerShape(or.radius)).background(if (or.dark) or.block else or.header)
        .padding(horizontal = 14.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
        Icon(OrIcons.TurnRight, "右转", Modifier.size(44.dp), tint = or.road)
        Text("320", Modifier.padding(start = 10.dp), style = Numeric, fontSize = 40.sp, color = or.onHeader)
        Text(" m", Modifier.padding(top = 14.dp), fontSize = 14.sp, color = or.onHeader2)
        Box(Modifier.weight(1f))
        Column(horizontalAlignment = Alignment.End) {
            Text("科苑路", fontSize = 18.sp, color = or.onHeader, fontWeight = FontWeight.Bold)
            Text("右转", fontSize = 13.sp, color = or.onHeader2)
        }
    }
}

/** 底部抽屉：顶部拖手，内容可滚动。[height] 为 null 时按内容高（骑行中面板） */
@Composable
private fun Sheet(modifier: Modifier, height: Float?, content: @Composable ColumnScope.() -> Unit) {
    Surface(modifier.fillMaxWidth().then(if (height != null) Modifier.fillMaxHeight(height) else Modifier), shape = RoundedCornerShape(topStart = or.radius + 12.dp, topEnd = or.radius + 12.dp), color = or.bg, shadowElevation = 12.dp) {
        Column(Modifier.verticalScroll(rememberScrollState()).padding(horizontal = Dims.page).padding(bottom = Dims.page)) {
            Box(Modifier.fillMaxWidth().padding(vertical = 10.dp), Alignment.Center) { Box(Modifier.size(36.dp, 4.dp).background(or.line, RoundedCornerShape(2.dp))) }
            content()
        }
    }
}

/** 搜索框外形（点开进搜索页） */
@Composable
private fun SearchField(text: String, onClick: (() -> Unit)?) {
    Row(Modifier.fillMaxWidth().height(Dims.button).clip(RoundedCornerShape(or.radius + 4.dp)).background(or.block)
        .then(if (onClick != null) Modifier.clickable(onClick = onClick) else Modifier).padding(horizontal = 14.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Icon(OrIcons.Search, null, Modifier.size(Dims.icon), tint = or.ink2)
        Text(text, Modifier.padding(start = 10.dp), color = or.ink2, style = MaterialTheme.typography.bodyLarge)
    }
}

@Composable
private fun IdlePanel(nav: Nav, plan: RoutePlan, sync: RidesHub.Sync, link: LinkClient.State) {
    val phone by PhoneRideHub.ride.collectAsStateWithLifecycle()
    Column(verticalArrangement = Arrangement.spacedBy(16.dp)) {
        if (phone.active) Banner("手机正在记录骑行", BannerKind.INFO, Modifier.clickable { nav.open(Page.PhoneRide) }) { BannerAction("打开", or.ink) { nav.open(Page.PhoneRide) } }
        SearchField("去哪儿？") { nav.open(Page.PlaceSearch) }
        if (plan.route != null && plan.hasDestination && plan.state in setOf(State.READY, State.STALE)) {
            Banner("去 ${plan.stops.last().name} 的路线已规划好", BannerKind.ROAD, Modifier.clickable { nav.go(Tab.ROUTES) }) { BannerAction("查看", or.onBright) { nav.go(Tab.ROUTES) } }
        } else Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            DemoData.places.take(3).forEach { p -> Chip(p.name, OrIcons.Schedule) { PlanHub.send(Event.SetDestination(p)); nav.go(Tab.ROUTES) } }
        }
        LastRideCard(sync, DemoData.rides.first().takeIf { sync != RidesHub.Sync.NEVER },
            onOpen = { nav.open(Page.RideDetail(DemoData.rides.first().id)) }, onConnect = { nav.go(Tab.DEVICE) }, onRetry = { RidesHub.sync.value = RidesHub.Sync.DONE })
        SectionCard(null) {
            ListRow("1.5 小时 Z2 有氧", icon = OrIcons.Coach, subtitle = "AI 教练 · 今天", onClick = { nav.open(Page.Coach) }) { StatusBadge("状态 +6", Tone.OK) }
            if (link.session != Session.State.READY && !phone.active)
                ListRow("没带码表？用手机骑", icon = OrIcons.Phone, subtitle = "手机定位加蓝牙传感器", onClick = { nav.open(Page.PhoneRide) })
        }
    }
}

/**
 * 首页「上次骑行」卡（用户 2026-12-01：以 visual-directions.html 方向 C 的 App 首页四格为底，加开始时刻和心率区间分布条）。
 * 四格是独立的块（TileGrid）：白天距离橙底、时长黑底、均心率和均功率铺各自的区间色，块间留白，同色相邻也分得开；
 * 夜间按 B：深色圆角块、距离橙色发光读数、底边区间色。没有心率时分布条改用功率；都没有时不画条，四格里换成平均速度和爬升。
 */
@Composable
private fun LastRideCard(sync: RidesHub.Sync, ride: DemoData.Ride?, onOpen: () -> Unit, onConnect: () -> Unit, onRetry: () -> Unit) {
    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("上次骑行", style = MaterialTheme.typography.titleMedium, color = or.ink)
            // 具体开始时刻放在相对时间旁边（用户 2026-12-01）：「昨天」一眼看出隔了多久，具体时刻分得清是哪一次
            ride?.let { StatusBadge(relativeDay(it.daysAgo), Tone.NEUTRAL, dot = false) }
            Spacer(Modifier.weight(1f))
            if (sync == RidesHub.Sync.SYNCING) StatusBadge("正在同步", Tone.INFO, icon = OrIcons.Sync)
            else ride?.let { Text(it.startedAt, fontSize = 13.sp, color = or.ink2) }
        }
        when {
            ride == null && sync == RidesHub.Sync.NEVER -> SectionCard(null) {
                EmptyState("还没有骑行记录", icon = OrIcons.Ride, body = "码表上骑完一次，连上手机自动同步") {
                    ActionButton("连接码表", onConnect, icon = OrIcons.Bluetooth)
                }
            }
            ride == null && sync == RidesHub.Sync.SYNCING -> SectionCard(null) { BusyLine("正在从码表读取骑行记录", Modifier.padding(vertical = 24.dp)) }
            ride != null -> {
                RideTiles(ride, onOpen)
                if (sync == RidesHub.Sync.FAILED) Banner("同步失败：码表没有回复。这是手机上已有的最近一次", BannerKind.WARN) { BannerAction("重试", or.onWarn, onRetry) }
            }
            else -> Banner("同步失败：码表没有回复", BannerKind.WARN) { BannerAction("重试", or.onWarn, onRetry) }
        }
    }
}

@Composable
private fun RideTiles(r: DemoData.Ride, onOpen: () -> Unit) {
    val hrZone = r.avgHr?.let { zoneOf(r.hrZonesS) } ?: 0
    val pwZone = r.avgPowerW?.let { zoneOf(r.powerZonesS) } ?: 0
    val third = r.avgHr?.let { Stat("$it", "bpm", "均心率", OrIcons.Heart, zone = hrZone) } ?: Stat("%.1f".format(r.avgSpeedKmh), "km/h", "均速", OrIcons.Speed)
    val fourth = r.avgPowerW?.let { Stat("$it", "W", "均功率", OrIcons.Power, zone = pwZone) } ?: Stat("${r.ascentM}", "m", "爬升", OrIcons.Ascent)
    val tiles = listOf(Stat("%.1f".format(r.distanceKm), "km", "距离", OrIcons.Distance, fill = TileFill.ROAD), Stat(hm(r.movingS), "", "时长", OrIcons.Timer, fill = TileFill.STRONG), third, fourth)
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.tileRadius)).clickable(onClick = onOpen), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        TileGrid(tiles)
        val bar = r.hrZonesS?.let { Triple(it, "心率区间分布 Z1–Z5", OrIcons.Heart) } ?: r.powerZonesS?.let { Triple(it, "功率区间分布 Z1–Z7", OrIcons.Power) }
        bar?.let { (z, label, icon) ->
            ZoneBar(z, Modifier.padding(top = 2.dp))
            MetaItem(icon, label)
        }
    }
}

/** 时间最多的区间当作「这次的区间」，只用于给均值格上色 */
private fun zoneOf(seconds: List<Int>?): Int = seconds?.withIndex()?.maxByOrNull { it.value }?.index?.plus(1) ?: 0

private fun liveIcon(name: String): ImageVector = when (name) { "速度" -> OrIcons.Speed; "距离" -> OrIcons.Distance; "心率" -> OrIcons.Heart; "功率" -> OrIcons.Power; else -> OrIcons.Timer }

/** 骑行中面板：状态徽章一行、四个大读数、拇指区的大号结束按钮 */
@Composable
private fun RidePanel(plan: RoutePlan, link: LinkClient.State) {
    val up = link.session == Session.State.READY
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        when (plan.state) {
            State.REROUTING -> Banner("已偏离路线，正在重算", BannerKind.ROAD)
            State.REROUTE_FAILED -> Banner("重算失败，先沿原路线返回", BannerKind.ERROR) { BannerAction("重试", or.onErr) { PlanHub.send(Event.Retry) } }
            else -> Unit
        }
        if (!up) Banner(if (link.settings != null) "码表已断开，正在重连" else "没有连接码表：导航只在手机上", if (link.settings != null) BannerKind.ERROR else BannerKind.INFO)
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            StatusBadge("导航中", Tone.ROAD, icon = OrIcons.Navigation)
            MetaItem(OrIcons.Flag, "10.7 km", or.ink)
            Spacer(Modifier.weight(1f))
            StatusBadge("1:12:08", Tone.ERROR, icon = OrIcons.Record)
        }
        TileGrid(DemoData.live.map { Stat(it.value, it.unit, it.name, liveIcon(it.name), it.zone, glow = true, stale = !up) }, size = TileSize.L, minHeight = 104.dp)
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                DemoTag()
                if (LinkHub.demoAvailable && plan.state == State.NAVIGATING) Chip("演示偏航", OrIcons.Code) { PlanHub.send(Event.OffRoute) }
            }
            BigAction(OrIcons.Stop, "结束导航", { PlanHub.send(Event.End) }, kind = ButtonKind.STRONG)
        }
    }
}

/** 「路线」标签：规划路线（docs/design/app.md F2），状态全部来自 RoutePlan */
@Composable
fun RouteScreen(nav: Nav) {
    StatusBarIcons(darkIcons = !or.dark)
    val plan by PlanHub.plan.collectAsStateWithLifecycle()
    Box(Modifier.fillMaxSize()) {
        MapCanvas(Modifier.fillMaxWidth().fillMaxHeight(.46f), route = plan.route?.points ?: DemoData.routePoints(plan.stops.size).takeIf { plan.state == State.ROUTING },
            pending = plan.state == State.ROUTING, stale = plan.state == State.STALE)
        Surface(Modifier.align(Alignment.BottomCenter).fillMaxWidth().fillMaxHeight(.6f), shape = RoundedCornerShape(topStart = or.radius + 12.dp, topEnd = or.radius + 12.dp),
            color = or.bg, shadowElevation = 12.dp) {
            Column(Modifier.verticalScroll(rememberScrollState()).padding(Dims.page), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                if (BuildConfig.FLAVOR == "full") SegmentedChoice(listOf(Choice(RoutePlan.Provider.AMAP, "高德", OrIcons.Cloud), Choice(RoutePlan.Provider.OSM, "OSM 离线", OrIcons.OfflineMap)),
                    plan.provider, enabled = !plan.navigating) { PlanHub.send(Event.SetProvider(it)) }
                Stops(nav, plan)
                PlanState(nav, plan)
            }
        }
    }
}

/** 起点、途经点、终点：左侧一列标记用竖线连起来（时间线），途经点可删 */
@Composable
private fun Stops(nav: Nav, plan: RoutePlan) {
    if (!plan.hasDestination) { SearchField("选择终点") { nav.open(Page.PlaceSearch) }; return }
    Column {
        plan.stops.forEachIndexed { i, s ->
            val first = i == 0
            val last = i == plan.stops.size - 1
            Row(Modifier.fillMaxWidth().height(IntrinsicSize.Min).heightIn(min = Dims.touch).clip(RoundedCornerShape(or.radius))
                .then(if (last && !plan.navigating) Modifier.clickable { nav.open(Page.PlaceSearch) } else Modifier), verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.width(32.dp).fillMaxHeight(), Alignment.Center) {
                    // 竖线：第一行只画下半段，最后一行只画上半段
                    Column(Modifier.fillMaxHeight().width(2.dp)) {
                        Box(Modifier.weight(1f).fillMaxWidth().background(if (first) or.bg else or.line))
                        Box(Modifier.weight(1f).fillMaxWidth().background(if (last) or.bg else or.line))
                    }
                    when {
                        first -> Box(Modifier.size(16.dp).clip(CircleShape).background(or.bg), Alignment.Center) { Icon(OrIcons.Origin, null, Modifier.size(16.dp), tint = or.blue) }
                        last -> Box(Modifier.size(20.dp).clip(CircleShape).background(or.bg), Alignment.Center) { Icon(OrIcons.Flag, null, Modifier.size(18.dp), tint = or.ink) }
                        else -> Box(Modifier.size(12.dp).clip(CircleShape).background(or.bg).border(2.dp, or.ink2, CircleShape))
                    }
                }
                Column(Modifier.weight(1f).padding(start = 6.dp)) {
                    Text(s.name, color = or.ink, style = MaterialTheme.typography.bodyLarge, fontWeight = if (last) FontWeight.Bold else FontWeight.Normal)
                    if (!first && !last) Text("途经点", fontSize = 12.sp, color = or.ink2)
                }
                if (!last && !first && !plan.navigating) IconAction(OrIcons.Close, "删除途经点", { PlanHub.send(Event.RemoveWaypoint(i)) }, kind = ButtonKind.OUTLINE)
            }
        }
        if (!plan.navigating && plan.stops.size < 3) Box(Modifier.padding(start = 32.dp, top = 6.dp)) {
            Chip("添加途经点", OrIcons.AddWaypoint) { PlanHub.send(Event.AddWaypoint(DemoData.waypoint)) }
        }
    }
}

private fun failureText(f: RoutePlan.Failure?) = when (f) {
    RoutePlan.Failure.NO_NETWORK -> "没有网络：高德算路要联网，OSM 离线不用"
    RoutePlan.Failure.NO_OFFLINE_MAP -> "这一带的 OSM 离线地图还没下载"
    RoutePlan.Failure.TOO_FAR -> "起终点太远，加几个途经点分段"
    RoutePlan.Failure.NO_ROUTE -> "两点之间没有可骑的路"
    null -> "算路失败"
}

@Composable
private fun PlanState(nav: Nav, plan: RoutePlan) {
    val r = plan.route
    fun summary(stale: Boolean = false) = r?.let {
        listOf(Stat("%.1f".format(it.distanceM / 1000.0), "km", "距离", OrIcons.Distance, stale = stale), Stat("${it.ascentM}", "m", "爬升", OrIcons.Ascent, stale = stale),
            Stat(hm(it.durationS), "", "预计用时", OrIcons.Schedule, stale = stale))
    }
    when (plan.state) {
        State.EMPTY -> if (plan.hasDestination) {
            ActionButton("算路", { PlanHub.send(Event.Retry) }, Modifier.fillMaxWidth(), icon = OrIcons.Route, large = true)
        } else SectionCard("我的路书") {
            DemoData.savedRoutes.forEach { (n, d) -> ListRow(n, icon = OrIcons.Bookmark, subtitle = d, onClick = {}) }
            ListRow("导入 GPX", icon = OrIcons.Import, onClick = {})
            ListRow("离线地图", icon = OrIcons.OfflineMap, onClick = { nav.open(Page.OfflineMaps) }) { StatusBadge("OSM", Tone.NEUTRAL, dot = false) }
        }
        State.ROUTING -> Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                BusyLine("正在算路 · ${if (plan.provider == RoutePlan.Provider.AMAP) "高德" else "OSM 离线"}", Modifier.weight(1f))
                ActionButton("取消", { PlanHub.send(Event.Cancel) }, kind = ButtonKind.OUTLINE)
            }
            // 骨架：摘要三格先占位
            TileGrid(listOf(Stat("--", "km", "距离", OrIcons.Distance, stale = true), Stat("--", "m", "爬升", OrIcons.Ascent, stale = true), Stat("--", "", "预计用时", OrIcons.Schedule, stale = true)), columns = 3, size = TileSize.S)
        }
        State.READY -> Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
            TileGrid(summary()!!, columns = 3, size = TileSize.S)
            MetricChart("海拔", OrIcons.Ascent, or.ink2, DemoData.routeElevation, "m", area = true, showAvg = false, xLabels = listOf("0", "16", "32 km"), height = 64.dp)
            ActionButton("开始导航", { PlanHub.send(Event.Start); nav.go(Tab.RIDE) }, Modifier.fillMaxWidth(), icon = OrIcons.Navigation, kind = ButtonKind.ROAD, large = true)
            Note("路线和转向会发到码表，偏离路线后手机自动重算")
        }
        State.FAILED -> Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Banner(failureText(plan.failure), BannerKind.ERROR)
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                ActionButton("重试", { PlanHub.send(Event.Retry) }, icon = OrIcons.Refresh)
                if (plan.failure == RoutePlan.Failure.NO_OFFLINE_MAP) ActionButton("下载离线地图", { nav.open(Page.OfflineMaps) }, icon = OrIcons.Download, kind = ButtonKind.OUTLINE)
            }
        }
        State.STALE -> Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Banner("起点变了，路线已过期", BannerKind.WARN)
            summary(stale = true)?.let { TileGrid(it, columns = 3, size = TileSize.S) }
            ActionButton("重新算路", { PlanHub.send(Event.Retry) }, Modifier.fillMaxWidth(), icon = OrIcons.Refresh, large = true)
        }
        State.NAVIGATING, State.REROUTING, State.REROUTE_FAILED -> Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                StatusBadge("导航中", Tone.ROAD, icon = OrIcons.Navigation)
                if (plan.state == State.REROUTING) StatusBadge("正在重算", Tone.ROAD, icon = OrIcons.Sync)
                if (plan.state == State.REROUTE_FAILED) StatusBadge("重算失败", Tone.ERROR, icon = OrIcons.Error)
            }
            summary()?.let { TileGrid(it, columns = 3, size = TileSize.S) }
            Note("导航中不能改终点和途经点，导航面板在「骑行」页", icon = OrIcons.Lock)
            ActionButton("结束导航", { PlanHub.send(Event.End) }, Modifier.fillMaxWidth(), icon = OrIcons.Stop, kind = ButtonKind.OUTLINE, large = true)
        }
    }
}

/** 选终点（演示：固定几个地点；接入后是高德 POI 搜索或 OSM 地名） */
@Composable
fun PlaceSearchScreen(nav: Nav) {
    SubPage("去哪儿", nav::back) {
        SearchField("搜索地点", null)
        SectionCard("最近") {
            DemoData.places.forEach { p ->
                ListRow(p.name, icon = OrIcons.Schedule, subtitle = "广东省深圳市", onClick = { PlanHub.send(Event.SetDestination(p)); nav.go(Tab.ROUTES) })
            }
        }
        DemoTag()
    }
}

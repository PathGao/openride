package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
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
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Color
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
import io.github.pathgao.openride.hub.PlanHub
import io.github.pathgao.openride.hub.PhoneRideHub
import io.github.pathgao.openride.hub.RidesHub

private val NearBlack = Color(0xFF141414)

/** 首页（方向 1「路线优先」）：地图在底层，顶部码表状态，底部卡在「没在骑」和「骑行中」之间切换 */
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
                Surface(onClick = { nav.open(Page.AppSettings) }, shape = RoundedCornerShape(24.dp), color = or.bg, shadowElevation = 3.dp, modifier = Modifier.size(48.dp)) {
                    Box(contentAlignment = Alignment.Center) { Icon(OrIcons.Gear, "设置", Modifier.size(22.dp), tint = or.ink) }
                }
            }
            if (plan.navigating) TurnBanner()
        }
        Sheet(Modifier.align(Alignment.BottomCenter), if (plan.navigating) .54f else .62f) {
            if (plan.navigating) RidePanel(plan, link) else IdlePanel(nav, plan, sync, link)
        }
    }
}

@Composable
fun DevicePill(link: LinkClient.State, onClick: () -> Unit) {
    val (dot, text) = when (link.session) {
        Session.State.READY -> or.blue to "openride 码表 · ${link.status?.batteryPercent?.takeIf { it > 0 } ?: 82}%"
        Session.State.SECURING, Session.State.SUBSCRIBING, Session.State.HELLO_SENT -> or.ink2 to "正在连接码表…"
        Session.State.NEED_PAIRING -> or.err to "需要重新配对"
        Session.State.OTA_ONLY -> or.warn to "码表需要升级固件"
        Session.State.DISCONNECTED -> if (link.settings != null) or.err to "码表已断开" else or.ink2 to "添加码表"
    }
    Surface(onClick = onClick, shape = RoundedCornerShape(24.dp), color = or.bg, shadowElevation = 3.dp) {
        Row(Modifier.heightIn(min = 48.dp).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Dot(dot); Text(text, color = or.ink, style = MaterialTheme.typography.bodyMedium)
        }
    }
}

/** 下一转向（演示数据）。白天黑底（C 的黑色页眉），夜间深色块；箭头橙色 */
@Composable
private fun TurnBanner() {
    Row(Modifier.fillMaxWidth().shadow(4.dp, RoundedCornerShape(or.radius)).clip(RoundedCornerShape(or.radius)).background(if (or.dark) or.block else NearBlack)
        .padding(horizontal = 16.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
        Icon(OrIcons.TurnRight, "右转", Modifier.size(40.dp), tint = or.road)
        Text("320", Modifier.padding(start = 10.dp), style = Numeric, fontSize = 40.sp, color = Color.White)
        Text(" m", Modifier.padding(top = 14.dp), fontSize = 14.sp, color = Color(0xFFB4B9C0))
        Box(Modifier.weight(1f))
        Text("右转 科苑路", fontSize = 17.sp, color = Color.White, fontWeight = FontWeight.Medium)
    }
}

@Composable
private fun Sheet(modifier: Modifier, height: Float, content: @Composable ColumnScope.() -> Unit) {
    Surface(modifier.fillMaxWidth().fillMaxHeight(height), shape = RoundedCornerShape(topStart = or.radius + 12.dp, topEnd = or.radius + 12.dp), color = or.bg, shadowElevation = 12.dp) {
        Column(Modifier.verticalScroll(rememberScrollState()).padding(horizontal = 16.dp).padding(bottom = 16.dp)) {
            Box(Modifier.fillMaxWidth().padding(vertical = 10.dp), Alignment.Center) { Box(Modifier.size(36.dp, 4.dp).background(or.line, RoundedCornerShape(2.dp))) }
            content()
        }
    }
}

@Composable
private fun IdlePanel(nav: Nav, plan: RoutePlan, sync: RidesHub.Sync, link: LinkClient.State) {
    val phone by PhoneRideHub.ride.collectAsStateWithLifecycle()
    Column(verticalArrangement = Arrangement.spacedBy(16.dp)) {
        if (phone.active) Banner("手机正在记录骑行", BannerKind.INFO, Modifier.clickable { nav.open(Page.PhoneRide) }) { Text("打开", color = or.ink, fontWeight = FontWeight.Bold) }
        Row(Modifier.fillMaxWidth().height(52.dp).clip(RoundedCornerShape(or.radius)).background(or.block).clickable { nav.open(Page.PlaceSearch) }.padding(horizontal = 14.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Icon(OrIcons.Search, null, Modifier.size(20.dp), tint = or.ink2)
            Text("去哪儿？", Modifier.padding(start = 10.dp), color = or.ink2, style = MaterialTheme.typography.bodyLarge)
        }
        if (plan.route != null && plan.hasDestination && plan.state in setOf(State.READY, State.STALE)) {
            Banner("去 ${plan.stops.last().name} 的路线已规划好", BannerKind.ROAD, Modifier.clickable { nav.go(Tab.ROUTES) }) {
                Text("查看", fontWeight = FontWeight.Bold, color = NearBlack)
            }
        } else Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            DemoData.places.take(3).forEach { p ->
                Text(p.name, Modifier.clip(RoundedCornerShape(20.dp)).border(1.dp, or.line, RoundedCornerShape(20.dp))
                    .clickable { PlanHub.send(Event.SetDestination(p)); nav.go(Tab.ROUTES) }.padding(horizontal = 14.dp, vertical = 10.dp),
                    color = or.ink, style = MaterialTheme.typography.bodyMedium)
            }
        }
        LastRideCard(sync, DemoData.rides.first().takeIf { sync != RidesHub.Sync.NEVER },
            onOpen = { nav.open(Page.RideDetail(DemoData.rides.first().id)) }, onConnect = { nav.go(Tab.DEVICE) }, onRetry = { RidesHub.sync.value = RidesHub.Sync.DONE })
        Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).clickable { nav.open(Page.Coach) }.padding(vertical = 4.dp)) {
            Text("AI 教练 · 今天", fontSize = 13.sp, color = or.ink2)
            Text("状态 +6，适合 1.5 小时 Z2 有氧", color = or.ink, style = MaterialTheme.typography.bodyLarge)
        }
        if (link.session != Session.State.READY && !phone.active) Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).clickable { nav.open(Page.PhoneRide) }
            .heightIn(min = 52.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("没带码表？用手机骑", color = or.ink, style = MaterialTheme.typography.bodyLarge)
                Text("手机 GPS 加蓝牙传感器，记录进同一份骑行记录", fontSize = 13.sp, color = or.ink2)
            }
            Icon(OrIcons.Chevron, null, Modifier.size(18.dp), tint = or.ink2)
        }
    }
}

@Composable
private fun RidePanel(plan: RoutePlan, link: LinkClient.State) {
    val up = link.session == Session.State.READY
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        when (plan.state) {
            State.REROUTING -> Banner("已偏离路线，正在重算", BannerKind.ROAD)
            State.REROUTE_FAILED -> Banner("重算失败，先沿原路线返回", BannerKind.ERROR) {
                Text("重试", Modifier.clickable { PlanHub.send(Event.Retry) }.padding(8.dp), color = Color.White, fontWeight = FontWeight.Bold)
            }
            else -> Unit
        }
        if (!up) Banner(if (link.settings != null) "码表已断开，正在重连。数据停在断开前" else "没有连接码表：导航只在手机上", if (link.settings != null) BannerKind.ERROR else BannerKind.INFO)
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("导航中", color = or.roadText, fontWeight = FontWeight.Bold)
            Text("  距终点 10.7 km", color = or.ink2, style = MaterialTheme.typography.bodyMedium)
            Box(Modifier.weight(1f))
            Text("记录中 1:12:08", color = or.ink2, style = MaterialTheme.typography.bodyMedium)
        }
        Column(verticalArrangement = Arrangement.spacedBy(if (or.dark) 8.dp else 2.dp)) {
            DemoData.live.chunked(2).forEach { row ->
                Row(horizontalArrangement = Arrangement.spacedBy(if (or.dark) 8.dp else 2.dp)) {
                    row.forEach { LiveCell(it.name, it.unit, it.value, it.zone, Modifier.weight(1f), stale = !up) }
                }
            }
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            DemoTag()
            Box(Modifier.weight(1f))
            if (LinkHub.demoAvailable && plan.state == State.NAVIGATING) TextButton(onClick = { PlanHub.send(Event.OffRoute) }) { Text("演示偏航", color = or.ink2) }
            OutlinedButton(onClick = { PlanHub.send(Event.End) }, modifier = Modifier.heightIn(min = 48.dp)) { Text("结束导航", color = or.ink) }
        }
    }
}

/** 「路线」标签：规划路线（docs/design/app.md F2），状态全部来自 RoutePlan */
@Composable
fun RouteScreen(nav: Nav) {
    StatusBarIcons(darkIcons = !or.dark)
    val plan by PlanHub.plan.collectAsStateWithLifecycle()
    Box(Modifier.fillMaxSize()) {
        MapCanvas(Modifier.fillMaxWidth().fillMaxHeight(.5f), route = plan.route?.points ?: DemoData.routePoints(plan.stops.size).takeIf { plan.state == State.ROUTING },
            pending = plan.state == State.ROUTING, stale = plan.state == State.STALE)
        Surface(Modifier.align(Alignment.BottomCenter).fillMaxWidth().fillMaxHeight(.56f), shape = RoundedCornerShape(topStart = or.radius + 12.dp, topEnd = or.radius + 12.dp),
            color = or.bg, shadowElevation = 12.dp) {
            Column(Modifier.verticalScroll(rememberScrollState()).padding(16.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                if (BuildConfig.FLAVOR == "full") ProviderSwitch(plan)
                Stops(nav, plan)
                PlanState(nav, plan)
            }
        }
    }
}

@Composable
private fun ProviderSwitch(plan: RoutePlan) {
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).background(or.block).padding(3.dp)) {
        listOf(RoutePlan.Provider.AMAP to "高德", RoutePlan.Provider.OSM to "OSM 离线").forEach { (p, label) ->
            val on = plan.provider == p
            Box(Modifier.weight(1f).height(42.dp).clip(RoundedCornerShape(or.radius - 2.dp)).background(if (on) or.bg else or.block)
                .clickable(enabled = !on && !plan.navigating) { PlanHub.send(Event.SetProvider(p)) }, Alignment.Center) {
                Text(label, color = if (on) or.ink else or.ink2, fontWeight = if (on) FontWeight.Bold else FontWeight.Normal)
            }
        }
    }
}

@Composable
private fun Stops(nav: Nav, plan: RoutePlan) {
    Column {
        plan.stops.forEachIndexed { i, s ->
            val last = i == plan.stops.size - 1 && plan.hasDestination
            Row(Modifier.fillMaxWidth().heightIn(min = 48.dp).then(if (last && !plan.navigating) Modifier.clickable { nav.open(Page.PlaceSearch) } else Modifier),
                verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.width(28.dp), Alignment.CenterStart) {
                    when {
                        i == 0 -> Dot(or.blue, 12.dp)
                        last -> Box(Modifier.size(12.dp).background(or.ink))
                        else -> Box(Modifier.size(12.dp).border(2.dp, or.ink2, RoundedCornerShape(6.dp)))
                    }
                }
                Text(if (i == 0) s.name else if (last) s.name else "途经 ${s.name}", Modifier.weight(1f), color = if (last || i == 0) or.ink else or.ink2,
                    style = MaterialTheme.typography.bodyLarge)
                if (!last && i > 0 && !plan.navigating) IconButton(onClick = { PlanHub.send(Event.RemoveWaypoint(i)) }) { Icon(OrIcons.Close, "删除途经点", Modifier.size(18.dp), tint = or.ink2) }
            }
        }
        if (!plan.hasDestination) Row(Modifier.fillMaxWidth().height(52.dp).clip(RoundedCornerShape(or.radius)).background(or.block).clickable { nav.open(Page.PlaceSearch) }.padding(horizontal = 14.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Icon(OrIcons.Search, null, Modifier.size(20.dp), tint = or.ink2); Text("选择终点", Modifier.padding(start = 10.dp), color = or.ink2)
        } else if (!plan.navigating && plan.stops.size < 3) TextButton(onClick = { PlanHub.send(Event.AddWaypoint(DemoData.waypoint)) }) {
            Icon(OrIcons.Plus, null, Modifier.size(18.dp), tint = or.ink); Text(" 添加途经点", color = or.ink)
        }
    }
}

private fun failureText(f: RoutePlan.Failure?) = when (f) {
    RoutePlan.Failure.NO_NETWORK -> "算路失败：没有网络。高德算路要联网，OSM 离线地图不用"
    RoutePlan.Failure.NO_OFFLINE_MAP -> "算路失败：这一带的 OSM 离线地图还没下载"
    RoutePlan.Failure.TOO_FAR -> "算路失败：起终点太远，加几个途经点分段"
    RoutePlan.Failure.NO_ROUTE -> "算路失败：两点之间没有可骑的路"
    null -> "算路失败"
}

@Composable
private fun PlanState(nav: Nav, plan: RoutePlan) {
    val r = plan.route
    val summary = r?.let { listOf(Triple("%.1f".format(it.distanceM / 1000.0), "km", "距离"), Triple("${it.ascentM}", "m", "爬升"), Triple(hm(it.durationS), "", "预计用时")) }
    when (plan.state) {
        State.EMPTY -> if (plan.hasDestination) {
            Button(onClick = { PlanHub.send(Event.Retry) }, Modifier.fillMaxWidth().height(52.dp), colors = strongButtonColors()) { Text("算路") }
        } else Column {
            Text("我的路书", fontSize = 13.sp, color = or.ink2)
            DemoData.savedRoutes.forEach { (n, d) -> NavRow(n, sub = d, onClick = {}) }
            NavRow("导入 GPX", onClick = {})
            NavRow("离线地图", value = "OSM", onClick = { nav.open(Page.OfflineMaps) })
        }
        State.ROUTING -> Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            LinearProgressIndicator(Modifier.fillMaxWidth(), color = or.ink, trackColor = or.block)
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("正在算路（${if (plan.provider == RoutePlan.Provider.AMAP) "高德" else "OSM 离线"}）", Modifier.weight(1f), color = or.ink2)
                TextButton(onClick = { PlanHub.send(Event.Cancel) }) { Text("取消", color = or.ink) }
            }
        }
        State.READY -> Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Stats(summary!!)
            Profile(Modifier.fillMaxWidth().height(48.dp))
            Button(onClick = { PlanHub.send(Event.Start); nav.go(Tab.RIDE) }, Modifier.fillMaxWidth().height(56.dp), colors = roadButtonColors()) {
                Text("开始导航", style = MaterialTheme.typography.titleMedium)
            }
            Hint("路线和转向会发到码表。偏离路线后手机自动重算，码表不用操作")
        }
        State.FAILED -> Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Banner(failureText(plan.failure), BannerKind.ERROR)
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = { PlanHub.send(Event.Retry) }, colors = strongButtonColors(), modifier = Modifier.heightIn(min = 48.dp)) { Text("重试") }
                if (plan.failure == RoutePlan.Failure.NO_OFFLINE_MAP) OutlinedButton(onClick = { nav.open(Page.OfflineMaps) }, Modifier.heightIn(min = 48.dp)) { Text("下载离线地图", color = or.ink) }
            }
        }
        State.STALE -> Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Banner("起点变了，路线已过期", BannerKind.WARN)
            summary?.let { Stats(it) }
            Button(onClick = { PlanHub.send(Event.Retry) }, Modifier.fillMaxWidth().height(52.dp), colors = strongButtonColors()) { Text("重新算路") }
        }
        State.NAVIGATING, State.REROUTING, State.REROUTE_FAILED -> Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Text(if (plan.state == State.NAVIGATING) "导航中" else if (plan.state == State.REROUTING) "导航中 · 正在重算" else "导航中 · 重算失败",
                color = or.roadText, fontWeight = FontWeight.Bold)
            summary?.let { Stats(it) }
            Hint("导航中不能改终点和途经点。导航面板在「骑行」页")
            OutlinedButton(onClick = { PlanHub.send(Event.End) }, Modifier.fillMaxWidth().height(52.dp)) { Text("结束导航", color = or.ink) }
        }
    }
}

/** 海拔剖面（演示形状） */
@Composable
fun Profile(modifier: Modifier) {
    val fill = or.line; val stroke = or.ink2
    androidx.compose.foundation.Canvas(modifier) {
        val ys = listOf(0f, 8f, 14f, 10f, 22f, 30f, 26f, 34f, 40f, 36f, 28f, 24f, 30f, 38f, 44f, 40f, 32f, 20f, 16f, 12f)
        val path = androidx.compose.ui.graphics.Path()
        ys.forEachIndexed { i, y -> val x = i * size.width / (ys.size - 1); val yy = size.height - y / 46f * size.height; if (i == 0) path.moveTo(x, yy) else path.lineTo(x, yy) }
        val area = androidx.compose.ui.graphics.Path().apply { addPath(path); lineTo(size.width, size.height); lineTo(0f, size.height); close() }
        drawPath(area, fill)
        drawPath(path, stroke, style = androidx.compose.ui.graphics.drawscope.Stroke(1.5.dp.toPx()))
    }
}

/** 选终点（演示：固定几个地点；接入后是高德 POI 搜索或 OSM 地名） */
@Composable
fun PlaceSearchScreen(nav: Nav) {
    SubPage("去哪儿", nav::back) {
        Row(Modifier.fillMaxWidth().height(52.dp).clip(RoundedCornerShape(or.radius)).background(or.block).padding(horizontal = 14.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(OrIcons.Search, null, Modifier.size(20.dp), tint = or.ink2); Text("搜索地点", Modifier.padding(start = 10.dp), color = or.ink2)
        }
        Column {
            Text("最近", fontSize = 13.sp, color = or.ink2)
            DemoData.places.forEach { p ->
                NavRow(p.name, sub = "广东省深圳市", onClick = { PlanHub.send(Event.SetDestination(p)); nav.go(Tab.ROUTES) })
            }
        }
        DemoTag()
    }
}

package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.ride.PhoneRide
import io.github.pathgao.openride.core.ride.PhoneRide.Event
import io.github.pathgao.openride.core.ride.PhoneRide.Gps
import io.github.pathgao.openride.core.ride.PhoneRide.State
import io.github.pathgao.openride.hub.PhoneRideHub
import io.github.pathgao.openride.hub.PlanHub
import io.github.pathgao.openride.ui.components.ActionButton
import io.github.pathgao.openride.ui.components.ActionDock
import io.github.pathgao.openride.ui.components.Banner
import io.github.pathgao.openride.ui.components.BannerAction
import io.github.pathgao.openride.ui.components.BannerKind
import io.github.pathgao.openride.ui.components.BigAction
import io.github.pathgao.openride.ui.components.ButtonKind
import io.github.pathgao.openride.ui.components.EmptyState
import io.github.pathgao.openride.ui.components.ListRow
import io.github.pathgao.openride.ui.components.Note
import io.github.pathgao.openride.ui.components.ProgressRing
import io.github.pathgao.openride.ui.components.SectionCard
import io.github.pathgao.openride.ui.components.Stat
import io.github.pathgao.openride.ui.components.StatTile
import io.github.pathgao.openride.ui.components.StatusBadge
import io.github.pathgao.openride.ui.components.TileGrid
import io.github.pathgao.openride.ui.components.TileSize
import io.github.pathgao.openride.ui.components.Tone

/**
 * 手机码表模式（docs/design/app.md F9）：没有码表时用手机记录。数据页版式和码表一样（白天 C、夜间 B），左右切页。
 * 状态全部来自 PhoneRide；定位、传感器、保存现在是演示驱动（ANDROID 第 19 节列了真实现）。
 */
@Composable
fun PhoneRideScreen(nav: Nav) {
    val r by PhoneRideHub.ride.collectAsStateWithLifecycle()
    if (r.state == State.IDLE) Setup(nav, r) else Riding(nav, r)
}

@Composable
private fun Setup(nav: Nav, r: PhoneRide) {
    val plan by PlanHub.plan.collectAsStateWithLifecycle()
    SubPage("用手机骑", nav::back) {
        Note("手机临时当码表：用手机定位，直连蓝牙传感器，记录进同一份骑行记录", icon = OrIcons.Phone)
        SectionCard("传感器 · 手机直连蓝牙") {
            ListRow("心率带", icon = OrIcons.Heart, subtitle = "HRM-Pro", chevron = false, onClick = {}) { StatusBadge("已连接", Tone.OK, icon = OrIcons.Bluetooth) }
            ListRow("功率计", icon = OrIcons.Power, chevron = false, onClick = {}) { StatusBadge("未连接", Tone.NEUTRAL) }
            ListRow("速度踏频", icon = OrIcons.Cadence, chevron = false, onClick = {}) { StatusBadge("未连接", Tone.NEUTRAL) }
            Note("手机一般没有 ANT+，只有 ANT+ 的传感器要等码表连上后用码表")
        }
        SectionCard("耗电") {
            ListRow("省电模式", icon = OrIcons.Battery, subtitle = "定位 3 秒一次、不常亮、不画地图，约省 30%") {
                Switch(r.powerSave, { PhoneRideHub.send(Event.PowerSave(it)) })
            }
            Note("锁屏照常记录。国产系统要在电池设置里允许后台运行")
        }
        if (plan.navigating) Banner("会接着当前的导航：转向用手机语音播报", BannerKind.ROAD)
        ActionButton("开始记录", { PhoneRideHub.send(Event.Start) }, Modifier.fillMaxWidth(), icon = OrIcons.Play, large = true)
    }
}

@Composable
private fun Riding(nav: Nav, r: PhoneRide) {
    val elapsed by PhoneRideHub.elapsed.collectAsStateWithLifecycle()
    var ending by remember { mutableStateOf(false) }
    val view = LocalView.current
    // 记录中且没开省电时保持亮屏（像码表一样随时能看）
    DisposableEffect(r.state, r.powerSave) {
        view.keepScreenOn = r.state == State.RECORDING && !r.powerSave
        onDispose { view.keepScreenOn = false }
    }
    Column(Modifier.fillMaxSize().background(or.bg)) {
        StatusBar(r, elapsed, onBack = nav::back)
        Column(Modifier.padding(horizontal = 12.dp).padding(top = 8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            if (r.recovered) Banner("App 被系统关掉过，已从上次保存的位置接着记录", BannerKind.INFO) { BannerAction("知道了", or.ink) { PhoneRideHub.send(Event.DismissRecovered) } }
            if (r.devicePrompt == PhoneRide.DevicePrompt.OFFER) Banner("码表连上了。切回码表记录？手机这段会单独保存", BannerKind.INFO) {
                Row {
                    BannerAction("不再提示", or.ink2) { PhoneRideHub.send(Event.DismissDevicePrompt) }
                    BannerAction("切回码表", or.ink) { PhoneRideHub.send(Event.Stop) }
                }
            }
            if (r.active && r.state != State.ACQUIRING && r.gps == Gps.NONE) Banner("没有 GPS 信号：距离和速度暂停累计，到开阔处自动恢复", BannerKind.WARN)
            if (r.lostSensors.isNotEmpty()) Banner("${r.lostSensors.joinToString("、")}断开了，正在重连", BannerKind.ERROR)
            if (r.batteryLow) Banner("手机电量低于 ${PhoneRide.LOW_BATTERY}%", BannerKind.WARN) {
                if (!r.powerSave) BannerAction("开省电模式", or.onWarn) { PhoneRideHub.send(Event.PowerSave(true)) }
            }
        }
        Box(Modifier.weight(1f)) {
            when (r.state) {
                State.ACQUIRING -> Center { EmptyState("正在定位…", body = "到开阔处等几秒。也可以先开始，定位到了再算距离", art = { ProgressRing(null, size = 80.dp, stroke = 5.dp) { Icon(OrIcons.Location, null, Modifier.size(32.dp), tint = or.ink) } }) }
                State.SAVING -> Center { EmptyState("正在保存", body = "存成和码表一样的 FIT 和 CSV", art = { ProgressRing(null, size = 80.dp, stroke = 5.dp) }) }
                State.SAVED -> Center {
                    EmptyState("已保存", icon = OrIcons.Ok, iconTint = or.ok, body = "来源：手机。在「记录」里能看到")
                    TileGrid(listOf(Stat(hms(elapsed), "", "骑行时间", OrIcons.Timer), Stat("12.4", "km", "距离", OrIcons.Distance)), Modifier.padding(horizontal = 16.dp))
                }
                State.SAVE_FAILED -> Center { EmptyState("没有保存成功", icon = OrIcons.Error, iconTint = or.err, body = "手机空间可能不够。记录还在，不会丢") }
                else -> Pages(r, elapsed)
            }
        }
        Controls(r, onEnd = { ending = true }, onDone = { PhoneRideHub.send(Event.Done); nav.back(); nav.go(Tab.HISTORY) })
    }
    if (ending) AlertDialog(onDismissRequest = { ending = false }, title = { Text("结束这次骑行？") }, text = { Text("结束后直接保存，可以在「记录」里删除。") },
        confirmButton = { TextButton(onClick = { ending = false; PhoneRideHub.send(Event.Stop) }) { Text("结束并保存", color = or.ink, fontWeight = FontWeight.Bold) } },
        dismissButton = { TextButton(onClick = { ending = false }) { Text("继续骑", color = or.ink) } })
}

@Composable
private fun Center(content: @Composable () -> Unit) {
    Column(Modifier.fillMaxSize().padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp, Alignment.CenterVertically)) { content() }
}

/** 顶部状态条：白天是 C 的黑色页眉，夜间深色。记录状态和 GPS 都是徽章 */
@Composable
private fun StatusBar(r: PhoneRide, elapsed: Int, onBack: () -> Unit) {
    StatusBarIcons(darkIcons = false)
    Row(Modifier.fillMaxWidth().background(or.header).statusBarsPadding().height(56.dp).padding(end = 12.dp), verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        IconButton(onClick = onBack) { Icon(OrIcons.Back, "返回", tint = or.onHeader) }
        when (r.state) {
            State.RECORDING -> StatusBadge("REC", Tone.ERROR, icon = OrIcons.Record)
            State.PAUSED -> StatusBadge("已暂停", Tone.NEUTRAL, icon = OrIcons.Pause)
            State.ACQUIRING -> StatusBadge("定位中", Tone.INFO, icon = OrIcons.Location)
            else -> Unit
        }
        Text(hms(elapsed), Modifier.weight(1f), style = Numeric, fontSize = 22.sp, color = or.onHeader)
        when (r.gps) {
            Gps.OK -> StatusBadge("GPS", Tone.OK, icon = OrIcons.Location)
            Gps.WEAK -> StatusBadge("GPS 弱", Tone.WARN, icon = OrIcons.Location)
            Gps.NONE -> StatusBadge("无 GPS", Tone.ERROR, icon = OrIcons.Location)
        }
        Icon(OrIcons.Phone, "手机记录", Modifier.size(20.dp), tint = or.onHeader2)
    }
}

/** 数据页：和码表一样的格子（白天整格区间色、夜间深色块橙色读数），左右切页；最后一页是地图 */
@Composable
private fun Pages(r: PhoneRide, elapsed: Int) {
    val plan by PlanHub.plan.collectAsStateWithLifecycle()
    val pages = if (r.powerSave) 2 else 3
    val pager = rememberPagerState { pages }
    val hrLost = "心率带" in r.lostSensors
    val noGps = r.gps == Gps.NONE
    val speed = Stat(if (noGps) "--" else "27.6", "km/h", "速度", OrIcons.Speed, glow = true, stale = noGps)
    val dist = Stat("12.4", "km", "距离", OrIcons.Distance, glow = true)
    val time = Stat(hms(elapsed), "", "骑行时间", OrIcons.Timer, glow = true)
    val hr = Stat(if (hrLost) "--" else "146", "bpm", "心率", OrIcons.Heart, zone = if (hrLost) 0 else 4, glow = true, stale = hrLost)
    Column(Modifier.fillMaxSize().padding(12.dp)) {
        HorizontalPager(pager, Modifier.weight(1f), pageSpacing = 12.dp) { i ->
            when (i) {
                0 -> Column(verticalArrangement = Arrangement.spacedBy(or.tileGap)) {
                    StatTile(speed, Modifier.fillMaxWidth().height(150.dp), TileSize.L)
                    TileGrid(listOf(dist, time, hr, Stat("--", "rpm", "踏频", OrIcons.Cadence, stale = true),
                        Stat("86", "m", "爬升", OrIcons.Ascent, glow = true), Stat("24.8", "km/h", "均速", OrIcons.Speed, glow = true)), size = TileSize.L, minHeight = 110.dp)
                }
                1 -> Column(verticalArrangement = Arrangement.spacedBy(or.tileGap)) {
                    listOf(hr, dist, time).forEach { StatTile(it, Modifier.fillMaxWidth().height(170.dp), TileSize.L) }
                }
                else -> Box(Modifier.fillMaxSize().clip(RoundedCornerShape(or.radius))) {
                    MapCanvas(Modifier.fillMaxSize(), plan.route?.points?.takeIf { plan.navigating })
                    if (!plan.navigating) Note("没有导航。可以在「路线」里规划后再开始",
                        Modifier.align(Alignment.TopCenter).padding(12.dp).clip(RoundedCornerShape(or.radius)).background(or.bg).padding(horizontal = 10.dp))
                }
            }
        }
        Row(Modifier.fillMaxWidth().padding(top = 8.dp), horizontalArrangement = Arrangement.Center, verticalAlignment = Alignment.CenterVertically) {
            repeat(pages) { i -> Box(Modifier.padding(3.dp).size(if (pager.currentPage == i) 18.dp else 6.dp, 6.dp).clip(CircleShape).background(if (pager.currentPage == i) or.ink else or.line)) }
        }
        DemoTag(Modifier.align(Alignment.CenterHorizontally).padding(top = 6.dp))
    }
}

/** 拇指区：大号圆形操作 */
@Composable
private fun Controls(r: PhoneRide, onEnd: () -> Unit, onDone: () -> Unit) {
    Box(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 16.dp, vertical = 8.dp)) {
        when (r.state) {
            State.ACQUIRING -> ActionDock(Modifier.fillMaxWidth()) {
                BigAction(OrIcons.Close, "取消", { PhoneRideHub.send(Event.Stop) }, kind = ButtonKind.OUTLINE)
                BigAction(OrIcons.Play, "先开始", { PhoneRideHub.send(Event.StartWithoutFix) })
            }
            State.RECORDING -> ActionDock(Modifier.fillMaxWidth()) {
                BigAction(OrIcons.Stop, "结束", onEnd, kind = ButtonKind.OUTLINE)
                BigAction(OrIcons.Pause, "暂停", { PhoneRideHub.send(Event.Pause) }, size = 80)
            }
            State.PAUSED -> ActionDock(Modifier.fillMaxWidth()) {
                BigAction(OrIcons.Stop, "结束", onEnd, kind = ButtonKind.OUTLINE)
                BigAction(OrIcons.Play, "继续", { PhoneRideHub.send(Event.Resume) }, size = 80)
            }
            State.SAVED -> ActionButton("看这次骑行", onDone, Modifier.fillMaxWidth(), icon = OrIcons.History, large = true)
            State.SAVE_FAILED -> ActionButton("再保存一次", { PhoneRideHub.send(Event.RetrySave) }, Modifier.fillMaxWidth(), icon = OrIcons.Refresh, large = true)
            else -> Unit
        }
    }
}

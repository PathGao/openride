package io.github.pathgao.openride.ui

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
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.ride.PhoneRide
import io.github.pathgao.openride.core.ride.PhoneRide.Event
import io.github.pathgao.openride.core.ride.PhoneRide.Gps
import io.github.pathgao.openride.core.ride.PhoneRide.State
import io.github.pathgao.openride.hub.DemoData
import io.github.pathgao.openride.hub.PhoneRideHub
import io.github.pathgao.openride.hub.PlanHub

private val NearBlack = Color(0xFF141414)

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
        Text("没有码表时，手机临时当码表：用手机的 GPS 定位，直接连蓝牙传感器，记录和码表的一样进入骑行记录。", color = or.ink, style = MaterialTheme.typography.bodyLarge)
        Section("传感器（手机直连蓝牙）") {
            NavRow("心率带", value = "已连接 · HRM-Pro", valueColor = or.ok, onClick = {})
            NavRow("功率计", value = "未连接", onClick = {})
            NavRow("速度踏频", value = "未连接", onClick = {})
            Hint("手机一般没有 ANT+，只能连蓝牙传感器。只有 ANT+ 的传感器要等码表连上后用码表")
        }
        Section("耗电") {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("省电模式", color = or.ink, style = MaterialTheme.typography.bodyLarge)
                    Text("定位每 3 秒一次、屏幕不常亮、不画地图页。一小时大约省 30% 的电（估计）", fontSize = 13.sp, color = or.ink2)
                }
                Switch(r.powerSave, { PhoneRideHub.send(Event.PowerSave(it)) })
            }
            Hint("骑行中锁屏后照常记录，通知栏常驻「骑行中」。国产系统要在电池设置里允许后台运行")
        }
        if (plan.navigating) Banner("会接着当前的导航：转向用手机语音播报", BannerKind.ROAD)
        Button(onClick = { PhoneRideHub.send(Event.Start) }, Modifier.fillMaxWidth().height(56.dp), colors = strongButtonColors()) { Text("开始记录", style = MaterialTheme.typography.titleMedium) }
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
        Column(Modifier.padding(horizontal = 12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            if (r.recovered) Banner("App 被系统关掉过，已从上次保存的位置接着记录", BannerKind.INFO) {
                Text("知道了", Modifier.clickable { PhoneRideHub.send(Event.DismissRecovered) }.padding(8.dp), color = or.ink, fontWeight = FontWeight.Bold)
            }
            if (r.devicePrompt == PhoneRide.DevicePrompt.OFFER) Banner("码表连上了。切回码表记录？手机这段会单独保存", BannerKind.INFO) {
                Row {
                    Text("不再提示", Modifier.clickable { PhoneRideHub.send(Event.DismissDevicePrompt) }.padding(8.dp), color = or.ink2)
                    Text("切回码表", Modifier.clickable { PhoneRideHub.send(Event.Stop) }.padding(8.dp), color = or.ink, fontWeight = FontWeight.Bold)
                }
            }
            if (r.active && r.state != State.ACQUIRING && r.gps == Gps.NONE) Banner("没有 GPS 信号：距离和速度暂停累计，到开阔处会自动恢复", BannerKind.WARN)
            if (r.lostSensors.isNotEmpty()) Banner("${r.lostSensors.joinToString("、")}断开了，正在重连。对应的格子显示「--」", BannerKind.ERROR)
            if (r.batteryLow) Banner("手机电量低于 ${PhoneRide.LOW_BATTERY}%", BannerKind.WARN) {
                if (!r.powerSave) Text("开省电模式", Modifier.clickable { PhoneRideHub.send(Event.PowerSave(true)) }.padding(8.dp), color = or.onWarn, fontWeight = FontWeight.Bold)
            }
        }
        Box(Modifier.weight(1f)) {
            when (r.state) {
                State.ACQUIRING -> Center("正在定位…", "到开阔处等几秒。也可以先开始，定位到了再算距离") {
                    CircularProgressIndicator(color = or.ink)
                }
                State.SAVING -> Center("正在保存", "存成和码表一样的 FIT 和 CSV") { CircularProgressIndicator(color = or.ink) }
                State.SAVED -> Center("已保存", "%s · 来源：手机。在「记录」里能看到".format(hms(elapsed))) {}
                State.SAVE_FAILED -> Center("没有保存成功", "手机空间可能不够。记录还在，不会丢") {}
                else -> Pages(r, elapsed)
            }
        }
        Controls(r, onEnd = { ending = true }, onDone = { PhoneRideHub.send(Event.Done); nav.back(); nav.go(Tab.HISTORY) })
    }
    if (ending) AlertDialog(onDismissRequest = { ending = false }, title = { Text("结束这次骑行？") }, text = { Text("结束后直接保存，可以在「记录」里删除。") },
        confirmButton = { TextButton(onClick = { ending = false; PhoneRideHub.send(Event.Stop) }) { Text("结束并保存", color = or.ink, fontWeight = FontWeight.Bold) } },
        dismissButton = { TextButton(onClick = { ending = false }) { Text("继续骑", color = or.ink) } })
}

/** 顶部状态条：白天是 C 的黑色页眉，夜间深色 */
@Composable
private fun StatusBar(r: PhoneRide, elapsed: Int, onBack: () -> Unit) {
    StatusBarIcons(darkIcons = false)
    val bar = if (or.dark) or.bg else NearBlack
    val fg = Color.White
    Row(Modifier.fillMaxWidth().background(bar).statusBarsPadding().height(52.dp).padding(end = 12.dp), verticalAlignment = Alignment.CenterVertically) {
        IconButton(onClick = onBack) { Icon(OrIcons.Back, "返回", tint = fg) }
        val rec = when (r.state) { State.RECORDING -> "REC"; State.PAUSED -> "已暂停"; State.ACQUIRING -> "定位中"; else -> "" }
        if (rec.isNotEmpty()) Text(rec, Modifier.clip(RoundedCornerShape(3.dp)).background(if (r.state == State.RECORDING) or.err else Color(0xFF545A62)).padding(horizontal = 6.dp, vertical = 1.dp),
            color = Color.White, style = Numeric, fontSize = 14.sp)
        Text("  ${hms(elapsed)}", style = Numeric, fontSize = 20.sp, color = fg)
        Box(Modifier.weight(1f))
        val (gText, gColor) = when (r.gps) { Gps.OK -> "GPS" to Color(0xFF3EDB5A); Gps.WEAK -> "GPS 弱" to Color(0xFFFFD84A); Gps.NONE -> "无 GPS" to Color(0xFFFF4D6A) }
        Dot(gColor, 8.dp); Text(" $gText", fontSize = 13.sp, color = fg)
        Text("  手机记录", fontSize = 13.sp, color = Color(0xFFB4B9C0))
    }
}

@Composable
private fun Center(title: String, body: String, top: @Composable () -> Unit) {
    Column(Modifier.fillMaxSize().padding(32.dp), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(12.dp, Alignment.CenterVertically)) {
        top(); Text(title, style = MaterialTheme.typography.titleLarge, color = or.ink); Text(body, color = or.ink2, style = MaterialTheme.typography.bodyMedium)
    }
}

/** 数据页：和码表一样的格子（白天整格区间色、夜间深色块橙色读数），左右切页；最后一页是地图 */
@Composable
private fun Pages(r: PhoneRide, elapsed: Int) {
    val plan by PlanHub.plan.collectAsStateWithLifecycle()
    val pages = if (r.powerSave) 2 else 3
    val pager = rememberPagerState { pages }
    val lost = r.lostSensors
    val noGps = r.gps == Gps.NONE
    fun v(x: String, gone: Boolean) = if (gone) "--" else x
    Column(Modifier.fillMaxSize().padding(12.dp)) {
        HorizontalPager(pager, Modifier.weight(1f), pageSpacing = 12.dp) { i ->
            val gap = if (or.dark) 8.dp else 2.dp
            when (i) {
                0 -> Column(verticalArrangement = Arrangement.spacedBy(gap)) {
                    LiveCell("速度", "km/h", v("27.6", noGps), 0, Modifier.fillMaxWidth(), height = 150.dp, stale = noGps)
                    listOf(listOf(DemoData.Live("距离", "km", v("12.4", false)), DemoData.Live("骑行时间", "", hms(elapsed))),
                        listOf(DemoData.Live("心率", "bpm", v("146", "心率带" in lost), if ("心率带" in lost) 0 else 4), DemoData.Live("踏频", "rpm", "--"))).forEach { row ->
                        Row(horizontalArrangement = Arrangement.spacedBy(gap)) { row.forEach { LiveCell(it.name, it.unit, it.value, it.zone, Modifier.weight(1f), height = 110.dp, stale = it.value == "--") } }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(gap)) {
                        LiveCell("爬升", "m", "86", 0, Modifier.weight(1f), height = 110.dp); LiveCell("均速", "km/h", "24.8", 0, Modifier.weight(1f), height = 110.dp)
                    }
                }
                1 -> Column(verticalArrangement = Arrangement.spacedBy(gap)) {
                    LiveCell("心率", "bpm", v("146", "心率带" in lost), if ("心率带" in lost) 0 else 4, Modifier.fillMaxWidth(), height = 170.dp, stale = "心率带" in lost)
                    LiveCell("距离", "km", "12.4", 0, Modifier.fillMaxWidth(), height = 170.dp)
                    LiveCell("骑行时间", "", hms(elapsed), 0, Modifier.fillMaxWidth(), height = 170.dp)
                }
                else -> Box(Modifier.fillMaxSize().clip(RoundedCornerShape(or.radius))) {
                    MapCanvas(Modifier.fillMaxSize(), plan.route?.points?.takeIf { plan.navigating })
                    if (!plan.navigating) Text("没有导航。可以在「路线」里规划后再开始", Modifier.align(Alignment.TopCenter).padding(12.dp).clip(RoundedCornerShape(or.radius)).background(or.bg).padding(10.dp), color = or.ink2)
                }
            }
        }
        Row(Modifier.fillMaxWidth().padding(top = 8.dp), horizontalArrangement = Arrangement.Center) {
            repeat(pages) { i -> Box(Modifier.padding(3.dp).size(if (pager.currentPage == i) 18.dp else 6.dp, 6.dp).clip(CircleShape).background(if (pager.currentPage == i) or.ink else or.line)) }
        }
        DemoTag(Modifier.align(Alignment.CenterHorizontally).padding(top = 4.dp))
    }
}

@Composable
private fun Controls(r: PhoneRide, onEnd: () -> Unit, onDone: () -> Unit) {
    Row(Modifier.fillMaxWidth().navigationBarsPadding().padding(12.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        val tall = Modifier.weight(1f).heightIn(min = 56.dp)
        when (r.state) {
            State.ACQUIRING -> {
                OutlinedButton(onClick = { PhoneRideHub.send(Event.Stop) }, tall) { Text("取消", color = or.ink) }
                Button(onClick = { PhoneRideHub.send(Event.StartWithoutFix) }, tall, colors = strongButtonColors()) { Text("先开始") }
            }
            State.RECORDING -> {
                OutlinedButton(onClick = onEnd, tall) { Text("结束", color = or.ink) }
                Button(onClick = { PhoneRideHub.send(Event.Pause) }, tall, colors = strongButtonColors()) { Text("暂停") }
            }
            State.PAUSED -> {
                OutlinedButton(onClick = onEnd, tall) { Text("结束", color = or.ink) }
                Button(onClick = { PhoneRideHub.send(Event.Resume) }, tall, colors = strongButtonColors()) { Text("继续") }
            }
            State.SAVED -> Button(onClick = onDone, tall, colors = strongButtonColors()) { Text("看这次骑行") }
            State.SAVE_FAILED -> Button(onClick = { PhoneRideHub.send(Event.RetrySave) }, tall, colors = strongButtonColors()) { Text("再保存一次") }
            else -> Unit
        }
    }
}


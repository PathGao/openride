package io.github.pathgao.openride.ui

import android.Manifest
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings as SysSettings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.core.map.MapDownload
import io.github.pathgao.openride.core.sensor.Pairing
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.MapsHub
import io.github.pathgao.openride.hub.PairingHub
import io.github.pathgao.openride.link.Sensor
import io.github.pathgao.openride.link.SensorTransport
import io.github.pathgao.openride.link.SensorType
import kotlinx.coroutines.delay

/** 「码表」标签：没配过码表时整页是首次连接，配过后是码表卡 + 管理入口（docs/design/app.md F1、F8） */
@Composable
fun DeviceScreen(nav: Nav) {
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val regions by MapsHub.regions.collectAsStateWithLifecycle()
    val known = link.settings != null || link.session != Session.State.DISCONNECTED
    TabPage("码表") {
        if (!known) { FirstConnect(); return@TabPage }
        DeviceCard(link)
        if (link.session == Session.State.NEED_PAIRING) Banner("码表上的配对信息丢了，需要重新配对", BannerKind.ERROR)
        if (link.session == Session.State.OTA_ONLY) Banner("码表固件太旧，先升级固件才能用其他功能", BannerKind.WARN)
        Section("骑行") {
            NavRow("传感器", value = sensorSummary(link), onClick = { nav.open(Page.Sensors) })
            NavRow("数据页", value = "4 页", onClick = { nav.open(Page.DataPages) })
            NavRow("光边", onClick = { nav.open(Page.DeviceSettings(SettingsPart.LIGHT)) })
        }
        Section("声音与按键") {
            NavRow("导航语音与提示音", onClick = { nav.open(Page.DeviceSettings(SettingsPart.SOUND)) })
            NavRow("自定义键", onClick = { nav.open(Page.DeviceSettings(SettingsPart.KEYS)) })
            NavRow("变速", onClick = { nav.open(Page.DeviceSettings(SettingsPart.GEARS)) })
        }
        Section("存储与固件") {
            NavRow("离线地图", value = "${regions.count { it.d.state == MapDownload.State.ON_DEVICE }} 个省", onClick = { nav.open(Page.OfflineMaps) })
            NavRow("固件", value = link.device?.fwVersion?.ifEmpty { null } ?: "—", onClick = null)
        }
        if (LinkHub.demoAvailable) OutlinedButton(onClick = { LinkHub.stopDemo() }, Modifier.fillMaxWidth().heightIn(min = 48.dp)) { Text("断开演示码表", color = or.ink) }
    }
}

private fun sensorSummary(link: LinkClient.State): String {
    val n = link.sensors?.sensorsList.orEmpty().count { it.paired }
    return if (n == 0) "未配对" else "$n 个"
}

/** 码表卡：一台小码表图（屏、光边），右侧连接、电量、存储 */
@Composable
private fun DeviceCard(link: LinkClient.State) {
    val up = link.session == Session.State.READY
    val st = link.status
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius + 4.dp)).background(or.block).padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
        DeviceArt(if (up) ZONES[1] else Color(0xFF55595F), Modifier.width(72.dp).height(116.dp))
        Column(Modifier.padding(start = 16.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text("openride 码表", style = MaterialTheme.typography.titleMedium, color = or.ink)
            Row(verticalAlignment = Alignment.CenterVertically) {
                Dot(if (up) or.blue else or.err, 8.dp)
                Text(if (up) " 已连接" else if (link.session == Session.State.DISCONNECTED) " 已断开，正在重连" else " 正在连接…", color = or.ink2, fontSize = 14.sp)
            }
            Text("电量 ${st?.batteryPercent?.takeIf { it > 0 } ?: 82}%", color = or.ink, fontSize = 14.sp)
            val free = st?.storageFreeBytes?.takeIf { it > 0 }?.let { "%.1f GB".format(it / 1e9) } ?: "5.2 GB"
            Text("存储剩 $free", color = or.ink, fontSize = 14.sp)
        }
    }
}

/** 码表外形示意：上收窄的肩膀是光边，下面是屏 */
@Composable
private fun DeviceArt(edge: Color, modifier: Modifier) {
    Canvas(modifier) {
        val w = size.width; val h = size.height
        val body = Path().apply {
            moveTo(w * .2f, 0f); lineTo(w * .8f, 0f); lineTo(w, h * .17f); lineTo(w, h * .95f)
            quadraticBezierTo(w, h, w * .93f, h); lineTo(w * .07f, h); quadraticBezierTo(0f, h, 0f, h * .95f); lineTo(0f, h * .17f); close()
        }
        drawPath(body, Color(0xFF26292D))
        drawPath(Path().apply { moveTo(w * .22f, h * .015f); lineTo(w * .78f, h * .015f); lineTo(w * .97f, h * .17f); lineTo(w * .03f, h * .17f); close() }, edge)
        drawPath(Path().apply { moveTo(w * .34f, h * .05f); lineTo(w * .66f, h * .05f); lineTo(w * .74f, h * .14f); lineTo(w * .26f, h * .14f); close() }, Color(0xFF3A3E44))
        drawRect(Color.White, Offset(w * .08f, h * .2f), androidx.compose.ui.geometry.Size(w * .84f, h * .72f))
        drawRect(Color(0xFF141414), Offset(w * .08f, h * .2f), androidx.compose.ui.geometry.Size(w * .84f, h * .06f))
        drawRect(ZONES[3], Offset(w * .08f, h * .56f), androidx.compose.ui.geometry.Size(w * .42f, h * .18f))
    }
}

/** 首次连接的界面步骤。CDM 和真 BLE（ANDROID M3）没做，搜索在 debug 包里找到演示码表，release 包里按超时走「没找到」 */
private enum class ConnectStep { INTRO, NO_PERMISSION, SEARCHING, FOUND, NOT_FOUND }

@Composable
private fun FirstConnect() {
    val ctx = LocalContext.current
    var step by remember { mutableStateOf(ConnectStep.INTRO) }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { r ->
        step = if (r.values.all { it }) ConnectStep.SEARCHING else ConnectStep.NO_PERMISSION
    }
    LaunchedEffect(step) {
        if (step == ConnectStep.SEARCHING) { delay(if (LinkHub.demoAvailable) 1_500 else 15_000); step = if (LinkHub.demoAvailable) ConnectStep.FOUND else ConnectStep.NOT_FOUND }
    }
    Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(16.dp)) {
        DeviceArt(if (step == ConnectStep.FOUND) ZONES[1] else Color(0xFF55595F), Modifier.padding(top = 12.dp).width(110.dp).height(178.dp))
        val (title, body) = when (step) {
            ConnectStep.INTRO -> "添加码表" to "长按码表电源键开机，放在手机旁边。手机会找到它，并在系统弹框里核对一串数字。"
            ConnectStep.NO_PERMISSION -> "需要蓝牙权限" to "没有「附近的设备」权限，手机找不到码表。可以在系统设置里打开。"
            ConnectStep.SEARCHING -> "正在找码表…" to "码表要开着，并且离手机 1 米以内。"
            ConnectStep.FOUND -> "找到 1 台码表" to "点它开始配对。码表和手机上会显示同一串数字，核对一致后确认。"
            ConnectStep.NOT_FOUND -> "没找到码表" to "确认码表已开机、电量够，靠近手机再试。以前配过别的手机时，先在码表的「设置 › 蓝牙」里删掉旧配对。"
        }
        Text(title, style = MaterialTheme.typography.titleLarge, color = or.ink)
        Text(body, color = or.ink2, textAlign = TextAlign.Center, style = MaterialTheme.typography.bodyMedium)
        when (step) {
            ConnectStep.INTRO, ConnectStep.NOT_FOUND -> Button(onClick = { ask.launch(blePermissions()) }, Modifier.fillMaxWidth().height(52.dp), colors = strongButtonColors()) {
                Text(if (step == ConnectStep.INTRO) "搜索码表" else "再找一次")
            }
            ConnectStep.NO_PERMISSION -> Button(onClick = {
                ctx.startActivity(Intent(SysSettings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", ctx.packageName, null)))
            }, Modifier.fillMaxWidth().height(52.dp), colors = strongButtonColors()) { Text("去系统设置") }
            ConnectStep.SEARCHING -> CircularProgressIndicator(color = or.ink)
            ConnectStep.FOUND -> Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).border(1.dp, or.line, RoundedCornerShape(or.radius))
                .clickable { LinkHub.startDemo(ctx) }.heightIn(min = 64.dp).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                Dot(or.blue); Column(Modifier.padding(start = 12.dp).weight(1f)) {
                    Text("openride 码表（演示）", color = or.ink, style = MaterialTheme.typography.bodyLarge); Text("信号强", fontSize = 12.sp, color = or.ink2)
                }
                Text("配对", color = or.ink, fontWeight = FontWeight.Bold)
            }
        }
        Hint("不连码表也能规划路线、看记录。")
    }
}

private fun blePermissions() =
    if (Build.VERSION.SDK_INT >= 31) arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
    else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)

private val TYPE_NAMES = mapOf(
    SensorType.SENSOR_HEART_RATE to "心率带", SensorType.SENSOR_POWER to "功率计", SensorType.SENSOR_SPEED_CADENCE to "速度踏频",
    SensorType.SENSOR_SPEED to "速度", SensorType.SENSOR_CADENCE to "踏频", SensorType.SENSOR_RADAR to "雷达", SensorType.SENSOR_SHIFTING to "电子变速",
)

/** 传感器（F4）：码表是中心，手机只遥控；页面状态来自 Pairing，列表以码表回的 SensorList 为准 */
@Composable
fun SensorsScreen(nav: Nav) {
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val p by PairingHub.pairing.collectAsStateWithLifecycle()
    var detail by remember { mutableStateOf<Sensor?>(null) }
    val all = link.sensors?.sensorsList.orEmpty()
    val paired = all.filter { it.paired }
    val nearby = all.filter { !it.paired }
    val busy = p.state == Pairing.State.PAIRING
    LaunchedEffect(p.state) { if (p.state == Pairing.State.PAIRED || p.state == Pairing.State.FAILED) { delay(2_000); PairingHub.send(Pairing.Event.Dismiss) } }
    SubPage("传感器", nav::back) {
        if (p.state == Pairing.State.UNAVAILABLE) Banner("码表没连上。下面是上次读到的，连上后才能管理传感器", BannerKind.INFO)
        Hint("传感器连在码表上，手机只负责搜索、配对和忘记。ANT+ 和蓝牙的都能用，同一个传感器两种方式都搜到时配其中一个。")
        Section("已配对") {
            if (paired.isEmpty()) Text("还没有配对的传感器", color = or.ink2)
            paired.forEach { s -> SensorRow(s, "已配对", onClick = { detail = s }) }
        }
        Section(if (p.state == Pairing.State.SCANNING || busy) "附近 · 正在搜索" else "附近") {
            if (p.state == Pairing.State.SCANNING || busy) LinearProgressIndicator(Modifier.fillMaxWidth(), color = or.ink, trackColor = or.block)
            when (p.state) {
                Pairing.State.PAIRED -> Banner("已配对", BannerKind.INFO)
                Pairing.State.FAILED -> Banner("配对失败：传感器没有回应。唤醒它（转一下曲柄、戴好心率带）再试", BannerKind.ERROR)
                else -> Unit
            }
            if (nearby.isEmpty()) Text(if (p.state == Pairing.State.SCANNING) "还没找到，唤醒传感器后稍等" else "点「搜索」找附近的传感器", color = or.ink2)
            nearby.forEach { s ->
                val me = busy && p.target == PairingHub.id(s)
                SensorRow(s, if (me) "正在配对…" else "配对", enabled = !busy && p.state != Pairing.State.UNAVAILABLE, onClick = { PairingHub.pair(s) })
            }
        }
        val scanning = p.state == Pairing.State.SCANNING || busy
        Button(onClick = { if (scanning) PairingHub.stopScan() else PairingHub.startScan() }, enabled = p.state != Pairing.State.UNAVAILABLE,
            modifier = Modifier.fillMaxWidth().height(52.dp), colors = strongButtonColors()) { Text(if (scanning) "停止搜索" else "搜索传感器") }
    }
    detail?.let { s ->
        // 「忘记」只在单个传感器的详情里，不和「配对」相邻（AGENTS「易用性」）
        AlertDialog(
            onDismissRequest = { detail = null },
            title = { Text(s.name.ifEmpty { TYPE_NAMES[s.type] ?: "传感器" }) },
            text = { Text("${TYPE_NAMES[s.type] ?: "传感器"} · ${if (s.transport == SensorTransport.SENSOR_TRANSPORT_ANT) "ANT+ ${s.antDeviceNumber}" else "蓝牙"}\n忘记后码表会断开它，以后要重新搜索配对。") },
            confirmButton = { TextButton(onClick = { PairingHub.forget(s); detail = null }, enabled = p.state != Pairing.State.UNAVAILABLE) { Text("忘记", color = or.err) } },
            dismissButton = { TextButton(onClick = { detail = null }) { Text("关闭", color = or.ink) } },
        )
    }
}

@Composable
private fun SensorRow(s: Sensor, action: String, enabled: Boolean = true, onClick: () -> Unit) {
    Row(Modifier.fillMaxWidth().heightIn(min = 56.dp).clip(RoundedCornerShape(or.radius)).clickable(enabled = enabled, onClick = onClick), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(s.name.ifEmpty { "未命名${TYPE_NAMES[s.type] ?: "传感器"}" }, color = or.ink, style = MaterialTheme.typography.bodyLarge)
            Text("${TYPE_NAMES[s.type] ?: "传感器"} · ${if (s.transport == SensorTransport.SENSOR_TRANSPORT_ANT) "ANT+" else "蓝牙"}", fontSize = 12.sp, color = or.ink2)
        }
        Text(action, color = if (enabled) or.ink else or.ink2, fontWeight = FontWeight.Bold)
    }
}

/** 离线地图（F5）：两条存储条 + 按省列表，每省一个 MapDownload */
@Composable
fun OfflineMapsScreen(nav: Nav) {
    val regions by MapsHub.regions.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val up = link.session == Session.State.READY
    var cellular by remember { mutableStateOf<String?>(null) }
    SubPage("离线地图", nav::back) {
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            StorageBar("码表存储", listOf(1.4f to or.road, 0.9f to or.blue, 0.5f to or.ink2), 8f, "地图 1.4 GB · 记录 0.9 GB · 剩 5.2 GB")
            StorageBar("手机上的地图", listOf(regions.filter { it.d.onPhone }.sumOf { it.d.totalBytes }.toFloat() / 1e9f to or.road), 2f,
                "%.0f MB，可以发到码表后删掉".format(regions.filter { it.d.onPhone }.sumOf { it.d.totalBytes } / 1e6))
        }
        if (link.status?.storage == io.github.pathgao.openride.link.StorageState.STORAGE_USB_MODE) Banner("码表正连着电脑，这里只读", BannerKind.INFO)
        Hint("OSM 离线地图按省下载（Mapsforge 格式）。蓝牙发整省很慢，大的省份可以用电脑拷到码表的 /maps/。")
        Section("按省") {
            regions.forEach { r -> RegionRow(r, up, onCellular = { cellular = r.name }) }
        }
        Text("地图数据 © OpenStreetMap contributors，ODbL", fontSize = 12.sp, color = or.ink2)
        DemoTag()
    }
    cellular?.let { name ->
        val mb = regions.first { it.name == name }.d.totalBytes / 1_000_000
        AlertDialog(onDismissRequest = { cellular = null }, title = { Text("用流量下载？") }, text = { Text("$name 地图 $mb MB，会用掉这么多流量。") },
            confirmButton = { TextButton(onClick = { MapsHub.send(name, MapDownload.Event.AllowCellular); cellular = null }) { Text("用流量下载", color = or.ink) } },
            dismissButton = { TextButton(onClick = { cellular = null }) { Text("等 Wi-Fi", color = or.ink) } })
    }
}

@Composable
private fun StorageBar(title: String, parts: List<Pair<Float, Color>>, total: Float, text: String) {
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Text(title, fontSize = 13.sp, color = or.ink2)
        Row(Modifier.fillMaxWidth().height(10.dp).clip(RoundedCornerShape(5.dp)).background(or.block)) {
            parts.forEach { (v, c) -> if (v > 0) Box(Modifier.weight(v).fillMaxSize().background(c)) }
            val rest = total - parts.sumOf { it.first.toDouble() }.toFloat()
            if (rest > 0) Box(Modifier.weight(rest))
        }
        Text(text, fontSize = 13.sp, color = or.ink)
    }
}

@Composable
private fun RegionRow(r: MapsHub.Region, deviceUp: Boolean, onCellular: () -> Unit) {
    val d = r.d
    val mb = d.totalBytes / 1_000_000
    fun go(e: MapDownload.Event) = MapsHub.send(r.name, e)
    Column(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Row(Modifier.fillMaxWidth().heightIn(min = 48.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(r.name, color = or.ink, style = MaterialTheme.typography.bodyLarge)
                Text(when (d.state) {
                    MapDownload.State.NOT_DOWNLOADED -> "$mb MB"
                    MapDownload.State.WAITING_WIFI -> "等待 Wi-Fi · $mb MB"
                    MapDownload.State.DOWNLOADING -> "正在下载 ${d.doneBytes / 1_000_000} / $mb MB"
                    MapDownload.State.PAUSED -> "已暂停 ${d.doneBytes / 1_000_000} / $mb MB"
                    MapDownload.State.VERIFYING -> "正在核对文件"
                    MapDownload.State.ON_PHONE -> "已在手机上 · $mb MB"
                    MapDownload.State.SENDING -> "正在发到码表 ${d.doneBytes / 1_000_000} / $mb MB"
                    MapDownload.State.INSTALLING -> "码表正在核对"
                    MapDownload.State.ON_DEVICE -> "已装到码表"
                    MapDownload.State.FAILED -> failText(d.failure)
                    MapDownload.State.OUTDATED -> "有新版本 · $mb MB"
                }, fontSize = 12.sp, color = if (d.state == MapDownload.State.FAILED) or.err else or.ink2)
            }
            when (d.state) {
                MapDownload.State.NOT_DOWNLOADED -> Act("下载") { go(MapDownload.Event.Download(wifi = true)) }
                MapDownload.State.OUTDATED -> Act("更新") { go(MapDownload.Event.Download(wifi = true)) }
                MapDownload.State.WAITING_WIFI -> Act("用流量", onClick = onCellular)
                MapDownload.State.DOWNLOADING -> Act("暂停") { go(MapDownload.Event.Pause) }
                MapDownload.State.PAUSED -> { Act("取消") { go(MapDownload.Event.Cancel) }; Act("继续") { go(MapDownload.Event.Resume(wifi = true)) } }
                MapDownload.State.ON_PHONE -> { Act("删除") { go(MapDownload.Event.DeleteFromPhone) }; Act("发到码表", enabled = deviceUp) { go(MapDownload.Event.Send(deviceUp)) } }
                MapDownload.State.SENDING -> Act("取消") { go(MapDownload.Event.Cancel) }
                MapDownload.State.ON_DEVICE -> Act("从码表删除") { go(MapDownload.Event.DeleteFromDevice) }
                MapDownload.State.FAILED -> Act("重试") { go(MapDownload.Event.Retry) }
                MapDownload.State.VERIFYING, MapDownload.State.INSTALLING -> CircularProgressIndicator(Modifier.size(22.dp), color = or.ink, strokeWidth = 2.dp)
            }
        }
        if (d.state == MapDownload.State.DOWNLOADING || d.state == MapDownload.State.PAUSED || d.state == MapDownload.State.SENDING)
            LinearProgressIndicator({ d.doneBytes.toFloat() / d.totalBytes }, Modifier.fillMaxWidth(), color = if (d.state == MapDownload.State.PAUSED) or.ink2 else or.ink, trackColor = or.block)
    }
}

private fun failText(f: MapDownload.Failure?) = when (f) {
    MapDownload.Failure.NO_NETWORK -> "失败：没有网络"
    MapDownload.Failure.PHONE_FULL -> "失败：手机空间不够"
    MapDownload.Failure.CORRUPT -> "失败：文件损坏，重新下载"
    MapDownload.Failure.FIRMWARE_TOO_OLD -> "失败：码表固件太旧，读不了这个版本"
    MapDownload.Failure.DEVICE_FULL -> "失败：码表存储已满"
    MapDownload.Failure.DEVICE_REJECTED -> "失败：码表核对没通过"
    null -> "失败"
}

@Composable
private fun Act(text: String, enabled: Boolean = true, onClick: () -> Unit) {
    TextButton(onClick = onClick, enabled = enabled, modifier = Modifier.heightIn(min = 48.dp)) { Text(text, color = if (enabled) or.ink else or.ink2, fontWeight = FontWeight.Bold) }
}

/** 数据页布局（演示）：每页一张码表屏缩略图，按 ui.md 6.1 的格数排；布局键是契约（ui.md 6.2）。读写 layout.json 还没接 */
private val PAGES = listOf(
    listOf("速度" to "speed", "距离" to "distance", "心率" to "hr", "功率" to "power", "踏频" to "cadence", "骑行时间" to "timer_time"),
    listOf("3秒功率" to "power_3s", "心率" to "hr", "踏频" to "cadence", "加权功率" to "weighted_power"),
    listOf("距下一转向" to "dist_to_turn", "距终点" to "dist_to_dest", "预计到达" to "eta"),
    listOf("海拔" to "altitude", "坡度" to "grade", "累计爬升" to "ascent", "爬升速率" to "vam", "剩余爬升" to "climb_ascent_left", "剩余距离" to "climb_dist_left", "速度" to "speed", "心率" to "hr"),
)

@Composable
fun DataPagesScreen(nav: Nav) {
    var sel by remember { mutableIntStateOf(0) }
    SubPage("数据页", nav::back) {
        Hint("码表上的样子。点一页查看，格子里的字段在码表上也能改（快捷菜单 › 编辑本页）。")
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            PAGES.forEachIndexed { i, f ->
                Column(Modifier.weight(1f).clip(RoundedCornerShape(or.radius)).clickable { sel = i }
                    .border(2.dp, if (i == sel) or.ink else Color.Transparent, RoundedCornerShape(or.radius)).padding(4.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    Screen(f, Modifier.fillMaxWidth().aspectRatio(240f / 296f), small = true)
                    Text("第 ${i + 1} 页 · ${f.size} 格", fontSize = 11.sp, color = or.ink2)
                }
            }
        }
        Screen(PAGES[sel], Modifier.fillMaxWidth(.78f).aspectRatio(240f / 296f).align(Alignment.CenterHorizontally), small = false)
        Text("格数", fontSize = 13.sp, color = or.ink2)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf(1, 2, 3, 4, 5, 6, 8, 10).forEach { n ->
                val on = PAGES[sel].size == n
                Box(Modifier.size(40.dp).clip(RoundedCornerShape(or.radius)).background(if (on) or.strong else or.block), Alignment.Center) {
                    Text("$n", style = Numeric, color = if (on) or.onStrong else or.ink)
                }
            }
        }
        DemoTag()
    }
}

/** 码表数据页缩略：白底黑字，格线 2 单位（ui.md 6.1），不随 App 深浅色变（码表自己有白天 / 夜间） */
@Composable
private fun Screen(fields: List<Pair<String, String>>, modifier: Modifier, small: Boolean) {
    val two = fields.size >= 6
    val rows = if (two) fields.chunked(2) else fields.map { listOf(it) }
    Column(modifier.clip(RoundedCornerShape(4.dp)).background(Color(0xFF141414)).padding(1.dp), verticalArrangement = Arrangement.spacedBy(1.dp)) {
        rows.forEach { row ->
            Row(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(1.dp)) {
                row.forEach { (n, _) ->
                    Column(Modifier.weight(1f).fillMaxSize().background(Color.White).padding(if (small) 2.dp else 6.dp)) {
                        Text(n, fontSize = if (small) 6.sp else 12.sp, color = Color(0xFF545A62), maxLines = 1)
                        Box(Modifier.fillMaxSize(), Alignment.Center) { Text("88", style = Numeric, fontSize = if (small) 10.sp else if (two) 24.sp else 32.sp, color = Color(0xFF141414)) }
                    }
                }
            }
        }
    }
}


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
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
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
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.core.map.MapDownload
import io.github.pathgao.openride.core.map.MapDownload.State as MS
import io.github.pathgao.openride.core.sensor.Pairing
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.MapsHub
import io.github.pathgao.openride.hub.PairingHub
import io.github.pathgao.openride.link.Sensor
import io.github.pathgao.openride.link.SensorTransport
import io.github.pathgao.openride.link.SensorType
import io.github.pathgao.openride.ui.components.ActionButton
import io.github.pathgao.openride.ui.components.Banner
import io.github.pathgao.openride.ui.components.BannerKind
import io.github.pathgao.openride.ui.components.ButtonKind
import io.github.pathgao.openride.ui.components.Choice
import io.github.pathgao.openride.ui.components.SegmentedChoice
import io.github.pathgao.openride.ui.components.EmptyState
import io.github.pathgao.openride.ui.components.IconAction
import io.github.pathgao.openride.ui.components.IconBox
import io.github.pathgao.openride.ui.components.ListRow
import io.github.pathgao.openride.ui.components.Note
import io.github.pathgao.openride.ui.components.Part
import io.github.pathgao.openride.ui.components.ProgressRing
import io.github.pathgao.openride.ui.components.RingPercent
import io.github.pathgao.openride.ui.components.RowValue
import io.github.pathgao.openride.ui.components.SectionCard
import io.github.pathgao.openride.ui.components.StatusBadge
import io.github.pathgao.openride.ui.components.StorageBar
import io.github.pathgao.openride.ui.components.Tone
import io.github.pathgao.openride.core.state.Step
import io.github.pathgao.openride.ui.components.ProgressBar
import io.github.pathgao.openride.ui.components.Stat
import io.github.pathgao.openride.ui.components.TileGrid
import io.github.pathgao.openride.ui.components.TileSize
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
        SectionCard("骑行") {
            ListRow("传感器", icon = OrIcons.Sensors, onClick = { nav.open(Page.Sensors) }) { SensorBadge(link) }
            ListRow("数据页", icon = OrIcons.DataPages, onClick = { nav.open(Page.DataPages) }) { RowValue("4 页") }
            ListRow("光边", icon = OrIcons.Light, onClick = { nav.open(Page.DeviceSettings(SettingsPart.LIGHT)) })
        }
        SectionCard("声音与按键") {
            ListRow("导航语音与提示音", icon = OrIcons.Sound, onClick = { nav.open(Page.DeviceSettings(SettingsPart.SOUND)) })
            ListRow("自定义键", icon = OrIcons.Keys, onClick = { nav.open(Page.DeviceSettings(SettingsPart.KEYS)) })
            ListRow("变速", icon = OrIcons.Gears, onClick = { nav.open(Page.DeviceSettings(SettingsPart.GEARS)) })
        }
        SectionCard("存储与固件") {
            ListRow("离线地图", icon = OrIcons.OfflineMap, onClick = { nav.open(Page.OfflineMaps) }) { RowValue("${regions.count { it.d.state == MapDownload.State.ON_DEVICE }} 个省") }
            ListRow("固件", icon = OrIcons.Firmware) { StatusBadge(link.device?.fwVersion?.ifEmpty { null } ?: "—", Tone.NEUTRAL, dot = false) }
        }
        if (LinkHub.demoAvailable) ActionButton("断开演示码表", { LinkHub.stopDemo() }, Modifier.fillMaxWidth(), icon = OrIcons.Close, kind = ButtonKind.OUTLINE)
    }
}

@Composable
private fun SensorBadge(link: LinkClient.State) {
    val n = link.sensors?.sensorsList.orEmpty().count { it.paired }
    if (n == 0) StatusBadge("未配对", Tone.NEUTRAL) else StatusBadge("$n 个", Tone.OK)
}

/** 码表卡：码表外形图 + 名字、连接徽章 + 电量环、存储环 */
@Composable
private fun DeviceCard(link: LinkClient.State) {
    val up = link.session == Session.State.READY
    val st = link.status
    val battery = st?.batteryPercent?.takeIf { it > 0 } ?: 82
    val freeGb = st?.storageFreeBytes?.takeIf { it > 0 }?.let { it / 1e9f } ?: 5.2f
    SectionCard(null) {
        Row(Modifier.padding(vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
            DeviceArt(if (up) ZONES[1] else DeviceScreen.edgeOff, Modifier.width(64.dp).height(104.dp))
            Column(Modifier.padding(start = 16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("openride 码表", style = MaterialTheme.typography.titleMedium, color = or.ink)
                when {
                    up -> StatusBadge("已连接", Tone.INFO, icon = OrIcons.Bluetooth)
                    link.session == Session.State.DISCONNECTED -> StatusBadge("已断开 · 正在重连", Tone.ERROR)
                    else -> StatusBadge("正在连接", Tone.NEUTRAL, icon = OrIcons.Sync)
                }
                Row(horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                    RingStat(OrIcons.Battery, "电量", "$battery%", battery / 100f, if (battery <= 20) or.err else or.ok)
                    RingStat(OrIcons.Storage, "剩余", "%.1f GB".format(freeGb), freeGb / 8f, or.blue)
                }
            }
        }
    }
}

/** 环 + 数值 + 名称（码表卡里的电量、存储） */
@Composable
private fun RingStat(icon: ImageVector, label: String, value: String, fraction: Float, color: Color) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        ProgressRing(fraction, size = 36.dp, stroke = 4.dp, color = color) { androidx.compose.material3.Icon(icon, null, Modifier.width(16.dp).height(16.dp), tint = or.ink2) }
        Column(Modifier.padding(start = 8.dp)) {
            Text(value, style = Numeric, fontSize = 16.sp, color = or.ink)
            Text(label, fontSize = 12.sp, color = or.ink2)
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
        drawPath(body, DeviceScreen.body)
        drawPath(Path().apply { moveTo(w * .22f, h * .015f); lineTo(w * .78f, h * .015f); lineTo(w * .97f, h * .17f); lineTo(w * .03f, h * .17f); close() }, edge)
        drawPath(Path().apply { moveTo(w * .34f, h * .05f); lineTo(w * .66f, h * .05f); lineTo(w * .74f, h * .14f); lineTo(w * .26f, h * .14f); close() }, DeviceScreen.bodyTop)
        drawRect(DeviceScreen.bg, Offset(w * .08f, h * .2f), androidx.compose.ui.geometry.Size(w * .84f, h * .72f))
        drawRect(DeviceScreen.ink, Offset(w * .08f, h * .2f), androidx.compose.ui.geometry.Size(w * .84f, h * .06f))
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
    val (title, body) = when (step) {
        ConnectStep.INTRO -> "添加码表" to "码表开机，放在手机旁边"
        ConnectStep.NO_PERMISSION -> "需要蓝牙权限" to "没有「附近的设备」权限，手机找不到码表"
        ConnectStep.SEARCHING -> "正在找码表…" to "码表要开着，离手机 1 米以内"
        ConnectStep.FOUND -> "找到 1 台码表" to "配对时核对码表和手机上的同一串数字"
        ConnectStep.NOT_FOUND -> "没找到码表" to "码表开机、靠近手机再试。配过别的手机时，先在码表「设置 › 蓝牙」里删掉旧配对"
    }
    EmptyState(title, body = body, art = {
        Box(contentAlignment = Alignment.Center) {
            DeviceArt(if (step == ConnectStep.FOUND) ZONES[1] else DeviceScreen.edgeOff, Modifier.padding(top = 12.dp).width(96.dp).height(156.dp))
        }
    }) {
        when (step) {
            ConnectStep.INTRO, ConnectStep.NOT_FOUND -> ActionButton(if (step == ConnectStep.INTRO) "搜索码表" else "再找一次", { ask.launch(blePermissions()) },
                Modifier.fillMaxWidth(), icon = OrIcons.Bluetooth, large = true)
            ConnectStep.NO_PERMISSION -> ActionButton("去系统设置", {
                ctx.startActivity(Intent(SysSettings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", ctx.packageName, null)))
            }, Modifier.fillMaxWidth(), icon = OrIcons.Gear, large = true)
            ConnectStep.SEARCHING -> ProgressRing(null, size = 40.dp)
            ConnectStep.FOUND -> SectionCard(null) {
                ListRow("openride 码表（演示）", icon = OrIcons.Device, iconTint = or.blue, subtitle = "信号强", chevron = false, onClick = { LinkHub.startDemo(ctx) }) {
                    ActionButton("配对", { LinkHub.startDemo(ctx) })
                }
            }
        }
    }
    Note("不连码表也能规划路线、看记录", Modifier.padding(horizontal = 24.dp))
}

private fun blePermissions() =
    if (Build.VERSION.SDK_INT >= 31) arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
    else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)

private val TYPE_NAMES = mapOf(
    SensorType.SENSOR_HEART_RATE to "心率带", SensorType.SENSOR_POWER to "功率计", SensorType.SENSOR_SPEED_CADENCE to "速度踏频",
    SensorType.SENSOR_SPEED to "速度", SensorType.SENSOR_CADENCE to "踏频", SensorType.SENSOR_RADAR to "雷达", SensorType.SENSOR_SHIFTING to "电子变速",
)

private fun typeIcon(t: SensorType): ImageVector = when (t) {
    SensorType.SENSOR_HEART_RATE -> OrIcons.Heart
    SensorType.SENSOR_POWER -> OrIcons.Power
    SensorType.SENSOR_SPEED -> OrIcons.Speed
    SensorType.SENSOR_RADAR -> OrIcons.Radar
    SensorType.SENSOR_SHIFTING -> OrIcons.Gears
    else -> OrIcons.Cadence
}

private fun transport(s: Sensor) = if (s.transport == SensorTransport.SENSOR_TRANSPORT_ANT) "ANT+" else "蓝牙"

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
    val scanning = p.state == Pairing.State.SCANNING || busy
    LaunchedEffect(p.state) { if (p.state == Pairing.State.PAIRED || p.state == Pairing.State.FAILED) { delay(2_000); PairingHub.send(Pairing.Event.Dismiss) } }
    SubPage("传感器", nav::back) {
        if (p.state == Pairing.State.UNAVAILABLE) Banner("码表没连上。下面是上次读到的，连上后才能管理", BannerKind.INFO)
        Note("传感器连在码表上。同一个传感器搜到 ANT+ 和蓝牙两种时，配其中一个")
        SectionCard("已配对") {
            if (paired.isEmpty()) Note("还没有配对的传感器", icon = OrIcons.Sensors)
            paired.forEach { s -> SensorRow(s, chevron = true, onClick = { detail = s }) { StatusBadge(transport(s), Tone.OK, icon = OrIcons.Check) } }
        }
        SectionCard("附近", action = { if (scanning) StatusBadge("正在搜索", Tone.INFO, icon = OrIcons.Sync) }) {
            if (scanning) LinearProgressIndicator(Modifier.fillMaxWidth().padding(vertical = 8.dp), color = or.ink, trackColor = or.block)
            when (p.state) {
                Pairing.State.PAIRED -> Banner("已配对", BannerKind.INFO)
                Pairing.State.FAILED -> Banner("配对失败：传感器没有回应。转一下曲柄或戴好心率带再试", BannerKind.ERROR)
                else -> Unit
            }
            if (nearby.isEmpty()) Note(if (p.state == Pairing.State.SCANNING) "还没找到，唤醒传感器后稍等" else "点「搜索传感器」找附近的", icon = OrIcons.Search)
            nearby.forEach { s ->
                val me = busy && p.target == PairingHub.id(s)
                val enabled = !busy && p.state != Pairing.State.UNAVAILABLE
                SensorRow(s, enabled = enabled || me) {
                    if (me) StatusBadge("正在配对", Tone.INFO, icon = OrIcons.Sync)
                    else ActionButton("配对", { PairingHub.pair(s) }, kind = ButtonKind.TONAL, enabled = enabled)
                }
            }
        }
        ActionButton(if (scanning) "停止搜索" else "搜索传感器", { if (scanning) PairingHub.stopScan() else PairingHub.startScan() }, Modifier.fillMaxWidth(),
            icon = if (scanning) OrIcons.Stop else OrIcons.Search, enabled = p.state != Pairing.State.UNAVAILABLE, large = true)
    }
    detail?.let { s ->
        // 「忘记」只在单个传感器的详情里，不和「配对」相邻（AGENTS「易用性」）
        AlertDialog(
            onDismissRequest = { detail = null },
            icon = { androidx.compose.material3.Icon(typeIcon(s.type), null) },
            title = { Text(s.name.ifEmpty { TYPE_NAMES[s.type] ?: "传感器" }) },
            text = { Text("${TYPE_NAMES[s.type] ?: "传感器"} · ${if (s.transport == SensorTransport.SENSOR_TRANSPORT_ANT) "ANT+ ${s.antDeviceNumber}" else "蓝牙"}\n忘记后码表会断开它，以后要重新搜索配对。") },
            confirmButton = { TextButton(onClick = { PairingHub.forget(s); detail = null }, enabled = p.state != Pairing.State.UNAVAILABLE) { Text("忘记", color = or.err) } },
            dismissButton = { TextButton(onClick = { detail = null }) { Text("关闭", color = or.ink) } },
        )
    }
}

@Composable
private fun SensorRow(s: Sensor, enabled: Boolean = true, chevron: Boolean = false, onClick: (() -> Unit)? = null, trailing: @Composable () -> Unit) {
    ListRow(s.name.ifEmpty { "未命名${TYPE_NAMES[s.type] ?: "传感器"}" }, icon = typeIcon(s.type), subtitle = "${TYPE_NAMES[s.type] ?: "传感器"} · ${transport(s)}",
        enabled = enabled, chevron = chevron, onClick = onClick) { trailing() }
}

/** 离线地图（F5）：两条存储条 + 按省列表。每行只放主操作，删除、取消这些在省份详情页 */
@Composable
fun OfflineMapsScreen(nav: Nav) {
    val regions by MapsHub.regions.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val up = link.session == Session.State.READY
    var cellular by remember { mutableStateOf<MapsHub.Region?>(null) }
    SubPage("离线地图", nav::back) {
        if (link.status?.storage == io.github.pathgao.openride.link.StorageState.STORAGE_USB_MODE) Banner("码表正连着电脑，这里只读", BannerKind.INFO)
        SectionCard("码表存储") {
            StorageBar(listOf(Part("地图", 1.4f, or.blue), Part("记录", 0.9f, or.ok), Part("其他", 0.5f, or.ink2)), 8f, Modifier.padding(vertical = 12.dp))
        }
        SectionCard("手机上的地图") {
            val gb = regions.filter { it.d.onPhone }.sumOf { it.d.totalBytes } / 1e9f
            StorageBar(listOf(Part("地图", gb, or.blue)), 2f, Modifier.padding(top = 12.dp), showFree = false)
            Note("发到码表后可以删掉手机上的")
        }
        SectionCard("按省") {
            regions.forEach { r -> RegionRow(r, up, onCellular = { cellular = r }) { nav.open(Page.MapRegion(r.name)) } }
            Note("整省走蓝牙很慢，大的省份用电脑拷到码表的 /maps/ 更快")
        }
        Text("地图数据 © OpenStreetMap contributors，ODbL", fontSize = 12.sp, color = or.ink2)
        DemoTag()
    }
    cellular?.let { r -> CellularDialog(r) { cellular = null } }
}

@Composable
private fun CellularDialog(r: MapsHub.Region, close: () -> Unit) {
    AlertDialog(onDismissRequest = close, title = { Text("用流量下载？") }, text = { Text("${r.name} 地图 ${r.d.totalBytes / 1_000_000} MB，会用掉这么多流量。") },
        confirmButton = { TextButton(onClick = { MapsHub.send(r.name, MapDownload.Event.AllowCellular); close() }) { Text("用流量下载", color = or.ink) } },
        dismissButton = { TextButton(onClick = close) { Text("等 Wi-Fi", color = or.ink) } })
}

private fun fraction(d: MapDownload) = if (d.totalBytes > 0) d.doneBytes.toFloat() / d.totalBytes else 0f

/** 一个省：前置块（下载、发送中是环形进度），副标题一句状态，尾部只有主操作；点整行进详情 */
@Composable
private fun RegionRow(r: MapsHub.Region, deviceUp: Boolean, onCellular: () -> Unit, onOpen: () -> Unit) {
    val d = r.d
    val mb = d.totalBytes / 1_000_000
    val done = d.doneBytes / 1_000_000
    val frac = fraction(d)
    val sub = when (d.state) {
        MS.NOT_DOWNLOADED -> "$mb MB"
        MS.WAITING_WIFI -> "等待 Wi-Fi · $mb MB"
        MS.DOWNLOADING -> "下载中 $done / $mb MB"
        MS.PAUSED -> "已暂停 $done / $mb MB"
        MS.VERIFYING -> "正在核对文件"
        MS.ON_PHONE -> "手机上 · $mb MB"
        MS.SENDING -> "发到码表 $done / $mb MB"
        MS.INSTALLING -> "码表正在核对"
        MS.ON_DEVICE -> "码表上 · $mb MB"
        MS.FAILED -> failText(d.failure)
        MS.OUTDATED -> "有新版本 · $mb MB"
    }
    val leading: @Composable () -> Unit = when (d.state) {
        MS.DOWNLOADING, MS.SENDING -> { { ProgressRing(frac, size = 40.dp, stroke = 4.dp) { RingPercent(frac) } } }
        MS.PAUSED -> { { ProgressRing(frac, size = 40.dp, stroke = 4.dp, color = or.ink2) { RingPercent(frac) } } }
        MS.VERIFYING, MS.INSTALLING -> { { ProgressRing(null, size = 40.dp, stroke = 3.dp) } }
        MS.ON_DEVICE -> { { IconBox(OrIcons.Device, tint = or.ok) } }
        MS.ON_PHONE -> { { IconBox(OrIcons.Phone) } }
        else -> { { IconBox(OrIcons.Map, tint = if (d.state == MS.FAILED) or.err else or.ink) } }
    }
    ListRow(r.name, subtitle = sub, subtitleColor = if (d.state == MS.FAILED) or.err else or.ink2, leading = leading, onClick = onOpen) {
        PrimaryAction(r, deviceUp, onCellular, icon = true)
    }
}

/**
 * 每个状态的主操作（列表行尾部和详情页共用）：下载、更新、用流量、暂停、继续、发到码表、重试。
 * 核对中、安装中、发送中没有主操作（取消在详情页）。删除不在这里，只在详情页。
 */
@Composable
private fun PrimaryAction(r: MapsHub.Region, deviceUp: Boolean, onCellular: () -> Unit, icon: Boolean) {
    fun go(e: MapDownload.Event) = MapsHub.send(r.name, e)
    @Composable fun Act(i: ImageVector, label: String, kind: ButtonKind = ButtonKind.TONAL, enabled: Boolean = true, onClick: () -> Unit) =
        if (icon) IconAction(i, label, onClick, kind = kind, enabled = enabled) else ActionButton(label, onClick, Modifier.fillMaxWidth(), icon = i, kind = kind, enabled = enabled, large = true)
    when (r.d.state) {
        MS.NOT_DOWNLOADED -> Act(OrIcons.Download, "下载", if (icon) ButtonKind.TONAL else ButtonKind.STRONG) { go(MapDownload.Event.Download(wifi = true)) }
        MS.OUTDATED -> Act(OrIcons.Refresh, "更新") { go(MapDownload.Event.Download(wifi = true)) }
        MS.WAITING_WIFI -> ActionButton("用流量", onCellular, kind = ButtonKind.TONAL)
        MS.DOWNLOADING -> Act(OrIcons.Pause, "暂停") { go(MapDownload.Event.Pause) }
        MS.PAUSED -> Act(OrIcons.Play, "继续") { go(MapDownload.Event.Resume(wifi = true)) }
        MS.ON_PHONE -> Act(OrIcons.SendToDevice, "发到码表", ButtonKind.ROAD, enabled = deviceUp) { go(MapDownload.Event.Send(deviceUp)) }
        MS.FAILED -> Act(OrIcons.Refresh, "重试") { go(MapDownload.Event.Retry) }
        MS.ON_DEVICE -> if (icon) StatusBadge("已装", Tone.OK, icon = OrIcons.Check)
        MS.SENDING, MS.VERIFYING, MS.INSTALLING -> Unit
    }
}

/** 手机上这份文件的状态 */
@Composable
private fun PhoneBadge(d: MapDownload) = when {
    d.state == MS.OUTDATED -> StatusBadge("有新版本", Tone.WARN, icon = OrIcons.Refresh)
    d.state == MS.DOWNLOADING -> StatusBadge("下载中 ${(fraction(d) * 100).toInt()}%", Tone.INFO, icon = OrIcons.Download)
    d.state == MS.PAUSED -> StatusBadge("已暂停 ${(fraction(d) * 100).toInt()}%", Tone.NEUTRAL, icon = OrIcons.Pause)
    d.state == MS.WAITING_WIFI -> StatusBadge("等待 Wi-Fi", Tone.NEUTRAL)
    d.state == MS.VERIFYING -> StatusBadge("核对中", Tone.INFO, icon = OrIcons.Sync)
    d.onPhone -> StatusBadge("已下载", Tone.OK, icon = OrIcons.Check)
    d.state == MS.FAILED -> StatusBadge("失败", Tone.ERROR, icon = OrIcons.Error)
    else -> StatusBadge("没有", Tone.NEUTRAL)
}

/** 码表上的状态 */
@Composable
private fun DeviceBadge(d: MapDownload) = when (d.state) {
    MS.ON_DEVICE -> StatusBadge("已装", Tone.OK, icon = OrIcons.Check)
    MS.SENDING -> StatusBadge("发送中 ${(fraction(d) * 100).toInt()}%", Tone.INFO, icon = OrIcons.SendToDevice)
    MS.INSTALLING -> StatusBadge("码表核对中", Tone.INFO, icon = OrIcons.Sync)
    MS.OUTDATED -> StatusBadge("有新版本", Tone.WARN, icon = OrIcons.Refresh)
    else -> StatusBadge("没有", Tone.NEUTRAL)
}

/**
 * 省份详情：大小、版本日期、手机和码表上各自的状态，「更新」「发到码表」两个操作；取消和删除在最下面的「删除」组里，
 * 和其他操作隔开（AGENTS「易用性」：破坏性操作不和它的建设性对偶相邻），每个删除都二次确认并写明影响范围。
 * 按钮能不能点直接问状态机（`on(事件)` 是否被接受），不另写一份规则。
 */
@Composable
fun MapRegionScreen(nav: Nav, name: String) {
    val regions by MapsHub.regions.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val r = regions.firstOrNull { it.name == name } ?: return nav.back()
    val d = r.d
    val up = link.session == Session.State.READY
    val mb = d.totalBytes / 1_000_000
    var cellular by remember { mutableStateOf(false) }
    var deleting by remember { mutableStateOf<MapDownload.Event?>(null) }
    fun ok(e: MapDownload.Event) = d.on(e) is Step.Ok
    fun go(e: MapDownload.Event) = MapsHub.send(name, e)
    SubPage(name, nav::back) {
        TileGrid(listOf(Stat("$mb", "MB", "大小", OrIcons.Storage), Stat(r.version, "", "版本", OrIcons.Schedule)), size = TileSize.S)
        SectionCard("状态") {
            ListRow("手机上", icon = OrIcons.Phone) { PhoneBadge(d) }
            ListRow("码表上", icon = OrIcons.Device, iconTint = if (d.state == MS.ON_DEVICE) or.ok else or.ink) { DeviceBadge(d) }
            if (d.state in setOf(MS.DOWNLOADING, MS.PAUSED, MS.SENDING)) ProgressBar(fraction(d), Modifier.padding(vertical = 10.dp), color = if (d.state == MS.PAUSED) or.ink2 else or.ink)
            if (d.state == MS.FAILED) Note(failText(d.failure), icon = OrIcons.Error, color = or.err)
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            ActionButton("更新", { go(MapDownload.Event.Download(wifi = true)) }, Modifier.weight(1f), icon = OrIcons.Refresh, kind = ButtonKind.TONAL,
                enabled = d.state == MS.OUTDATED, large = true)
            ActionButton("发到码表", { go(MapDownload.Event.Send(up)) }, Modifier.weight(1f), icon = OrIcons.SendToDevice, kind = ButtonKind.ROAD,
                enabled = ok(MapDownload.Event.Send(up)), large = true)
        }
        // 其他状态的主操作（下载、暂停、继续、用流量、重试）；「更新」「发到码表」上面已经有了
        if (d.state in setOf(MS.NOT_DOWNLOADED, MS.WAITING_WIFI, MS.DOWNLOADING, MS.PAUSED, MS.FAILED))
            PrimaryAction(r, up, onCellular = { cellular = true }, icon = false)
        when {
            d.state == MS.ON_PHONE && !up -> Note("码表连上后才能发送", icon = OrIcons.Bluetooth)
            d.state == MS.ON_DEVICE && d.onPhone -> Note("码表上已经装好，手机上的副本可以删掉", icon = OrIcons.Check)
        }
        val canCancel = ok(MapDownload.Event.Cancel)
        val phone = ok(MapDownload.Event.DeleteFromPhone)
        val device = ok(MapDownload.Event.DeleteFromDevice)
        if (canCancel || phone || device) SectionCard("删除", Modifier.padding(top = 24.dp)) {
            Column(Modifier.padding(vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                if (canCancel) ActionButton(if (d.state == MS.SENDING) "取消发送" else "取消下载", { go(MapDownload.Event.Cancel) }, Modifier.fillMaxWidth(),
                    icon = OrIcons.Close, kind = ButtonKind.OUTLINE)
                if (phone) ActionButton("从手机删除", { deleting = MapDownload.Event.DeleteFromPhone }, Modifier.fillMaxWidth(), icon = OrIcons.Phone, kind = ButtonKind.DANGER)
                if (device) ActionButton("从码表删除", { deleting = MapDownload.Event.DeleteFromDevice }, Modifier.fillMaxWidth(), icon = OrIcons.Device, kind = ButtonKind.DANGER)
            }
        }
        DemoTag()
    }
    if (cellular) CellularDialog(r) { cellular = false }
    deleting?.let { e ->
        val fromPhone = e == MapDownload.Event.DeleteFromPhone
        AlertDialog(onDismissRequest = { deleting = null },
            icon = { androidx.compose.material3.Icon(OrIcons.Delete, null) },
            title = { Text(if (fromPhone) "从手机删除「$name」？" else "从码表删除「$name」？") },
            text = { Text(deleteScope(fromPhone, d, mb)) },
            confirmButton = { TextButton(onClick = { go(e); deleting = null }) { Text("删除", color = or.err) } },
            dismissButton = { TextButton(onClick = { deleting = null }) { Text("取消", color = or.ink) } })
    }
}

/** 删除的影响范围：删一边时另一边怎样，以后要用要做什么 */
internal fun deleteScope(fromPhone: Boolean, d: MapDownload, mb: Long) = when {
    fromPhone && d.state == MS.ON_DEVICE -> "只从手机删除，码表上的不受影响。"
    fromPhone -> "只从手机删除。码表上没有装这份地图，以后要用需要重新下载（$mb MB）。"
    d.onPhone -> "只从码表删除，手机上的副本还在，可以再发到码表。"
    else -> "只从码表删除。手机上没有副本，以后要用需要重新下载（$mb MB）。"
}

private fun failText(f: MapDownload.Failure?) = when (f) {
    MapDownload.Failure.NO_NETWORK -> "失败：没有网络"
    MapDownload.Failure.PHONE_FULL -> "失败：手机空间不够"
    MapDownload.Failure.CORRUPT -> "失败：文件损坏"
    MapDownload.Failure.FIRMWARE_TOO_OLD -> "失败：码表固件太旧"
    MapDownload.Failure.DEVICE_FULL -> "失败：码表存储已满"
    MapDownload.Failure.DEVICE_REJECTED -> "失败：码表核对没通过"
    null -> "失败"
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
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            PAGES.forEachIndexed { i, f ->
                Column(Modifier.weight(1f).clip(RoundedCornerShape(or.radius)).clickable { sel = i }
                    .border(2.dp, if (i == sel) or.ink else or.bg, RoundedCornerShape(or.radius)).padding(4.dp),
                    horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    Screen(f, Modifier.fillMaxWidth().aspectRatio(240f / 296f), small = true)
                    Text("${i + 1}", style = Numeric, fontSize = 13.sp, color = if (i == sel) or.ink else or.ink2, fontWeight = if (i == sel) FontWeight.Bold else FontWeight.Normal)
                }
            }
        }
        Screen(PAGES[sel], Modifier.fillMaxWidth(.72f).aspectRatio(240f / 296f).align(Alignment.CenterHorizontally), small = false)
        SectionCard("格数") {
            SegmentedChoice(listOf(1, 2, 3, 4, 5, 6, 8, 10).map { Choice(it, "$it") }, PAGES[sel].size, Modifier.padding(vertical = 12.dp)) {}
        }
        Note("格子里的字段在码表上也能改：快捷菜单 › 编辑本页")
        DemoTag()
    }
}

/** 码表数据页缩略：白底黑字，格线 2 单位（ui.md 6.1），不随 App 深浅色变（码表自己有白天 / 夜间） */
@Composable
private fun Screen(fields: List<Pair<String, String>>, modifier: Modifier, small: Boolean) {
    val two = fields.size >= 6
    val rows = if (two) fields.chunked(2) else fields.map { listOf(it) }
    Column(modifier.clip(RoundedCornerShape(4.dp)).background(DeviceScreen.line).padding(1.dp), verticalArrangement = Arrangement.spacedBy(1.dp)) {
        rows.forEach { row ->
            Row(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(1.dp)) {
                row.forEach { (n, _) ->
                    Column(Modifier.weight(1f).fillMaxSize().background(DeviceScreen.bg).padding(if (small) 2.dp else 6.dp)) {
                        Text(n, fontSize = if (small) 6.sp else 12.sp, color = DeviceScreen.ink2, maxLines = 1)
                        Box(Modifier.fillMaxSize(), Alignment.Center) { Text("88", style = Numeric, fontSize = if (small) 10.sp else if (two) 24.sp else 32.sp, color = DeviceScreen.ink) }
                    }
                }
            }
        }
    }
}

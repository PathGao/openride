package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.light.LightConfig
import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.core.settings.Drivetrains
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.link.Drivetrain
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.KeyAction
import io.github.pathgao.openride.link.LightData
import io.github.pathgao.openride.link.Sensor
import io.github.pathgao.openride.link.SensorAction
import io.github.pathgao.openride.link.SensorCommand
import io.github.pathgao.openride.link.SensorList
import io.github.pathgao.openride.link.SensorTransport
import io.github.pathgao.openride.link.SensorType
import io.github.pathgao.openride.link.Settings

/**
 * 码表设置页（ANDROID 第 3 节「设置页只发 SetSettings」）。显示的永远是码表推来的 Settings，
 * 改动只带改了的字段发出去，界面等码表回的那份再变（§13.9）。等回复期间整页不可改。
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun SettingsScreen(light: LightConfig?) {
    val ctx = LocalContext.current
    val st by LinkHub.state.collectAsStateWithLifecycle()
    val voiceNote by LinkHub.voiceNote.collectAsStateWithLifecycle()
    val s = st.settings
    val editable = st.has(Feature.FEATURE_SETTINGS) && s != null && !st.saving
    fun save(b: Settings.Builder.() -> Unit) = LinkHub.setSettings(Settings.newBuilder().apply(b).build())

    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 16.dp, vertical = 12.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Section("码表") {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                val ok = st.session == Session.State.READY
                Box(Modifier.size(10.dp).background(if (ok) MaterialTheme.colorScheme.secondary else MaterialTheme.colorScheme.outline, CircleShape))
                Text(connection(st), style = MaterialTheme.typography.bodyLarge)
            }
            if (LinkHub.demoAvailable) {
                if (st.session == Session.State.DISCONNECTED && s == null) Button(onClick = { LinkHub.startDemo(ctx) }, colors = accentButtonColors()) { Text("连接演示码表") }
                else OutlinedButton(onClick = { LinkHub.stopDemo() }) { Text("断开演示码表") }
            }
            st.settingsResult?.let {
                Text(when (it) {
                    LinkClient.SettingsResult.SAVED -> "已保存到码表"
                    LinkClient.SettingsResult.CONFLICT -> "码表上的设置刚改过，已显示码表上的最新值，请重新修改"
                    LinkClient.SettingsResult.FAILED -> "没有保存：码表没有回复"
                }, color = if (it == LinkClient.SettingsResult.SAVED) MaterialTheme.colorScheme.onSurfaceVariant else MaterialTheme.colorScheme.error)
            }
            if (s != null && !st.has(Feature.FEATURE_SETTINGS)) Text("码表未连接，下面是上次读到的设置，连上后才能修改", color = MaterialTheme.colorScheme.error)
        }

        Section("导航语音") {
            if (s == null) {
                Hint("没有连接码表时，导航语音由手机播放")
            } else {
                Toggle("导航语音播报", s.voicePrompts, editable) { save { voicePrompts = it } }
                Toggle("提示音", s.sound, editable) { save { sound = it } }
                Text("扬声器音量 ${s.volumePercent}%")
                var vol by remember(s.volumePercent) { mutableFloatStateOf(s.volumePercent.toFloat()) }
                Slider(vol, { vol = it }, enabled = editable, valueRange = 0f..100f, steps = 9,
                    onValueChangeFinished = { save { volumePercent = vol.toInt() } })
            }
            OutlinedButton(onClick = { LinkHub.navText(PREVIEW_TEXT) }) { Text("试听导航语音") }
            voiceNote?.let { Hint(it) }
        }

        if (s == null) {
            Hint("连上码表后显示其余设置")
            return@Column
        }

        if (st.device?.featuresList?.contains(Feature.FEATURE_LIGHT_EDGE) == true && light != null) Section("光边") {
            Text("中区显示", style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)
            LIGHT_DATA.forEach { (v, label) -> Choice(label, s.lightData == v, editable) { save { lightData = v } } }
            val kind = when (s.lightData) {
                LightData.LIGHT_DATA_HR_ZONE -> light.hrZones to s.lightZoneColors.hrRgbList
                LightData.LIGHT_DATA_POWER_ZONE -> light.powerZones to s.lightZoneColors.powerRgbList
                else -> null
            }
            kind?.let { (defaults, custom) ->
                Text("区间颜色", style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)
                val zones = light.zones(defaults, custom)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    zones.forEachIndexed { i, rgb ->
                        ZoneColor("Z${i + 1}", rgb, light, editable) { picked ->
                            val next = zones.toMutableList().also { it[i] = picked }
                            // light_zone_colors 有值即整体替换，另一种区间的自定义色原样带上
                            val c = s.lightZoneColors.toBuilder()
                            if (s.lightData == LightData.LIGHT_DATA_HR_ZONE) c.clearHrRgb().addAllHrRgb(next) else c.clearPowerRgb().addAllPowerRgb(next)
                            save { lightZoneColors = c.build() }
                        }
                    }
                }
                TextButton(enabled = editable && custom.isNotEmpty(), onClick = {
                    val c = s.lightZoneColors.toBuilder()
                    if (s.lightData == LightData.LIGHT_DATA_HR_ZONE) c.clearHrRgb() else c.clearPowerRgb()
                    save { lightZoneColors = c.build() }
                }) { Text("恢复默认颜色") }
            }
            Toggle("只在提醒时亮", s.lightAlertsOnly, editable) { save { lightAlertsOnly = it } }
            Hint("打开后不显示数据色和记录、定位状态，只在转向、来车、换挡建议等提醒时亮")
        }

        Section("自定义键（左侧）") {
            KeyChoice("短按", s.key5Short, editable) { save { key5Short = it } }
            KeyChoice("双击", s.key5Double, editable) { save { key5Double = it } }
            KeyChoice("长按", s.key5Long, editable) { save { key5Long = it } }
        }

        if (st.device?.featuresList?.contains(Feature.FEATURE_SHIFT_ADVICE) == true) Section("变速") {
            val di2 = st.sensors?.sensorsList.orEmpty().any { it.type == SensorType.SENSOR_SHIFTING && it.paired }
            Hint(if (di2) "已配对电子变速：档位直接读取，下面的齿比不用填" else "机械变速：按下面的齿比从速度和踏频推算档位")
            DrivetrainEditor(s, editable) { save { drivetrain = it } }
            SensorPicker("电子变速", SensorType.SENSOR_SHIFTING, st.sensors, st.has(Feature.FEATURE_SENSORS))
        }

        if (st.device?.featuresList?.contains(Feature.FEATURE_SENSORS) == true) Section("雷达") {
            Hint("ANT+ 雷达和 Garmin Varia 蓝牙雷达都能用。同一个雷达两种方式都搜到时，配对其中一个")
            SensorPicker("雷达", SensorType.SENSOR_RADAR, st.sensors, st.has(Feature.FEATURE_SENSORS))
        }
    }
}

@Composable
private fun Hint(text: String) = Text(text, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)

private const val PREVIEW_TEXT = "前方 200 米右转，进入滨江路"

private val LIGHT_DATA = listOf(
    LightData.LIGHT_DATA_OFF to "不显示",
    LightData.LIGHT_DATA_HR_ZONE to "心率区间",
    LightData.LIGHT_DATA_POWER_ZONE to "功率区间",
    LightData.LIGHT_DATA_TARGET_POWER to "目标功率（骑行模型）",
)

/** 和 ui.md 第 4 节 K5 一栏的叫法一致 */
private val KEY_ACTIONS = listOf(
    KeyAction.KEY_ACTION_NONE to "不分配",
    KeyAction.KEY_ACTION_LAP to "计圈",
    KeyAction.KEY_ACTION_MAP_PAGE to "切到地图页",
    KeyAction.KEY_ACTION_ZOOM to "地图缩放",
    KeyAction.KEY_ACTION_BACKLIGHT to "背光",
    KeyAction.KEY_ACTION_MARK to "打标记",
    KeyAction.KEY_ACTION_PLUGIN to "插件动作",
    KeyAction.KEY_ACTION_BELL to "电子车铃",
)

/** light-animations.json 调色板的颜色名，和 design/light.md 第 3 节的叫法一致 */
private val COLOR_NAMES = mapOf(
    "white" to "白", "amber" to "琥珀", "gold" to "金", "orange" to "橙", "yellow" to "黄", "green" to "绿",
    "teal" to "青绿", "cyan" to "青", "blue" to "蓝", "purple" to "紫", "magenta" to "洋红", "red" to "红",
)

private fun connection(st: LinkClient.State) = when (st.session) {
    Session.State.DISCONNECTED -> "未连接码表"
    Session.State.SECURING, Session.State.SUBSCRIBING, Session.State.HELLO_SENT -> "正在连接码表…"
    Session.State.READY -> "已连接码表（固件 ${st.device?.fwVersion.orEmpty()}）"
    Session.State.OTA_ONLY -> "码表固件太旧，只能升级固件"
    Session.State.NEED_PAIRING -> "需要在码表上重新配对"
}

@Composable
private fun Toggle(label: String, on: Boolean, enabled: Boolean, set: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.weight(1f))
        Switch(on, set, enabled = enabled)
    }
}

@Composable
private fun Choice(label: String, selected: Boolean, enabled: Boolean, pick: () -> Unit) {
    Row(Modifier.fillMaxWidth().clickable(enabled = enabled && !selected, onClick = pick), verticalAlignment = Alignment.CenterVertically) {
        RadioButton(selected, onClick = null, enabled = enabled); Text(label)
    }
}

@Composable
private fun KeyChoice(label: String, value: KeyAction, enabled: Boolean, set: (KeyAction) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.weight(1f))
        Box {
            OutlinedButton(enabled = enabled, onClick = { open = true }) { Text(KEY_ACTIONS.firstOrNull { it.first == value }?.second ?: "其他动作") }
            DropdownMenu(open, { open = false }) {
                KEY_ACTIONS.forEach { (v, l) -> DropdownMenuItem({ Text(l) }, onClick = { open = false; if (v != value) set(v) }) }
            }
        }
    }
}

@Composable
private fun ZoneColor(zone: String, rgb: Int, light: LightConfig, enabled: Boolean, pick: (Int) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        Column(Modifier.clickable(enabled = enabled) { open = true }.padding(4.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            Swatch(rgb)
            Text(zone, style = MaterialTheme.typography.bodySmall)
        }
        DropdownMenu(open, { open = false }) {
            light.palette.forEach { (name, c) ->
                DropdownMenuItem({ Text(COLOR_NAMES[name] ?: name) }, leadingIcon = { Swatch(c) }, onClick = { open = false; if (c != rgb) pick(c) })
            }
        }
    }
}

@Composable
private fun Swatch(rgb: Int) {
    Box(Modifier.size(28.dp).background(Color(0xFF000000 or rgb.toLong()), CircleShape).border(1.dp, MaterialTheme.colorScheme.outline, CircleShape))
}

@Composable
private fun DrivetrainEditor(s: Settings, enabled: Boolean, save: (Drivetrain) -> Unit) {
    var front by remember(s.drivetrain) { mutableStateOf(Drivetrains.format(s.drivetrain.chainringsList)) }
    var rear by remember(s.drivetrain) { mutableStateOf(Drivetrains.format(s.drivetrain.cogsList)) }
    var error by remember { mutableStateOf<String?>(null) }
    OutlinedTextField(front, { front = it }, Modifier.fillMaxWidth(), enabled = enabled, label = { Text("牙盘齿数，如 50, 34") })
    OutlinedTextField(rear, { rear = it }, Modifier.fillMaxWidth(), enabled = enabled, label = { Text("飞轮齿数，如 11, 12, 13, 14, 15, 17, 19, 21, 24, 28") })
    error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
    Button(enabled = enabled, colors = accentButtonColors(), onClick = {
        when (val p = Drivetrains.parse(front, rear)) {
            is Drivetrains.Parsed.Ok -> { error = null; save(p.drivetrain) }
            is Drivetrains.Parsed.Error -> error = p.message
        }
    }) { Text("保存齿比") }
}

/** 码表是中心，手机只遥控（PROTOCOL §13.7）：搜索、配对、忘记都发 SensorCommand，列表以码表回的 SensorList 为准 */
@Composable
private fun SensorPicker(what: String, type: SensorType, list: SensorList?, enabled: Boolean) {
    var forget by remember { mutableStateOf<Sensor?>(null) }
    val sensors = list?.sensorsList.orEmpty().filter { it.type == type }
    val scanning = list?.scanning == true
    fun cmd(a: SensorAction, s: Sensor? = null) = LinkHub.sensorCommand(SensorCommand.newBuilder().setAction(a).apply {
        s?.let { setAddress(it.address).setTransport(it.transport).setAntDeviceNumber(it.antDeviceNumber).setAntTransmissionType(it.antTransmissionType).setType(it.type) }
    }.build())

    if (sensors.isEmpty()) Text(if (scanning) "正在搜索，没有找到$what" else "没有配对的$what")
    sensors.forEach { s ->
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            val via = if (s.transport == SensorTransport.SENSOR_TRANSPORT_ANT) "ANT+" else "蓝牙"
            Text("${s.name.ifEmpty { "未命名$what" }}（$via）${if (s.paired) "，已配对" else ""}", Modifier.weight(1f))
            if (s.paired) TextButton(enabled = enabled, onClick = { forget = s }) { Text("忘记") }
            else OutlinedButton(enabled = enabled, onClick = { cmd(SensorAction.SENSOR_PAIR, s) }) { Text("配对") }
        }
    }
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        if (scanning) OutlinedButton(enabled = enabled, onClick = { cmd(SensorAction.SENSOR_SCAN_STOP); cmd(SensorAction.SENSOR_LIST) }) { Text("停止搜索") }
        else OutlinedButton(enabled = enabled, onClick = { cmd(SensorAction.SENSOR_SCAN_START) }) { Text("搜索$what") }
    }
    forget?.let { s ->
        AlertDialog(
            onDismissRequest = { forget = null },
            title = { Text("忘记「${s.name.ifEmpty { what }}」？") },
            text = { Text("码表会断开它，以后要重新搜索配对") },
            confirmButton = { TextButton(onClick = { forget = null; cmd(SensorAction.SENSOR_FORGET, s) }) { Text("忘记") } },
            dismissButton = { TextButton(onClick = { forget = null }) { Text("取消") } },
        )
    }
}

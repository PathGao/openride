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
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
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
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.light.LightConfig
import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.settings.Drivetrains
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.link.Drivetrain
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.KeyAction
import io.github.pathgao.openride.link.LightData
import io.github.pathgao.openride.link.SensorType
import io.github.pathgao.openride.link.Settings
import io.github.pathgao.openride.ui.components.ActionButton
import io.github.pathgao.openride.ui.components.Banner
import io.github.pathgao.openride.ui.components.BannerKind
import io.github.pathgao.openride.ui.components.ButtonKind
import io.github.pathgao.openride.ui.components.Choice
import io.github.pathgao.openride.ui.components.ChoiceChips
import io.github.pathgao.openride.ui.components.ListRow
import io.github.pathgao.openride.ui.components.Note
import io.github.pathgao.openride.ui.components.SectionCard
import androidx.compose.ui.graphics.vector.ImageVector

/** 码表设置的几组，各自从「码表」标签进入（docs/design/app.md F8） */
enum class SettingsPart(val title: String) { LIGHT("光边"), SOUND("导航语音与提示音"), KEYS("自定义键"), GEARS("变速") }

/**
 * 码表设置（ANDROID 第 3 节「设置页只发 SetSettings」）。显示的永远是码表推来的 Settings，
 * 改动只带改了的字段发出去，界面等码表回的那份再变（§13.9）。等回复期间整组不可改。
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun SettingsScreen(light: LightConfig?, part: SettingsPart) {
    val st by LinkHub.state.collectAsStateWithLifecycle()
    val voiceNote by LinkHub.voiceNote.collectAsStateWithLifecycle()
    val s = st.settings
    val editable = st.has(Feature.FEATURE_SETTINGS) && s != null && !st.saving
    fun save(b: Settings.Builder.() -> Unit) = LinkHub.setSettings(Settings.newBuilder().apply(b).build())

    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(16.dp)) {
        when (st.settingsResult) {
            LinkClient.SettingsResult.SAVED -> io.github.pathgao.openride.ui.components.StatusBadge("已保存到码表", io.github.pathgao.openride.ui.components.Tone.OK, icon = OrIcons.Check)
            LinkClient.SettingsResult.CONFLICT -> Banner("码表上的设置刚改过，已显示最新值，请重新修改", BannerKind.WARN)
            LinkClient.SettingsResult.FAILED -> Banner("没有保存：码表没有回复", BannerKind.ERROR)
            null -> Unit
        }
        if (s != null && !st.has(Feature.FEATURE_SETTINGS)) Banner("码表未连接，下面是上次读到的设置，连上后才能修改", BannerKind.INFO)

        if (part == SettingsPart.SOUND) SectionCard("导航语音") {
            if (s == null) {
                Note("没有连接码表时，导航语音由手机播放", icon = OrIcons.Phone)
            } else {
                Toggle("导航语音播报", OrIcons.Navigation, s.voicePrompts, editable) { save { voicePrompts = it } }
                Toggle("提示音", OrIcons.Sound, s.sound, editable) { save { sound = it } }
                ListRow("扬声器音量", icon = OrIcons.Sound) { io.github.pathgao.openride.ui.components.RowValue("${s.volumePercent}%") }
                var vol by remember(s.volumePercent) { mutableFloatStateOf(s.volumePercent.toFloat()) }
                Slider(vol, { vol = it }, enabled = editable, valueRange = 0f..100f, steps = 9,
                    onValueChangeFinished = { save { volumePercent = vol.toInt() } })
            }
            ActionButton("试听导航语音", { LinkHub.navText(PREVIEW_TEXT) }, Modifier.padding(vertical = 8.dp), icon = OrIcons.Play, kind = ButtonKind.TONAL)
            voiceNote?.let { Note(it, icon = OrIcons.Code) }
        }

        if (s == null) {
            if (part != SettingsPart.SOUND) Note("连上码表后才能看到和修改", icon = OrIcons.Device)
            return@Column
        }

        if (part == SettingsPart.LIGHT && st.device?.featuresList?.contains(Feature.FEATURE_LIGHT_EDGE) != true) Note("这台码表没有光边")
        if (part == SettingsPart.LIGHT && st.device?.featuresList?.contains(Feature.FEATURE_LIGHT_EDGE) == true && light != null) SectionCard("中区显示") {
            ChoiceChips(LIGHT_DATA.map { (v, label) -> Choice(v, label, lightIcon(v)) }, s.lightData, Modifier.padding(vertical = 12.dp), editable) { v -> save { lightData = v } }
            val kind = when (s.lightData) {
                LightData.LIGHT_DATA_HR_ZONE -> light.hrZones to s.lightZoneColors.hrRgbList
                LightData.LIGHT_DATA_POWER_ZONE -> light.powerZones to s.lightZoneColors.powerRgbList
                else -> null
            }
            kind?.let { (defaults, custom) ->
                Text("区间颜色（只改光边，不改屏）", style = MaterialTheme.typography.labelMedium, color = or.ink2)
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
                TextButton(enabled = editable && custom.isNotEmpty(), modifier = Modifier.heightIn(min = 48.dp), onClick = {
                    val c = s.lightZoneColors.toBuilder()
                    if (s.lightData == LightData.LIGHT_DATA_HR_ZONE) c.clearHrRgb() else c.clearPowerRgb()
                    save { lightZoneColors = c.build() }
                }) { Text("恢复默认颜色") }
            }
            Toggle("只在提醒时亮", OrIcons.Warning, s.lightAlertsOnly, editable, "转向、来车、换挡建议时才亮") { save { lightAlertsOnly = it } }
        }

        if (part == SettingsPart.KEYS) SectionCard("左侧自定义键") {
            KeyChoice("短按", s.key5Short, editable) { save { key5Short = it } }
            KeyChoice("双击", s.key5Double, editable) { save { key5Double = it } }
            KeyChoice("长按", s.key5Long, editable) { save { key5Long = it } }
        }

        if (part == SettingsPart.GEARS && st.device?.featuresList?.contains(Feature.FEATURE_SHIFT_ADVICE) != true) Note("这台码表的固件不支持换挡建议")
        if (part == SettingsPart.GEARS && st.device?.featuresList?.contains(Feature.FEATURE_SHIFT_ADVICE) == true) SectionCard("齿比") {
            val di2 = st.sensors?.sensorsList.orEmpty().any { it.type == SensorType.SENSOR_SHIFTING && it.paired }
            Note(if (di2) "已配对电子变速：档位直接读取，下面的齿比不用填" else "机械变速：按下面的齿比从速度和踏频推算档位", icon = OrIcons.Gears)
            DrivetrainEditor(s, editable) { save { drivetrain = it } }
            Note("电子变速在「码表 › 传感器」里配对")
        }

    }
}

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

@Composable
private fun Toggle(label: String, icon: ImageVector, on: Boolean, enabled: Boolean, sub: String? = null, set: (Boolean) -> Unit) {
    ListRow(label, icon = icon, subtitle = sub, enabled = enabled) { Switch(on, set, enabled = enabled) }
}

private fun lightIcon(v: LightData): ImageVector = when (v) {
    LightData.LIGHT_DATA_HR_ZONE -> OrIcons.Heart
    LightData.LIGHT_DATA_POWER_ZONE -> OrIcons.Power
    LightData.LIGHT_DATA_TARGET_POWER -> OrIcons.Speed
    else -> OrIcons.Block
}

@Composable
private fun KeyChoice(label: String, value: KeyAction, enabled: Boolean, set: (KeyAction) -> Unit) {
    var open by remember { mutableStateOf(false) }
    ListRow(label, icon = OrIcons.Keys, enabled = enabled) {
        Box {
            ActionButton(KEY_ACTIONS.firstOrNull { it.first == value }?.second ?: "其他动作", { open = true }, kind = ButtonKind.TONAL, enabled = enabled)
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
    Button(enabled = enabled, colors = strongButtonColors(), onClick = {
        when (val p = Drivetrains.parse(front, rear)) {
            is Drivetrains.Parsed.Ok -> { error = null; save(p.drivetrain) }
            is Drivetrains.Parsed.Error -> error = p.message
        }
    }) { Text("保存齿比") }
}

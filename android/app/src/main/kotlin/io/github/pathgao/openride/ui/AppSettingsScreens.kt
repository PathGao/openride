package io.github.pathgao.openride.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.BuildConfig
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.PluginsHub
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.Settings
import io.github.pathgao.openride.link.UnitSystem
import io.github.pathgao.openride.ui.components.Choice
import io.github.pathgao.openride.ui.components.ListRow
import io.github.pathgao.openride.ui.components.Note
import io.github.pathgao.openride.ui.components.ProgressBar
import io.github.pathgao.openride.ui.components.RowValue
import io.github.pathgao.openride.ui.components.SectionCard
import io.github.pathgao.openride.ui.components.SegmentedChoice
import io.github.pathgao.openride.ui.components.Stat
import io.github.pathgao.openride.ui.components.glow
import io.github.pathgao.openride.ui.components.StatusBadge
import io.github.pathgao.openride.ui.components.TileGrid
import io.github.pathgao.openride.ui.components.TileSize
import io.github.pathgao.openride.ui.components.Tone

/**
 * App 设置（首页右上角齿轮，docs/design/app.md F8）。单位、体重、FTP 存在码表 Settings 里（以码表为准），
 * 这里显示码表推来的值，改动走 SetSettings；账号、地图、插件是手机自己的。
 */
@Composable
fun AppSettingsScreen(nav: Nav) {
    val st by LinkHub.state.collectAsStateWithLifecycle()
    val plugins by PluginsHub.list.collectAsStateWithLifecycle()
    val s = st.settings
    val editable = st.has(Feature.FEATURE_SETTINGS) && s != null && !st.saving
    SubPage("设置", nav::back) {
        SectionCard("资料与单位") {
            if (s == null) Note("连上码表后显示。单位、体重、FTP 存在码表上", icon = OrIcons.Device)
            else {
                if (!editable) Note("码表未连接，下面是上次读到的值", icon = OrIcons.Offline)
                SegmentedChoice(listOf(Choice(UnitSystem.UNIT_METRIC, "公制 km"), Choice(UnitSystem.UNIT_IMPERIAL, "英制 mi")), s.units,
                    Modifier.padding(vertical = 8.dp), enabled = editable) { LinkHub.setSettings(Settings.newBuilder().setUnits(it).build()) }
                ListRow("体重", icon = OrIcons.Weight) { ProfileValue(if (s.userWeightG > 0) "%.1f kg".format(s.userWeightG / 1000.0) else null) }
                ListRow("FTP", icon = OrIcons.Power) { ProfileValue(if (s.userFtpW > 0) "${s.userFtpW} W" else null) }
                ListRow("最大心率", icon = OrIcons.Heart) { ProfileValue(if (s.userMaxHrBpm > 0) "${s.userMaxHrBpm} bpm" else null) }
            }
        }
        SectionCard("账号与同步") {
            ListRow("Strava", icon = OrIcons.Upload, subtitle = "自己注册的 Strava API 应用", onClick = {}) { StatusBadge("未连接", Tone.NEUTRAL, icon = OrIcons.Link) }
            ListRow("intervals.icu", icon = OrIcons.Upload, subtitle = "填个人 API Key", onClick = {}) { StatusBadge("未连接", Tone.NEUTRAL, icon = OrIcons.Link) }
            Note("骑行记录下载完后自动上传到已连接的平台", icon = OrIcons.Sync)
        }
        SectionCard("地图") {
            ListRow("默认地图", icon = OrIcons.Layers) { RowValue(if (BuildConfig.FLAVOR == "full") "高德" else "OSM") }
            if (BuildConfig.FLAVOR == "full") ListRow("高德 Key", icon = OrIcons.Key, subtitle = "高德算路和出图要用你自己申请的 Key", onClick = {}) { StatusBadge("未填", Tone.WARN) }
            ListRow("离线地图", icon = OrIcons.OfflineMap, onClick = { nav.open(Page.OfflineMaps) })
        }
        SectionCard("扩展") {
            ListRow("插件", icon = OrIcons.Plugin, onClick = { nav.open(Page.Plugins) }) { RowValue("${plugins.size} 个") }
            ListRow("AI 教练", icon = OrIcons.Coach, onClick = { nav.open(Page.Coach) })
        }
        SectionCard("开发者") {
            ListRow("录骑行数据", icon = OrIcons.Code, subtitle = "给固件模拟器回放", onClick = { nav.open(Page.Recorder) })
        }
        if (st.session != Session.State.READY && LinkHub.demoAvailable) Note("debug 包可以在「码表」标签连接演示码表", icon = OrIcons.Code)
    }
}

/** 资料项的值：没填时是「未填」徽章 */
@Composable
private fun ProfileValue(v: String?) = if (v != null) RowValue(v) else StatusBadge("未填", Tone.NEUTRAL)

/** AI 教练（F7）：手机端的个人化拟合、骑前计划、骑后解读（DESIGN 术语表） */
@Composable
fun CoachScreen(nav: Nav) {
    SubPage("AI 教练", nav::back) {
        TsbCard(6)
        TileGrid(listOf(Stat("58", "", "体能 CTL", OrIcons.Ascent), Stat("52", "", "疲劳 ATL", OrIcons.Timer), Stat("248", "W", "CP 估计", OrIcons.Power)), columns = 3, size = TileSize.S)
        Note("CP（临界功率）从近 90 天的最大平均功率曲线拟合，是下限。这些是经验模型，不是生理测量")
        SectionCard("数据来源") {
            ListRow("码表骑行记录", icon = OrIcons.Device) { StatusBadge("已用", Tone.OK, icon = OrIcons.Check) }
            ListRow("Health Connect", icon = OrIcons.Health, subtitle = "静息心率、HRV、睡眠、体重", onClick = {}) { StatusBadge("未授权", Tone.NEUTRAL) }
        }
        DemoTag()
    }
}

/**
 * 今天的状态（TSB = CTL − ATL）：大数字 + 刻度条（−30 到 +30，标出现在的位置）+ 一句建议。
 * 刻度条三段：疲劳（< −10）、适中、新鲜（> +5），做法同 TrainingPeaks 的 Form。
 */
@Composable
private fun TsbCard(tsb: Int) {
    SectionCard("今天") {
        Column(Modifier.padding(vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Text("%+d".format(tsb), style = Numeric.copy(shadow = glow()), fontSize = 48.sp, color = if (or.dark) or.road else or.ink)
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text("状态 TSB", fontSize = 13.sp, color = or.ink2)
                        StatusBadge(if (tsb > 5) "新鲜" else if (tsb < -10) "疲劳" else "适中", if (tsb < -10) Tone.WARN else Tone.OK)
                    }
                    Text("适合 1.5 小时 Z2 有氧", fontSize = 16.sp, color = or.ink, fontWeight = androidx.compose.ui.text.font.FontWeight.Medium)
                }
            }
            ProgressBar((tsb + 30) / 60f, color = or.ok, height = 8.dp)
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                listOf("−30 疲劳", "0", "+30 新鲜").forEach { Text(it, fontSize = 11.sp, color = or.ink2) }
            }
        }
    }
}

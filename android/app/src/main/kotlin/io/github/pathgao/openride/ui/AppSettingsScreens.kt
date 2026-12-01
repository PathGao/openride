package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.BuildConfig
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.hub.PluginsHub
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.Settings
import io.github.pathgao.openride.link.UnitSystem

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
        Section("资料与单位") {
            if (s == null) Hint("连上码表后显示。单位、体重、FTP 存在码表上")
            else {
                if (!editable) Hint("码表未连接，下面是上次读到的值")
                Segmented(listOf(UnitSystem.UNIT_METRIC to "公制 km", UnitSystem.UNIT_IMPERIAL to "英制 mi"), s.units, editable) {
                    LinkHub.setSettings(Settings.newBuilder().setUnits(it).build())
                }
                NavRow("体重", value = if (s.userWeightG > 0) "%.1f kg".format(s.userWeightG / 1000.0) else "未填", onClick = null)
                NavRow("FTP", value = if (s.userFtpW > 0) "${s.userFtpW} W" else "未填", onClick = null)
                NavRow("最大心率", value = if (s.userMaxHrBpm > 0) "${s.userMaxHrBpm} bpm" else "未填", onClick = null)
            }
        }
        Section("账号与同步") {
            NavRow("Strava", value = "未连接", sub = "用你自己注册的 Strava API 应用", onClick = {})
            NavRow("intervals.icu", value = "未连接", sub = "填个人 API Key", onClick = {})
            Hint("骑行记录从码表下载完后自动上传到已连接的平台")
        }
        Section("地图") {
            NavRow("默认地图", value = if (BuildConfig.FLAVOR == "full") "高德" else "OSM", onClick = null)
            if (BuildConfig.FLAVOR == "full") NavRow("高德 Key", value = "未填", sub = "高德算路和出图要用你自己申请的 Key", onClick = {})
            NavRow("离线地图", onClick = { nav.open(Page.OfflineMaps) })
        }
        Section("扩展") {
            NavRow("插件", value = "${plugins.size} 个", onClick = { nav.open(Page.Plugins) })
            NavRow("AI 教练", onClick = { nav.open(Page.Coach) })
        }
        Section("开发者") {
            NavRow("录骑行数据", sub = "录手机的定位、惯性和蓝牙传感器，给固件模拟器回放", onClick = { nav.open(Page.Recorder) })
        }
        if (st.session != Session.State.READY && LinkHub.demoAvailable) Hint("debug 包可以在「码表」标签连接演示码表")
    }
}

@Composable
fun <T> Segmented(options: List<Pair<T, String>>, value: T, enabled: Boolean, set: (T) -> Unit) {
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).background(or.block).padding(3.dp)) {
        options.forEach { (v, label) ->
            val on = v == value
            Box(Modifier.weight(1f).height(42.dp).clip(RoundedCornerShape(or.radius - 2.dp)).background(if (on) or.bg else or.block)
                .clickable(enabled = enabled && !on) { set(v) }, Alignment.Center) {
                Text(label, color = if (on) or.ink else or.ink2, fontWeight = if (on) FontWeight.Bold else FontWeight.Normal)
            }
        }
    }
}

/** AI 教练（F7）：手机端的个人化拟合、骑前计划、骑后解读（DESIGN 术语表） */
@Composable
fun CoachScreen(nav: Nav) {
    SubPage("AI 教练", nav::back) {
        Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius + 4.dp)).background(or.block).padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text("今天", fontSize = 13.sp, color = or.ink2)
            Row(verticalAlignment = Alignment.Bottom) {
                Text("+6", style = Numeric.copy(shadow = glow()), fontSize = 44.sp, color = if (or.dark) or.road else or.ink)
                Text("  状态（TSB）", Modifier.padding(bottom = 8.dp), color = or.ink2)
            }
            Text("最近一周练得比平时少一点，适合 1.5 小时 Z2 有氧。", color = or.ink)
        }
        Stats(listOf(Triple("58", "", "体能 CTL"), Triple("52", "", "疲劳 ATL"), Triple("248", "W", "CP 估计")))
        Hint("CP（临界功率）从近 90 天的最大平均功率曲线拟合，平时骑行的点偏保守，所以是下限。这些是经验模型，不是生理测量。")
        Section("数据来源") {
            NavRow("码表骑行记录", value = "已用", onClick = null)
            NavRow("Health Connect", value = "未授权", sub = "静息心率、HRV、睡眠、体重，可逐项选", onClick = {})
        }
        DemoTag()
    }
}

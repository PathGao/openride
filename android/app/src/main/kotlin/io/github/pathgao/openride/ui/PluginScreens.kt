package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.core.plugin.PluginState
import io.github.pathgao.openride.core.plugin.PluginState.Event
import io.github.pathgao.openride.core.plugin.PluginState.State
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.PluginsHub
import io.github.pathgao.openride.ui.components.ActionButton
import io.github.pathgao.openride.ui.components.Banner
import io.github.pathgao.openride.ui.components.BannerAction
import io.github.pathgao.openride.ui.components.BannerKind
import io.github.pathgao.openride.ui.components.BusyLine
import io.github.pathgao.openride.ui.components.ButtonKind
import io.github.pathgao.openride.ui.components.EmptyState
import io.github.pathgao.openride.ui.components.IconBox
import io.github.pathgao.openride.ui.components.ListRow
import io.github.pathgao.openride.ui.components.Note
import io.github.pathgao.openride.ui.components.SectionCard
import io.github.pathgao.openride.ui.components.Stat
import io.github.pathgao.openride.ui.components.StatusBadge
import io.github.pathgao.openride.ui.components.TileGrid
import io.github.pathgao.openride.ui.components.TileSize
import io.github.pathgao.openride.ui.components.Tone

private fun pluginIcon(id: String): ImageVector = when (id) {
    "ride_model" -> OrIcons.Power
    "ai_coach" -> OrIcons.Coach
    "weather" -> OrIcons.Cloud
    "climb" -> OrIcons.Ascent
    else -> OrIcons.Plugin
}

private fun kindText(p: PluginsHub.Plugin) = if (p.kind == PluginsHub.Kind.DEVICE) "码表端" else "手机端"

/** 插件状态徽章：两三个字 + 语气 */
@Composable
private fun PluginBadge(p: PluginsHub.Plugin, deviceUp: Boolean) = when (p.state.state) {
    State.NOT_INSTALLED -> StatusBadge("未安装", Tone.NEUTRAL)
    State.INSTALLING -> StatusBadge("安装中", Tone.INFO, icon = OrIcons.Sync)
    State.PENDING_APPROVAL -> StatusBadge("等你允许", Tone.WARN, icon = OrIcons.Pending)
    State.BLOCKED -> StatusBadge("已拒绝", Tone.NEUTRAL, icon = OrIcons.Block)
    State.ENABLED -> if (p.kind == PluginsHub.Kind.DEVICE && !deviceUp) StatusBadge("待同步", Tone.NEUTRAL, icon = OrIcons.Offline) else StatusBadge("已启用", Tone.OK)
    State.DISABLED -> StatusBadge("已停用", Tone.NEUTRAL)
    State.SYNCING -> StatusBadge("同步中", Tone.INFO, icon = OrIcons.Sync)
    State.INCOMPATIBLE -> StatusBadge("不兼容", Tone.ERROR, icon = OrIcons.Error)
    State.FAILED -> StatusBadge("失败", Tone.ERROR, icon = OrIcons.Error)
    State.UNINSTALLING -> StatusBadge("卸载中", Tone.INFO, icon = OrIcons.Sync)
}

private fun busyText(p: PluginsHub.Plugin) = when (p.state.state) {
    State.INSTALLING -> if (p.kind == PluginsHub.Kind.DEVICE) "正在装到码表…" else "正在安装…"
    State.SYNCING -> "正在同步到码表…"
    else -> "正在卸载…"
}

/** 插件列表（docs/design/app.md F7）：官方两个在上，第三方在下；空、加载、失败各有画法 */
@Composable
fun PluginsScreen(nav: Nav) {
    val list by PluginsHub.list.collectAsStateWithLifecycle()
    val ls by PluginsHub.listState.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val up = link.session == Session.State.READY
    SubPage("插件", nav::back) {
        when (ls) {
            PluginsHub.ListState.LOADING -> BusyLine("正在读取码表上的插件…")
            PluginsHub.ListState.FAILED -> Banner("读不到码表上的插件：码表没有回复", BannerKind.WARN) {
                BannerAction("重试", or.onWarn) { PluginsHub.listState.value = PluginsHub.ListState.READY }
            }
            PluginsHub.ListState.READY -> Unit
        }
        SectionCard("官方") { list.filter { it.official }.forEach { PluginRow(it, up) { nav.open(Page.PluginDetail(it.id)) } } }
        val third = list.filter { !it.official }
        SectionCard("第三方") {
            if (third.isEmpty()) EmptyState("还没有第三方插件", icon = OrIcons.Plugin, body = "按 openride 插件接口接入的 App 会出现在这里")
            third.forEach { PluginRow(it, up) { nav.open(Page.PluginDetail(it.id)) } }
        }
        ActionButton("从文件安装码表端插件", {}, Modifier.fillMaxWidth(), icon = OrIcons.InstallFile, kind = ButtonKind.OUTLINE, large = true)
        Note("码表端插件跑在码表的沙盒里，碰不到无线、存储和电源", icon = OrIcons.Lock)
        DemoTag()
    }
}

@Composable
private fun PluginRow(p: PluginsHub.Plugin, deviceUp: Boolean, onClick: () -> Unit) {
    ListRow(p.name, subtitle = "${kindText(p)} · ${p.author}", chevron = false, onClick = onClick,
        leading = { IconBox(pluginIcon(p.id), tint = if (p.official) or.onStrong else or.ink, bg = if (p.official) or.strong else if (or.dark) or.line else or.block) }) {
        PluginBadge(p, deviceUp)
    }
}

/** 单个插件：状态与操作、权限、送到码表的预览、设置；卸载放在最底下，和启用分开 */
@Composable
fun PluginDetailScreen(nav: Nav, id: String) {
    val list by PluginsHub.list.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val p = list.firstOrNull { it.id == id } ?: return nav.back()
    val up = link.session == Session.State.READY
    val st = p.state.state
    var confirm by remember { mutableStateOf(false) }
    fun go(e: Event) = PluginsHub.send(id, e)
    SubPage(p.name, nav::back) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            IconBox(pluginIcon(p.id), Modifier, tint = if (p.official) or.onStrong else or.ink, bg = if (p.official) or.strong else or.block)
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(p.summary, color = or.ink, style = MaterialTheme.typography.bodyLarge)
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    StatusBadge(if (p.kind == PluginsHub.Kind.DEVICE) "码表端 WASM" else "手机端", Tone.NEUTRAL, icon = if (p.kind == PluginsHub.Kind.DEVICE) OrIcons.Device else OrIcons.Phone)
                    StatusBadge("v${p.version}", Tone.NEUTRAL, dot = false)
                    if (p.official) StatusBadge("官方", Tone.NEUTRAL, icon = OrIcons.Check)
                }
            }
        }
        when (st) {
            State.PENDING_APPROVAL -> Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Banner("「${p.name}」想往码表发数据。看过下面的权限再决定", BannerKind.INFO)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    ActionButton("允许", { go(Event.Approve) }, icon = OrIcons.Check)
                    ActionButton("拒绝", { go(Event.Deny) }, icon = OrIcons.Block, kind = ButtonKind.OUTLINE)
                }
            }
            State.BLOCKED -> Banner("已拒绝：它发来的数据不会转给码表", BannerKind.INFO) { BannerAction("改为允许", or.ink) { go(Event.Approve) } }
            State.INCOMPATIBLE -> Banner("版本不兼容：${p.needs ?: "插件要的接口版本码表不支持"}", BannerKind.WARN)
            State.FAILED -> Banner(if (p.kind == PluginsHub.Kind.DEVICE) "没能传到码表：传输中断或码表存储已满" else "插件出错", BannerKind.ERROR) {
                BannerAction("重试", or.onErr) { go(Event.Retry) }
            }
            State.INSTALLING, State.SYNCING, State.UNINSTALLING -> BusyLine(busyText(p))
            State.NOT_INSTALLED -> ActionButton("安装", { go(Event.Install) }, Modifier.fillMaxWidth(), icon = OrIcons.Download, large = true)
            State.ENABLED, State.DISABLED -> SectionCard(null) {
                ListRow(if (st == State.ENABLED) "已启用" else "已停用", icon = if (st == State.ENABLED) OrIcons.Ok else OrIcons.Block,
                    iconTint = if (st == State.ENABLED) or.ok else or.ink2,
                    subtitle = if (p.kind == PluginsHub.Kind.DEVICE) (if (!up) "码表未连接，连上后自动同步" else "已同步到码表 v${p.version}") else null) {
                    Switch(st == State.ENABLED, { go(if (it) Event.Enable else Event.Disable) })
                }
            }
        }
        SectionCard("它能读") { p.reads.forEach { ListRow(it, icon = OrIcons.Preview) } }
        SectionCard("它能写") {
            p.writes.forEach { w ->
                val (kind, what) = w.split("：", limit = 2).let { if (it.size == 2) it[0] to it[1] else "" to w }
                ListRow(what, icon = when (kind) { "数据格" -> OrIcons.DataPages; "光边" -> OrIcons.Light; else -> OrIcons.Warning }, subtitle = kind.ifEmpty { null })
            }
            if (p.kind == PluginsHub.Kind.DEVICE) Note("只能经开放接口读骑行数据、写数据格、触发提醒。算出的数据写进 FIT 的开发者字段", icon = OrIcons.Lock)
            else Note("每个插件每秒最多 2 批数据格、每 5 秒 1 条提醒", icon = OrIcons.Lock)
        }
        SectionCard("码表上会看到") { Preview(p, Modifier.padding(vertical = 12.dp)) }
        if (p.id == "ride_model") RideModelSettings(up)
        if (p.id == "ai_coach") CoachPrivacy()
        if (p.state.removable && p.state.installed && st !in setOf(State.UNINSTALLING, State.INSTALLING, State.PENDING_APPROVAL)) {
            ActionButton("卸载", { confirm = true }, Modifier.fillMaxWidth(), icon = OrIcons.Delete, kind = ButtonKind.DANGER)
        }
        if (!p.state.removable) Note("内置插件只能停用，不能卸载")
        DemoTag()
    }
    if (confirm) AlertDialog(onDismissRequest = { confirm = false }, title = { Text("卸载「${p.name}」？") },
        text = { Text(if (p.kind == PluginsHub.Kind.DEVICE) "码表上的插件和它的数据格会一起删掉，数据页里用到它的格子显示「--」。" else "以后它发来的数据不再转给码表。") },
        confirmButton = { TextButton(onClick = { confirm = false; go(Event.Uninstall) }) { Text("卸载", color = or.err) } },
        dismissButton = { TextButton(onClick = { confirm = false }) { Text("取消", color = or.ink) } })
}

/** 预览：码表上这个插件写的数据格和提醒长什么样（白底黑字，按码表屏画，不随 App 深浅色） */
@Composable
private fun Preview(p: PluginsHub.Plugin, modifier: Modifier) {
    val ink = DeviceScreen.ink
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        val (name, unit, value, zone) = when (p.id) {
            "ride_model" -> listOf("目标功率", "W", "235", "3")
            "ai_coach" -> listOf("建议功率", "W", "220", "0")
            "climb" -> listOf("剩余爬升", "m", "184", "0")
            else -> listOf("降雨", "", "2 km", "0")
        }
        Column(Modifier.width(132.dp).height(88.dp).clip(RoundedCornerShape(4.dp)).border(2.dp, DeviceScreen.line, RoundedCornerShape(4.dp))
            .background(if (zone != "0") ZONES[zone.toInt() - 1] else DeviceScreen.bg).padding(8.dp)) {
            Row { Text(name, fontSize = 12.sp, color = ink, modifier = Modifier.weight(1f)); Text(if (zone != "0") "Z$zone" else unit, fontSize = 12.sp, color = ink) }
            Box(Modifier.fillMaxWidth().weight(1f), Alignment.Center) { Text(value, style = Numeric, fontSize = 30.sp, color = ink) }
        }
        val alert = when (p.id) {
            "ride_model" -> "W′ 余量 15%，放慢一点"
            "ai_coach" -> "40 分钟了，吃点东西"
            "weather" -> "前方 2 km 有降雨"
            else -> "前方爬坡 3.2 km"
        }
        Column(Modifier.weight(1f).height(88.dp).clip(RoundedCornerShape(4.dp)).background(DeviceScreen.alert).padding(8.dp)) {
            Text("提醒 · ${p.name}", fontSize = 11.sp, color = ink)
            Text(alert, fontSize = 15.sp, color = ink, fontWeight = FontWeight.Bold)
        }
    }
}

@Composable
private fun RideModelSettings(up: Boolean) {
    val params by PluginsHub.rideModel.collectAsStateWithLifecycle()
    SectionCard("模型参数") {
        TileGrid(params.map { (k, v) -> v.split(" ", limit = 2).let { Stat(it[0], it.getOrElse(1) { "" }, k) } }, Modifier.padding(vertical = 12.dp), columns = 3, size = TileSize.S)
        Note("CdA 是风阻面积，Crr 是滚阻系数，影响按坡度配速。改了会同步到码表${if (!up) "（码表连上后）" else ""}")
        ActionButton("用 AI 教练的估计", { PluginsHub.send("ride_model", PluginState.Event.Sync) }, Modifier.padding(bottom = 10.dp), icon = OrIcons.Coach, kind = ButtonKind.TONAL)
    }
}

@Composable
private fun CoachPrivacy() {
    var health by remember { mutableStateOf(false) }
    var llm by remember { mutableStateOf(false) }
    SectionCard("数据来源与隐私") {
        ListRow("Health Connect", icon = OrIcons.Health, subtitle = "静息心率、HRV、睡眠") { Switch(health, { health = it }) }
        ListRow("骑后解读用在线大模型", icon = OrIcons.Cloud, subtitle = "只发汇总后的数字，不发轨迹") { Switch(llm, { llm = it }) }
        Note("关掉在线大模型时，数据不离开手机", icon = OrIcons.Lock)
    }
}

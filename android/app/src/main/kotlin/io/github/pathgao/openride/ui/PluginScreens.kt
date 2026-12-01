package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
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
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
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
import androidx.compose.ui.graphics.Color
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

private fun stateText(p: PluginsHub.Plugin, deviceUp: Boolean) = when (p.state.state) {
    State.NOT_INSTALLED -> "未安装"
    State.INSTALLING -> if (p.kind == PluginsHub.Kind.DEVICE) "正在装到码表…" else "正在安装…"
    State.PENDING_APPROVAL -> "等你允许"
    State.BLOCKED -> "已拒绝"
    State.ENABLED -> if (p.kind == PluginsHub.Kind.DEVICE && !deviceUp) "已启用 · 码表未连接" else "已启用"
    State.DISABLED -> "已停用"
    State.SYNCING -> "正在同步到码表…"
    State.INCOMPATIBLE -> "版本不兼容"
    State.FAILED -> "失败"
    State.UNINSTALLING -> "正在卸载…"
}

/** 插件列表（docs/design/app.md F7）：官方两个在上，第三方在下；空、加载、失败各有画法 */
@Composable
fun PluginsScreen(nav: Nav) {
    val list by PluginsHub.list.collectAsStateWithLifecycle()
    val ls by PluginsHub.listState.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val up = link.session == Session.State.READY
    SubPage("插件", nav::back) {
        Hint("插件往码表的数据格写数据、发提醒，或在码表上实时计算。码表端插件跑在码表的沙盒里，碰不到无线、存储和电源。")
        when (ls) {
            PluginsHub.ListState.LOADING -> Row(verticalAlignment = Alignment.CenterVertically) {
                CircularProgressIndicator(Modifier.size(20.dp), color = or.ink, strokeWidth = 2.dp); Text("  正在读取码表上的插件…", color = or.ink2)
            }
            PluginsHub.ListState.FAILED -> Banner("读不到码表上的插件：码表没有回复", BannerKind.WARN) {
                Text("重试", Modifier.clickable { PluginsHub.listState.value = PluginsHub.ListState.READY }.padding(8.dp), color = or.onWarn, fontWeight = FontWeight.Bold)
            }
            PluginsHub.ListState.READY -> Unit
        }
        Section("官方") { list.filter { it.official }.forEach { PluginRow(it, up) { nav.open(Page.PluginDetail(it.id)) } } }
        val third = list.filter { !it.official }
        Section("第三方") {
            if (third.isEmpty()) Text("还没有第三方插件。手机 App 按 openride 插件接口接入后会出现在这里；码表端插件可以从文件安装。", color = or.ink2, style = MaterialTheme.typography.bodyMedium)
            third.forEach { PluginRow(it, up) { nav.open(Page.PluginDetail(it.id)) } }
        }
        OutlinedButton(onClick = {}, Modifier.fillMaxWidth().heightIn(min = 48.dp)) { Text("从文件安装码表端插件（.wasm）", color = or.ink) }
        DemoTag()
    }
}

@Composable
private fun PluginRow(p: PluginsHub.Plugin, deviceUp: Boolean, onClick: () -> Unit) {
    Row(Modifier.fillMaxWidth().heightIn(min = 64.dp).clip(RoundedCornerShape(or.radius)).clickable(onClick = onClick), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(40.dp).clip(RoundedCornerShape(or.radius)).background(if (p.official) or.strong else or.block), Alignment.Center) {
            Text(p.name.take(1), color = if (p.official) or.onStrong else or.ink, fontWeight = FontWeight.Bold)
        }
        Column(Modifier.weight(1f).padding(start = 12.dp)) {
            Text(p.name, color = or.ink, style = MaterialTheme.typography.bodyLarge)
            Text("${if (p.kind == PluginsHub.Kind.DEVICE) "码表端" else "手机端"} · ${p.author}", fontSize = 12.sp, color = or.ink2)
        }
        val warn = p.state.state in setOf(State.INCOMPATIBLE, State.FAILED, State.PENDING_APPROVAL)
        Text(stateText(p, deviceUp), fontSize = 13.sp, color = if (p.state.state == State.INCOMPATIBLE || p.state.state == State.FAILED) or.err else if (warn) or.ink else or.ink2,
            fontWeight = if (warn) FontWeight.Bold else FontWeight.Normal)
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
        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(p.summary, color = or.ink, style = MaterialTheme.typography.bodyLarge)
            Text("${if (p.kind == PluginsHub.Kind.DEVICE) "码表端（WASM）" else "手机端"} · v${p.version} · ${p.author}${if (p.official) " · 官方" else ""}", fontSize = 13.sp, color = or.ink2)
        }
        when (st) {
            State.PENDING_APPROVAL -> Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Banner("「${p.name}」想往码表发数据。看过下面的权限再决定", BannerKind.INFO)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = { go(Event.Approve) }, colors = strongButtonColors(), modifier = Modifier.heightIn(min = 48.dp)) { Text("允许") }
                    OutlinedButton(onClick = { go(Event.Deny) }, Modifier.heightIn(min = 48.dp)) { Text("拒绝", color = or.ink) }
                }
            }
            State.BLOCKED -> Banner("已拒绝：它发来的数据不会转给码表", BannerKind.INFO) { Text("改为允许", Modifier.clickable { go(Event.Approve) }.padding(8.dp), color = or.ink, fontWeight = FontWeight.Bold) }
            State.INCOMPATIBLE -> Banner("版本不兼容：${p.needs ?: "插件要的接口版本码表不支持"}", BannerKind.WARN)
            State.FAILED -> Banner(if (p.kind == PluginsHub.Kind.DEVICE) "没能传到码表：传输中断或码表存储已满" else "插件出错", BannerKind.ERROR) {
                Text("重试", Modifier.clickable { go(Event.Retry) }.padding(8.dp), color = Color.White, fontWeight = FontWeight.Bold)
            }
            State.INSTALLING, State.SYNCING, State.UNINSTALLING -> Row(verticalAlignment = Alignment.CenterVertically) {
                CircularProgressIndicator(Modifier.size(20.dp), color = or.ink, strokeWidth = 2.dp); Text("  ${stateText(p, up)}", color = or.ink2)
            }
            State.NOT_INSTALLED -> Button(onClick = { go(Event.Install) }, Modifier.fillMaxWidth().height(52.dp), colors = strongButtonColors()) { Text("安装") }
            State.ENABLED, State.DISABLED -> Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).background(or.block).padding(horizontal = 16.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(if (st == State.ENABLED) "已启用" else "已停用", color = or.ink, style = MaterialTheme.typography.titleMedium)
                    if (p.kind == PluginsHub.Kind.DEVICE) Text(if (!up) "码表未连接，连上后自动同步" else "已同步到码表 v${p.version}", fontSize = 13.sp, color = or.ink2)
                }
                Switch(st == State.ENABLED, { go(if (it) Event.Enable else Event.Disable) })
            }
        }
        Section("它能读") { p.reads.forEach { Text("· $it", color = or.ink) } }
        Section("它能写") {
            p.writes.forEach { Text("· $it", color = or.ink) }
            if (p.kind == PluginsHub.Kind.DEVICE) Hint("码表端插件只能经开放接口读骑行数据、写数据格、触发提醒，不能碰无线、存储和电源。插件算出的数据写进 FIT 的开发者字段")
            else Hint("手机端插件发来的数据格和提醒由 App 转给码表，每个插件每秒最多 2 批数据格、每 5 秒 1 条提醒")
        }
        Section("码表上会看到") { Preview(p) }
        if (p.id == "ride_model") RideModelSettings(up)
        if (p.id == "ai_coach") CoachPrivacy()
        if (p.state.removable && p.state.installed && st !in setOf(State.UNINSTALLING, State.INSTALLING, State.PENDING_APPROVAL)) {
            TextButton(onClick = { confirm = true }, Modifier.heightIn(min = 48.dp)) { Text("卸载", color = or.err) }
        }
        if (!p.state.removable) Hint("内置插件只能停用，不能卸载")
        DemoTag()
    }
    if (confirm) AlertDialog(onDismissRequest = { confirm = false }, title = { Text("卸载「${p.name}」？") },
        text = { Text(if (p.kind == PluginsHub.Kind.DEVICE) "码表上的插件和它的数据格会一起删掉，数据页里用到它的格子显示「--」。" else "以后它发来的数据不再转给码表。") },
        confirmButton = { TextButton(onClick = { confirm = false; go(Event.Uninstall) }) { Text("卸载", color = or.err) } },
        dismissButton = { TextButton(onClick = { confirm = false }) { Text("取消", color = or.ink) } })
}

/** 预览：码表上这个插件写的数据格和提醒长什么样（白底黑字，按码表屏画，不随 App 深浅色） */
@Composable
private fun Preview(p: PluginsHub.Plugin) {
    val ink = Color(0xFF141414)
    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        val (name, unit, value, zone) = when (p.id) {
            "ride_model" -> listOf("目标功率", "W", "235", "3")
            "ai_coach" -> listOf("建议功率", "W", "220", "0")
            "climb" -> listOf("剩余爬升", "m", "184", "0")
            else -> listOf("降雨", "", "2 km", "0")
        }
        Column(Modifier.width(140.dp).height(92.dp).clip(RoundedCornerShape(4.dp)).border(2.dp, ink, RoundedCornerShape(4.dp))
            .background(if (zone != "0") ZONES[zone.toInt() - 1] else Color.White).padding(8.dp)) {
            Row { Text(name, fontSize = 12.sp, color = ink, modifier = Modifier.weight(1f)); Text(if (zone != "0") "Z$zone" else unit, fontSize = 12.sp, color = ink) }
            Box(Modifier.fillMaxWidth().weight(1f), Alignment.Center) { Text(value, style = Numeric, fontSize = 30.sp, color = ink) }
        }
        val alert = when (p.id) {
            "ride_model" -> "W′ 余量 15%，放慢一点"
            "ai_coach" -> "40 分钟了，吃点东西"
            "weather" -> "前方 2 km 有降雨"
            else -> "前方爬坡 3.2 km"
        }
        Column(Modifier.weight(1f).height(92.dp).clip(RoundedCornerShape(4.dp)).background(Color(0xFFFFD400)).padding(8.dp)) {
            Text("提醒 · ${p.name}", fontSize = 11.sp, color = ink)
            Text(alert, fontSize = 15.sp, color = ink, fontWeight = FontWeight.Bold)
        }
    }
}

@Composable
private fun RideModelSettings(up: Boolean) {
    val params by PluginsHub.rideModel.collectAsStateWithLifecycle()
    Section("模型参数") {
        params.forEach { (k, v) -> NavRow(k, value = v, onClick = {}) }
        Hint("CP、W′ 可以让 AI 教练按你的骑行记录估计；CdA（风阻面积）和 Crr（滚阻系数）影响按坡度配速。改了会同步到码表${if (!up) "（码表连上后）" else ""}")
        OutlinedButton(onClick = { PluginsHub.send("ride_model", PluginState.Event.Sync) }, Modifier.heightIn(min = 48.dp)) { Text("用 AI 教练的估计", color = or.ink) }
    }
}

@Composable
private fun CoachPrivacy() {
    var health by remember { mutableStateOf(false) }
    var llm by remember { mutableStateOf(false) }
    Section("数据来源与隐私") {
        Row(verticalAlignment = Alignment.CenterVertically) { Text("Health Connect（静息心率、HRV、睡眠）", Modifier.weight(1f), color = or.ink); Switch(health, { health = it }) }
        Row(verticalAlignment = Alignment.CenterVertically) { Text("骑后解读用在线大模型", Modifier.weight(1f), color = or.ink); Switch(llm, { llm = it }) }
        Hint("关掉在线大模型时，解读只用手机上算的数，不离开手机。打开时只发汇总后的数字，不发轨迹")
    }
}

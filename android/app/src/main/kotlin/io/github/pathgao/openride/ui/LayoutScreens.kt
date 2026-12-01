package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.zIndex
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.generated.LayoutFields
import io.github.pathgao.openride.core.layout.Layout
import io.github.pathgao.openride.core.layout.LayoutEditor
import io.github.pathgao.openride.core.layout.LayoutEditor.Edit
import io.github.pathgao.openride.core.layout.LayoutField
import io.github.pathgao.openride.core.layout.LayoutSync
import io.github.pathgao.openride.core.layout.LayoutSync.Phase
import io.github.pathgao.openride.core.state.Step
import io.github.pathgao.openride.hub.LayoutHub
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.ui.components.ActionButton
import io.github.pathgao.openride.ui.components.Banner
import io.github.pathgao.openride.ui.components.BannerAction
import io.github.pathgao.openride.ui.components.BannerKind
import io.github.pathgao.openride.ui.components.ButtonKind
import io.github.pathgao.openride.ui.components.Choice
import io.github.pathgao.openride.ui.components.Note
import io.github.pathgao.openride.ui.components.SectionCard
import io.github.pathgao.openride.ui.components.SegmentedChoice
import io.github.pathgao.openride.ui.components.StatusBadge
import io.github.pathgao.openride.ui.components.Tone
import kotlin.math.roundToInt

/**
 * 数据页布局编辑器（docs/design/app.md F10）。码表屏的预览上拖动换位置、点格换字段；改格数、增删页；撤销重做；
 * 改完应用到码表。布局只在 App 里改，码表只读。草稿和应用状态都在 [LayoutHub]，这里只投影和发事件。
 */
@Composable
fun DataPagesScreen(nav: Nav) {
    val s by LayoutHub.sync.collectAsStateWithLifecycle()
    val link by LinkHub.state.collectAsStateWithLifecycle()
    val layout = s.draft
    var sel by remember { mutableIntStateOf(0) }
    if (sel > layout.pages.lastIndex) sel = layout.pages.lastIndex
    var picking by remember { mutableStateOf<Int?>(null) }
    var confirmReset by remember { mutableStateOf(false) }
    // 屏幕：已连接码表按它报的分辨率，用户也可以手动切
    val deviceLarge = link.device?.displayHeight?.let { it >= 480 }
    var large by remember { mutableStateOf<Boolean?>(null) }
    val debugPick by LayoutHub.debugPickCell.collectAsStateWithLifecycle()
    val debugLarge by LayoutHub.debugLarge.collectAsStateWithLifecycle()
    LaunchedEffect(debugPick, debugLarge) {
        debugPick?.let { picking = it; LayoutHub.debugPickCell.value = null }
        if (debugLarge) { large = true; LayoutHub.debugLarge.value = false }
    }
    val big = large ?: deviceLarge ?: false
    val locked = s.phase == Phase.SENDING
    val page = layout.pages[sel]

    Column(Modifier.fillMaxSize().background(or.bg)) {
        Box(Modifier.weight(1f)) {
            SubPage("数据页", nav::back, actions = {
                IconButton({ LayoutHub.send(LayoutSync.Event.Undo) }, enabled = s.editor.canUndo && !locked) {
                    Icon(OrIcons.Undo, "撤销", tint = if (s.editor.canUndo && !locked) or.onHeader else or.onHeader2)
                }
                IconButton({ LayoutHub.send(LayoutSync.Event.Redo) }, enabled = s.editor.canRedo && !locked) {
                    Icon(OrIcons.Undo, "重做", Modifier.graphicsLayer(scaleX = -1f), tint = if (s.editor.canRedo && !locked) or.onHeader else or.onHeader2)
                }
            }) {
                SyncStatus(s)
                SegmentedChoice(listOf(Choice(false, "2.8 寸"), Choice(true, "3.5 寸")), big) { large = it }
                PageStrip(layout, sel, big, enabled = !locked) { sel = it }
                Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    DevicePreview(page, sel, layout.pages.size, big, Modifier.fillMaxWidth(if (big) .62f else .66f), interactive = !locked,
                        onSwap = { a, b -> LayoutHub.edit(Edit.Swap(sel, a, b)) }, onTap = { picking = it })
                    Text("拖动格子换位置，点一下换字段", fontSize = 13.sp, color = or.ink2)
                }
                SectionCard("第 ${sel + 1} 页 · 格数", action = {
                    PageMove(enabled = !locked && sel > 0, flip = false) { LayoutHub.edit(Edit.MovePage(sel, sel - 1)); sel -= 1 }
                    PageMove(enabled = !locked && sel < layout.pages.lastIndex, flip = true) { LayoutHub.edit(Edit.MovePage(sel, sel + 1)); sel += 1 }
                }) {
                    SegmentedChoice(Layout.CELLS.map { Choice(it, "$it") }, page.cells, Modifier.padding(vertical = 12.dp), enabled = !locked) {
                        LayoutHub.edit(Edit.SetCells(sel, it))
                    }
                    Note("格子大小随格数定（码表只支持这几种排法）。5 格是上面 1 个大格加 4 个小格")
                }
                // 破坏性操作单独一组，和「加一页」「应用」隔开（AGENTS「易用性」）
                SectionCard("删除与恢复", Modifier.padding(top = 8.dp)) {
                    Column(Modifier.padding(vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        ActionButton("删除第 ${sel + 1} 页", { LayoutHub.edit(Edit.RemovePage(sel)) }, Modifier.fillMaxWidth(), icon = OrIcons.Delete,
                            kind = ButtonKind.DANGER, enabled = !locked && layout.pages.size > 1)
                        ActionButton("恢复默认布局", { confirmReset = true }, Modifier.fillMaxWidth(), icon = OrIcons.Refresh, kind = ButtonKind.OUTLINE,
                            enabled = !locked && layout != Layout.DEFAULT)
                    }
                }
                DemoTag()
            }
        }
        PushBar(s)
    }

    picking?.let { cell ->
        if (cell in page.fields.indices) FieldPicker(s.editor, sel, cell, onClose = { picking = null })
    }
    if (confirmReset) AlertDialog(onDismissRequest = { confirmReset = false },
        icon = { Icon(OrIcons.Refresh, null) },
        title = { Text("恢复默认布局？") },
        text = { Text("所有数据页换成码表出厂时的 3 页，现在的改动会被替换。恢复后可以撤销；应用到码表后才生效。") },
        confirmButton = { TextButton(onClick = { LayoutHub.edit(Edit.Reset); sel = 0; confirmReset = false }) { Text("恢复默认", color = or.err) } },
        dismissButton = { TextButton(onClick = { confirmReset = false }) { Text("取消", color = or.ink) } })
}

/** 和码表的同步状态：一行徽章，等待和失败用横条带操作 */
@Composable
private fun SyncStatus(s: LayoutSync) {
    when {
        // 重试在底部的应用按钮上，这里不重复
        s.phase == Phase.FAILED -> Banner("应用失败：${failText(s.failure)}。草稿还在", BannerKind.ERROR)
        s.phase == Phase.WAITING -> Banner("码表连上后自动应用", BannerKind.INFO) {
            BannerAction("取消", or.ink) { LayoutHub.send(LayoutSync.Event.CancelWaiting) }
        }
        else -> Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            when {
                s.phase == Phase.SENDING -> StatusBadge("应用中", Tone.INFO, icon = OrIcons.Sync)
                s.connected && s.onDevice == null -> StatusBadge("正在读取码表上的布局", Tone.NEUTRAL, icon = OrIcons.Sync)
                !s.unsent -> StatusBadge("和码表上一致", Tone.OK, icon = OrIcons.Check)
                else -> StatusBadge("有修改未应用", Tone.WARN, icon = OrIcons.Pending)
            }
            if (!s.connected) StatusBadge("码表未连接", Tone.NEUTRAL, icon = OrIcons.Bluetooth)
        }
    }
}

private fun failText(f: LayoutSync.Failure?) = when (f) {
    LayoutSync.Failure.DISCONNECTED -> "码表断开了"
    LayoutSync.Failure.DEVICE_BUSY -> "码表正连着电脑"
    LayoutSync.Failure.REJECTED -> "码表拒绝了这个布局"
    LayoutSync.Failure.TRANSFER_FAILED -> "传输中断"
    LayoutSync.Failure.MISMATCH -> "码表上的文件和发出的不一致"
    LayoutSync.Failure.FILE_CHANGED -> "码表上的布局文件正在被电脑改"
    null -> "原因不明"
}

/** 底部固定的应用按钮。按钮文字随状态：没连码表时是「连上后应用」 */
@Composable
private fun PushBar(s: LayoutSync) {
    Column(Modifier.fillMaxWidth().background(or.bg).navigationBarsPadding()) {
        HorizontalDivider(color = or.line)
        if (s.phase == Phase.SENDING) LinearProgressIndicator(Modifier.fillMaxWidth(), color = or.ink, trackColor = or.block)
        val (label, enabled) = when {
            s.phase == Phase.SENDING -> "正在应用…" to false
            s.phase == Phase.WAITING -> "等待码表连接" to false
            !s.unsent -> "码表上已是这个布局" to false
            !s.connected -> "连上码表后应用" to true
            s.phase == Phase.FAILED -> "重新应用" to true
            else -> "应用到码表" to true
        }
        ActionButton(label, { LayoutHub.send(LayoutSync.Event.Push) }, Modifier.fillMaxWidth().padding(horizontal = Dims.page, vertical = 10.dp),
            icon = OrIcons.SendToDevice, enabled = enabled, large = true)
    }
}

@Composable
private fun PageMove(enabled: Boolean, flip: Boolean, onClick: () -> Unit) {
    IconButton(onClick, enabled = enabled) {
        Icon(OrIcons.Chevron, if (flip) "往后移" else "往前移", Modifier.rotate(if (flip) 0f else 180f), tint = if (enabled) or.ink else or.line)
    }
}

/** 页缩略图，横向滚动，最后是「加一页」 */
@Composable
private fun PageStrip(layout: Layout, sel: Int, big: Boolean, enabled: Boolean, onSelect: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        layout.pages.forEachIndexed { i, p ->
            Column(Modifier.width(76.dp).clip(RoundedCornerShape(or.radius)).clickable { onSelect(i) }
                .border(2.dp, if (i == sel) or.ink else or.bg, RoundedCornerShape(or.radius)).padding(4.dp),
                horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                DevicePreview(p, i, layout.pages.size, big, Modifier.fillMaxWidth(), interactive = false)
                Text("${i + 1}", style = Numeric, fontSize = 13.sp, color = if (i == sel) or.ink else or.ink2, fontWeight = if (i == sel) FontWeight.Bold else FontWeight.Normal)
            }
        }
        if (layout.pages.size < Layout.MAX_PAGES) Column(Modifier.width(76.dp).padding(4.dp), horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Box(Modifier.fillMaxWidth().aspectRatio(240f / (if (big) 360f else 320f)).clip(RoundedCornerShape(4.dp))
                .border(1.5.dp, or.line, RoundedCornerShape(4.dp)).clickable(enabled = enabled) {
                    LayoutHub.edit(Edit.AddPage(sel)); onSelect(sel + 1)
                }, Alignment.Center) {
                Icon(OrIcons.Plus, "加一页", tint = if (enabled) or.ink else or.ink2)
            }
            Text("加一页", fontSize = 12.sp, color = or.ink2)
        }
    }
}

/* ---------- 码表屏预览：格子位置和 firmware/ui/ui_pages.c 的 ui_draw_cells 一样，单位是 2.8 寸的像素 ---------- */

private const val W = 240f
private const val STATUS = 24f   // 状态栏 22 + 分隔线 2

private data class Cell(val x: Float, val y: Float, val w: Float, val h: Float, val num: Int)

/** ui.md 6.1：一列或两列的行，格间 2 单位，除不尽的给最后一行；数值字高按格数（固件 num_for） */
private fun cells(n: Int, h: Float): List<Cell> {
    val rows = if (n <= 4) n else if (n == 5) 3 else n / 2
    val rh = ((h - 2 * (rows - 1)) / rows).toInt().toFloat()
    val extra = h - 2 * (rows - 1) - rh * rows
    val out = ArrayList<Cell>()
    var y = 0f
    for (r in 0 until rows) {
        val hh = rh + if (r == rows - 1) extra else 0f
        val num = when (n) { 1 -> 80; 2 -> 72; 3 -> 56; 4 -> 52; 5 -> if (r == 0) 56 else 40; 6 -> 44; 8 -> 40; else -> 30 }
        if (n <= 4 || (n == 5 && r == 0)) out += Cell(0f, y, W, hh, num)
        else { val cw = ((W - 2) / 2).toInt().toFloat(); out += Cell(0f, y, cw, hh, num); out += Cell(cw + 2, y, W - cw - 2, hh, num) }
        y += hh + 2
    }
    return out
}

/**
 * 一页数据页的样子：白天屏（白底黑字、灰色细线、区间号签），不随 App 深浅色变。
 * [interactive] 时可以拖动格子（放到另一格上互换）、点格子。
 */
@Composable
private fun DevicePreview(page: Layout.Page, index: Int, total: Int, big: Boolean, modifier: Modifier, interactive: Boolean,
                          onSwap: (Int, Int) -> Unit = { _, _ -> }, onTap: (Int) -> Unit = {}) {
    val screenH = if (big) 360f else 320f
    val dataH = screenH - STATUS
    val geo = cells(page.cells, dataH)
    val density = LocalDensity.current
    Box(modifier.aspectRatio(W / screenH).clip(RoundedCornerShape(4.dp)).background(DeviceScreen.bg).border(1.dp, DeviceScreen.hairline, RoundedCornerShape(4.dp))) {
        androidx.compose.foundation.layout.BoxWithConstraints(Modifier.fillMaxSize()) {
            val u: Dp = maxWidth / W   // 一个单位多少 dp
            val uPx = with(density) { u.toPx() }
            fun usp(v: Float) = with(density) { (u * v).toSp() }
            // 状态栏
            Row(Modifier.fillMaxWidth().height(u * 22).padding(horizontal = u * 6), verticalAlignment = Alignment.CenterVertically) {
                Text("14:32", fontSize = usp(15f), style = Numeric, color = DeviceScreen.ink, modifier = Modifier.weight(1f))
                Text("${index + 1}/$total", fontSize = usp(15f), style = Numeric, color = DeviceScreen.ink)
                Box(Modifier.padding(start = u * 6).size(u * 18, u * 9).border(u * 1, DeviceScreen.ink).padding(u * 1.5f)) {
                    Box(Modifier.fillMaxSize(.8f).background(DeviceScreen.ink))
                }
            }
            Box(Modifier.offset(y = u * 22).fillMaxWidth().height(u * 2).background(DeviceScreen.hairline))
            var dragging by remember(page) { mutableStateOf<Int?>(null) }
            var drag by remember { mutableStateOf(Offset.Zero) }
            val target = dragging?.let { d ->
                val c = geo[d]
                val px = (c.x + c.w / 2) * uPx + drag.x; val py = (c.y + c.h / 2) * uPx + drag.y
                geo.indexOfFirst { px >= it.x * uPx && px < (it.x + it.w) * uPx && py >= it.y * uPx && py < (it.y + it.h) * uPx }.takeIf { it >= 0 && it != d }
            }
            val swap by rememberUpdatedState(onSwap)
            val targetNow by rememberUpdatedState(target)
            Box(Modifier.offset(y = u * STATUS).fillMaxWidth().height(u * dataH)) {
                // 细线：格间 2 单位的中间一条 1 单位线（固件 hairlines）
                geo.forEach { c ->
                    if (c.y > 0) Box(Modifier.offset(x = u * c.x, y = u * (c.y - 2)).size(u * c.w, u * 1).background(DeviceScreen.hairline))
                    if (c.x > 0) Box(Modifier.offset(x = u * (c.x - 2), y = u * c.y).size(u * 1, u * c.h).background(DeviceScreen.hairline))
                }
                geo.forEachIndexed { i, c ->
                    val me = dragging == i
                    Box(Modifier.offset { IntOffset((c.x * uPx + if (me) drag.x else 0f).roundToInt(), (c.y * uPx + if (me) drag.y else 0f).roundToInt()) }
                        .size(u * c.w, u * c.h).zIndex(if (me) 1f else 0f)
                        .graphicsLayer { if (me) { shadowElevation = 12f; alpha = .92f } }
                        .background(DeviceScreen.bg)
                        .then(if (target == i || me) Modifier.border(u * 2, DeviceScreen.link) else Modifier)
                        .then(if (!interactive) Modifier else Modifier
                            .pointerInput(page, i) {
                                detectDragGestures(
                                    onDragStart = { dragging = i; drag = Offset.Zero },
                                    onDrag = { ch, d -> ch.consume(); drag += d },
                                    onDragEnd = { targetNow?.let { swap(i, it) }; dragging = null; drag = Offset.Zero },
                                    onDragCancel = { dragging = null; drag = Offset.Zero },
                                )
                            }
                            .clickable { onTap(i) })) {
                        CellFace(page.fields[i], c, u, ::usp)
                    }
                }
            }
        }
    }
}

/** 一格：左上名称、右上单位（16 单位），数值居中靠下；心率、功率格名称后跟区间号签；插件格右上角蓝三角 */
@Composable
private fun CellFace(key: String, c: Cell, u: Dp, usp: (Float) -> androidx.compose.ui.unit.TextUnit) {
    val f = LayoutField.of(key)
    val plugin = key.startsWith(LayoutField.PLUGIN_PREFIX)
    val name = f?.name ?: if (plugin) key.substringAfterLast('/') else key
    val unit = f?.unit.orEmpty()
    val value = SAMPLE[key] ?: "--"
    Row(Modifier.fillMaxWidth().padding(start = u * 6, end = u * (if (plugin) 18 else 6), top = u * 3), verticalAlignment = Alignment.CenterVertically) {
        Text(name, fontSize = usp(16f), color = DeviceScreen.ink2, maxLines = 1, overflow = TextOverflow.Clip)
        ZONE_OF[key]?.let { z ->
            Box(Modifier.padding(start = u * 6).size(u * 22, u * 16).clip(RoundedCornerShape(u * 2)).background(DeviceScreen.zones[z - 1]), Alignment.Center) {
                Text("Z$z", fontSize = usp(12f), style = Numeric, color = Color.Black)
            }
        }
        Box(Modifier.weight(1f))
        if (unit.isNotEmpty()) Text(unit, fontSize = usp(16f), color = DeviceScreen.ink2, maxLines = 1)
    }
    if (plugin) Box(Modifier.fillMaxSize(), Alignment.TopEnd) {
        androidx.compose.foundation.Canvas(Modifier.padding(top = u * 2, end = u * 3).size(u * 12)) {
            drawPath(androidx.compose.ui.graphics.Path().apply { moveTo(0f, 0f); lineTo(size.width, 0f); lineTo(size.width, size.height); close() }, DeviceScreen.link)
        }
    }
    // 数值：字号按格数（固件 num_for），放不下时降一档（固件的做法，不截断）
    var px = c.num.toFloat()
    while (px > 16 && value.length * px * .5f > c.w - 8) px *= .85f
    // 基线在格底往上 8 单位（矮格 6），和固件一样；Text 的框底是下伸部，约 0.22 字号
    Box(Modifier.fillMaxSize().padding(bottom = u * (if (c.h >= 70) 8 else 6)), Alignment.BottomCenter) {
        Text(value, Modifier.offset(y = u * (px * .22f)), fontSize = usp(px), style = Numeric, color = DeviceScreen.ink, maxLines = 1, lineHeight = usp(px))
    }
}

/** 心率、功率格旁边的区间号签（固件 draw_cell 的规则）；预览用示例区间 */
private val ZONE_OF = mapOf("hr" to 3, "power" to 4, "power_3s" to 4, "power_10s" to 4, "power_30s" to 4)

/** 预览里的示例数值。没有的字段显示「--」 */
private val SAMPLE = mapOf(
    "speed" to "32.5", "avg_speed" to "28.4", "max_speed" to "56.1", "distance" to "48.62", "odometer" to "3214", "clock" to "14:32",
    "timer_time" to "1:42:10", "elapsed_time" to "1:51:03", "sunset" to "17:41", "hr" to "152", "avg_hr" to "141", "max_hr" to "178",
    "hr_zone" to "Z3", "power" to "245", "power_3s" to "251", "power_10s" to "238", "power_30s" to "229", "avg_power" to "198",
    "max_power" to "812", "weighted_power" to "214", "power_zone" to "Z4", "power_per_kg" to "3.6", "work" to "1206", "lr_balance" to "49/51",
    "cadence" to "88", "avg_cadence" to "85", "altitude" to "412", "grade" to "6.4", "ascent" to "812", "descent" to "790", "vam" to "980",
    "dist_to_dest" to "12.4", "dist_to_turn" to "350", "eta" to "15:20", "heading" to "275", "climb_dist_left" to "2.1",
    "climb_ascent_left" to "146", "climb_grade_left" to "7.0", "lap_count" to "3", "lap_time" to "12:04", "lap_distance" to "5.02",
    "lap_avg_speed" to "29.1", "lap_avg_power" to "221", "lap_avg_hr" to "149", "last_lap_time" to "12:40", "last_lap_avg_power" to "214",
    "battery" to "82", "gps_accuracy" to "3", "temperature" to "18",
)

/* ---------- 字段选择：按 ui.md 6.2 的分组，可搜索；删掉这一格在最下面，和字段列表隔开 ---------- */

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun FieldPicker(editor: LayoutEditor, page: Int, cell: Int, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val current = editor.current.pages[page].fields[cell]
    var query by remember { mutableStateOf("") }
    val q = query.trim()
    val hits = LayoutFields.ALL.filter { q.isEmpty() || it.name.contains(q, true) || it.key.contains(q, true) || it.group.contains(q) }
    val removable = editor.apply(Edit.RemoveCell(page, cell))
    LaunchedEffect(Unit) { sheet.show() }
    ModalBottomSheet(onClose, sheetState = sheet, containerColor = or.bg) {
        Column(Modifier.fillMaxWidth().heightIn(max = 640.dp).padding(horizontal = Dims.page)) {
            Text("第 ${cell + 1} 格 · 现在是「${LayoutField.of(current)?.name ?: current}」", style = MaterialTheme.typography.titleMedium, color = or.ink)
            OutlinedTextField(query, { query = it }, Modifier.fillMaxWidth().padding(vertical = 10.dp), singleLine = true,
                leadingIcon = { Icon(OrIcons.Search, null) }, placeholder = { Text("搜索字段，如 功率、爬升") })
            LazyColumn(Modifier.weight(1f, fill = false)) {
                hits.groupBy { it.group }.forEach { (group, fields) ->
                    item(key = "g:$group") { Text(group, Modifier.padding(top = 12.dp, bottom = 4.dp), fontSize = 13.sp, color = or.ink2, fontWeight = FontWeight.Medium) }
                    items(fields, key = { it.key }) { f ->
                        val on = f.key == current
                        Row(Modifier.fillMaxWidth().heightIn(min = Dims.row).clip(RoundedCornerShape(or.radius))
                            .background(if (on) or.block else Color.Transparent)
                            .clickable(enabled = !on) { LayoutHub.edit(Edit.Replace(page, cell, f.key)); onClose() }.padding(horizontal = 10.dp),
                            verticalAlignment = Alignment.CenterVertically) {
                            Text(f.name, Modifier.weight(1f), fontSize = 16.sp, color = or.ink, fontWeight = if (on) FontWeight.Bold else FontWeight.Normal)
                            if (f.unit.isNotEmpty()) Text(f.unit, fontSize = 13.sp, color = or.ink2, modifier = Modifier.padding(end = 8.dp))
                            if (on) Icon(OrIcons.Check, "当前", Modifier.size(20.dp), tint = or.ink)
                        }
                    }
                }
                if (hits.isEmpty()) item { Note("没有叫「$q」的字段", icon = OrIcons.Search) }
            }
            HorizontalDivider(color = or.line, modifier = Modifier.padding(top = 8.dp))
            ActionButton("删掉这一格", { LayoutHub.edit(Edit.RemoveCell(page, cell)); onClose() }, Modifier.fillMaxWidth().padding(top = 12.dp),
                icon = OrIcons.Delete, kind = ButtonKind.DANGER, enabled = removable is Step.Ok)
            if (removable is Step.Rejected) Note(removable.why)
            Box(Modifier.height(16.dp))
        }
    }
}

/** 「码表」标签里数据页一行的尾部：页数，有没应用的修改时是徽章 */
@Composable
fun DataPagesValue() {
    val s by LayoutHub.sync.collectAsStateWithLifecycle()
    if (s.unsent && s.onDevice != null) StatusBadge("未应用", Tone.WARN) else io.github.pathgao.openride.ui.components.RowValue("${s.draft.pages.size} 页")
}

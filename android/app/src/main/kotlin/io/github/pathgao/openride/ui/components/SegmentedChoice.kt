package io.github.pathgao.openride.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.pathgao.openride.ui.Dims
import io.github.pathgao.openride.ui.OrIcons
import io.github.pathgao.openride.ui.or

/** 一个选项：值、文字、可选图标 */
data class Choice<T>(val value: T, val label: String, val icon: ImageVector? = null)

/**
 * 分段按钮（2–3 个互斥选项，例如高德 / OSM、公制 / 英制）：块色底槽，选中的一段浮起成页面底色、加粗。
 */
@Composable
fun <T> SegmentedChoice(options: List<Choice<T>>, value: T, modifier: Modifier = Modifier, enabled: Boolean = true, onPick: (T) -> Unit) {
    Row(modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).background(if (or.dark) or.block else or.block).padding(3.dp)) {
        options.forEach { o ->
            val on = o.value == value
            Row(Modifier.weight(1f).height(Dims.touch - 4.dp).clip(RoundedCornerShape(or.radius - 2.dp)).background(if (on) (if (or.dark) or.line else or.bg) else or.block)
                .clickable(enabled = enabled && !on) { onPick(o.value) }, verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.Center) {
                o.icon?.let { Icon(it, null, Modifier.padding(end = 6.dp).size(18.dp), tint = if (on) or.ink else or.ink2) }
                Text(o.label, color = if (on) or.ink else or.ink2, fontWeight = if (on) FontWeight.Bold else FontWeight.Normal, fontSize = 15.sp)
            }
        }
    }
}

/**
 * 芯片组（多个选项里选一个，或快捷入口）：选中是强操作色底加对勾，未选是细线框。高 40，触控区按行距补到 48。
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun <T> ChoiceChips(options: List<Choice<T>>, value: T?, modifier: Modifier = Modifier, enabled: Boolean = true, onPick: (T) -> Unit) {
    FlowRow(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        options.forEach { o -> Chip(o.label, o.icon, selected = o.value == value, enabled = enabled) { onPick(o.value) } }
    }
}

/** 单个芯片 */
@Composable
fun Chip(label: String, icon: ImageVector? = null, selected: Boolean = false, enabled: Boolean = true, onClick: () -> Unit) {
    val shape = CircleShape
    Row(Modifier.heightIn(min = 40.dp).clip(shape).background(if (selected) or.strong else if (or.dark) or.block else or.bg)
        .then(if (selected || or.dark) Modifier else Modifier.border(1.dp, or.line, shape))
        .clickable(enabled = enabled && !selected, onClick = onClick).padding(horizontal = 14.dp),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        val fg = if (selected) or.onStrong else if (enabled) or.ink else or.ink2
        (if (selected) OrIcons.Check else icon)?.let { Icon(it, null, Modifier.size(18.dp), tint = fg) }
        Text(label, color = fg, fontSize = 15.sp, fontWeight = if (selected) FontWeight.Bold else FontWeight.Normal)
    }
}

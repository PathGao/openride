package io.github.pathgao.openride.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.pathgao.openride.ui.Dims
import io.github.pathgao.openride.ui.OrIcons
import io.github.pathgao.openride.ui.or

/** 前置图标的底块：40 单位圆角方块，块色底 + 前景色图标；[tint] 给状态色图标（例如已连接的蓝） */
@Composable
fun IconBox(icon: ImageVector, modifier: Modifier = Modifier, tint: Color = or.ink, bg: Color = if (or.dark) or.line else or.block) {
    Box(modifier.size(Dims.iconBox).clip(RoundedCornerShape(or.radius)).background(bg), Alignment.Center) {
        Icon(icon, null, Modifier.size(Dims.icon), tint = tint)
    }
}

/**
 * 列表行（Material 3 列表项）：前置图标、标题、副标题、尾部（数值、徽章、开关或按钮）。最小高 56，整行可点时尾部默认带箭头。
 * @param leading 自定义前置块（迷你路线图、插件首字），给了就不画 [icon]
 */
@Composable
fun ListRow(
    title: String,
    modifier: Modifier = Modifier,
    icon: ImageVector? = null,
    iconTint: Color = or.ink,
    subtitle: String? = null,
    subtitleColor: Color = or.ink2,
    leading: (@Composable () -> Unit)? = null,
    enabled: Boolean = true,
    chevron: Boolean = true,
    titleMaxLines: Int = 2,
    onClick: (() -> Unit)? = null,
    trailing: (@Composable RowScope.() -> Unit)? = null,
) {
    Row(modifier.fillMaxWidth().heightIn(min = Dims.row).clip(RoundedCornerShape(or.radius))
        .then(if (onClick != null) Modifier.clickable(enabled = enabled, onClick = onClick) else Modifier).padding(vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        when {
            leading != null -> leading()
            icon != null -> IconBox(icon, tint = if (enabled) iconTint else or.ink2)
        }
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.bodyLarge, color = if (enabled) or.ink else or.ink2, maxLines = titleMaxLines, overflow = TextOverflow.Ellipsis)
            subtitle?.let { Text(it, fontSize = 13.sp, color = subtitleColor, maxLines = 2, overflow = TextOverflow.Ellipsis) }
        }
        trailing?.invoke(this)
        if (onClick != null && chevron) Icon(OrIcons.Chevron, null, Modifier.size(20.dp), tint = or.ink2)
    }
}

/** 列表行尾部的数值（「4 页」「248 W」） */
@Composable
fun RowValue(text: String, color: Color = or.ink2) = Text(text, style = MaterialTheme.typography.bodyMedium, color = color, maxLines = 1)

/**
 * 分组卡片：小标题在卡片外，卡片里放列表行。白天是白底加 1 单位细线（C 的白纸黑字），夜间是圆角深色块（B）。
 * 卡片里不再套卡片。
 */
@Composable
fun SectionCard(title: String?, modifier: Modifier = Modifier, action: (@Composable RowScope.() -> Unit)? = null, content: @Composable ColumnScope.() -> Unit) {
    Column(modifier.fillMaxWidth()) {
        if (title != null || action != null) Row(Modifier.fillMaxWidth().padding(start = 4.dp, bottom = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(title.orEmpty(), Modifier.weight(1f), style = MaterialTheme.typography.labelMedium, color = or.ink2, fontWeight = FontWeight.Medium)
            action?.invoke(this)
        }
        val shape = RoundedCornerShape(or.radius + 4.dp)
        Column(Modifier.fillMaxWidth().clip(shape).background(if (or.dark) or.block else or.bg)
            .then(if (or.dark) Modifier else Modifier.border(1.dp, or.line, shape))
            .padding(horizontal = 14.dp, vertical = 6.dp), content = content)
    }
}

/** 卡片里一句说明（必要的才留）：小号次要字，带信息图标 */
@Composable
fun Note(text: String, modifier: Modifier = Modifier, icon: ImageVector = OrIcons.Info, color: Color = or.ink2) {
    Row(modifier.fillMaxWidth().padding(vertical = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Icon(icon, null, Modifier.size(16.dp).padding(top = 1.dp), tint = color)
        Text(text, Modifier.weight(1f), fontSize = 13.sp, color = color, lineHeight = 18.sp)
    }
}

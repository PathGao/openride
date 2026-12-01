package io.github.pathgao.openride.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Row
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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import io.github.pathgao.openride.ui.OrIcons
import io.github.pathgao.openride.ui.or

/** 横条提示：断开、偏航、过期。颜色从不单独表意，条上总有图标和文字 */
enum class BannerKind { ERROR, WARN, ROAD, INFO }

/**
 * 横条提示。ERROR、WARN、ROAD 实底（断开、失败、偏航要一眼看到），INFO 浅底。左侧图标随种类，右侧可放一个文字操作。
 */
@Composable
fun Banner(text: String, kind: BannerKind, modifier: Modifier = Modifier, action: (@Composable () -> Unit)? = null) {
    val (bg, fg) = when (kind) {
        BannerKind.ERROR -> or.err to or.onErr
        BannerKind.WARN -> or.warn to or.onWarn
        BannerKind.ROAD -> or.road to or.onBright
        BannerKind.INFO -> (if (or.dark) or.block else or.block) to or.ink
    }
    val icon = when (kind) { BannerKind.ERROR -> OrIcons.Error; BannerKind.WARN -> OrIcons.Warning; BannerKind.ROAD -> OrIcons.Navigation; BannerKind.INFO -> OrIcons.Info }
    Row(modifier.fillMaxWidth().clip(RoundedCornerShape(or.radius)).background(bg).heightIn(min = 48.dp).padding(start = 12.dp, end = 6.dp, top = 8.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Icon(icon, null, Modifier.padding(end = 10.dp).size(20.dp), tint = fg)
        Text(text, Modifier.weight(1f), color = fg, style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.Medium))
        action?.invoke()
    }
}

/** 横条右侧的文字操作（48 触控区） */
@Composable
fun BannerAction(text: String, color: Color, onClick: () -> Unit) {
    Text(text, Modifier.clip(RoundedCornerShape(6.dp)).clickable(onClick = onClick).heightIn(min = 40.dp).padding(horizontal = 10.dp, vertical = 10.dp),
        color = color, fontWeight = FontWeight.Bold)
}

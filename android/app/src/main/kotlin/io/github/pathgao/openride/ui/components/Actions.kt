package io.github.pathgao.openride.ui.components

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.pathgao.openride.ui.Dims
import io.github.pathgao.openride.ui.or

/**
 * 按钮的分量。ROAD 只给和路有关的主操作（开始导航、发到码表）；STRONG 是其他主操作；TONAL 次要；OUTLINE 并列的另一个选择；
 * DANGER 破坏性操作（字用错误红，不铺满红底）。
 */
enum class ButtonKind { ROAD, STRONG, TONAL, OUTLINE, DANGER }

private data class BtnColors(val bg: Color, val fg: Color, val border: Color?)

@Composable
private fun btn(kind: ButtonKind) = when (kind) {
    ButtonKind.ROAD -> BtnColors(or.road, or.onBright, null)
    ButtonKind.STRONG -> BtnColors(or.strong, or.onStrong, null)
    ButtonKind.TONAL -> BtnColors(if (or.dark) or.line else or.block, or.ink, null)
    ButtonKind.OUTLINE -> BtnColors(Color.Transparent, or.ink, or.line)
    ButtonKind.DANGER -> BtnColors(if (or.dark) or.errSoft else or.errSoft, or.err, null)
}

/** 带图标的按钮。[large] 是全宽主按钮的 56 高，其余 48 */
@Composable
fun ActionButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, icon: ImageVector? = null, kind: ButtonKind = ButtonKind.STRONG,
                 enabled: Boolean = true, large: Boolean = false) {
    val c = btn(kind)
    Button(onClick, modifier.heightIn(min = if (large) Dims.buttonLarge else Dims.touch), enabled = enabled,
        shape = if (large) RoundedCornerShape(or.radius + 4.dp) else CircleShape,
        colors = ButtonDefaults.buttonColors(containerColor = c.bg, contentColor = c.fg, disabledContainerColor = if (or.dark) or.block else or.block, disabledContentColor = or.ink2),
        border = c.border?.let { BorderStroke(1.dp, it) }, contentPadding = PaddingValues(horizontal = 18.dp)) {
        icon?.let { Icon(it, null, Modifier.padding(end = 8.dp).size(20.dp)) }
        Text(text, fontSize = if (large) 17.sp else 15.sp, fontWeight = FontWeight.Bold)
    }
}

/** 只有图标的操作（48 触控区，块色圆底）。[desc] 给读屏 */
@Composable
fun IconAction(icon: ImageVector, desc: String, onClick: () -> Unit, modifier: Modifier = Modifier, kind: ButtonKind = ButtonKind.TONAL, enabled: Boolean = true) {
    val c = btn(kind)
    Box(modifier.size(Dims.touch).clip(CircleShape).background(if (enabled) c.bg else or.block).then(c.border?.let { Modifier.border(1.dp, it, CircleShape) } ?: Modifier)
        .clickable(enabled = enabled, onClick = onClick), Alignment.Center) {
        Icon(icon, desc, Modifier.size(22.dp), tint = if (enabled) c.fg else or.ink2)
    }
}

/**
 * 大号圆形操作（骑行中、导航中的拇指区：暂停、继续、结束）：72 圆 + 下方文字。Strava 记录页的做法。
 */
@Composable
fun BigAction(icon: ImageVector, label: String, onClick: () -> Unit, modifier: Modifier = Modifier, kind: ButtonKind = ButtonKind.STRONG, size: Int = 72) {
    val c = btn(kind)
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Box(Modifier.size(size.dp).clip(CircleShape).background(c.bg).then(c.border?.let { Modifier.border(1.5.dp, it, CircleShape) } ?: Modifier)
            .clickable(onClick = onClick), Alignment.Center) {
            Icon(icon, label, Modifier.size((size * .42f).dp), tint = c.fg)
        }
        Text(label, fontSize = 13.sp, color = or.ink, fontWeight = FontWeight.Medium)
    }
}

/** 底部操作区：一排大号圆形操作，等分居中，文字底对齐 */
@Composable
fun ActionDock(modifier: Modifier = Modifier, content: @Composable () -> Unit) {
    Row(modifier.padding(vertical = 8.dp), horizontalArrangement = Arrangement.SpaceEvenly, verticalAlignment = Alignment.Bottom) { content() }
}

package io.github.pathgao.openride.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp

/*
 * 视觉方向 A「导航橙」（docs/design/visual.md，提案）：橙色给导航和主操作，蓝色是连接，警告黄、错误红不用橙色系。
 * 码表屏和 App 同一套色相，明度按载体校准。浅色主题的 primary 是深一档的橙（对白底 4.7:1，够做文字：标签页、
 * 描边按钮、文字按钮都用它）；亮橙只铺在主操作按钮上，配近黑字（accentButtonColors）。
 */
private val Light = lightColorScheme(
    primary = Color(0xFFB85A00), onPrimary = Color.White,
    primaryContainer = Color(0xFFFFE3C4), onPrimaryContainer = Color(0xFF3A1D00),
    secondary = Color(0xFF1F5FD6), onSecondary = Color.White,
    secondaryContainer = Color(0xFFE2DED7), onSecondaryContainer = Color(0xFF141414),   // 滑条未选的一段等，中性灰不带紫
    tertiary = Color(0xFFA85300), onTertiary = Color.White,
    background = Color(0xFFF5F3EF), onBackground = Color(0xFF141414),
    surface = Color.White, onSurface = Color(0xFF141414),
    surfaceVariant = Color(0xFFEFECE6), onSurfaceVariant = Color(0xFF545A62), surfaceContainerHighest = Color(0xFFE2DED7),
    outline = Color(0xFFC9C4BB), outlineVariant = Color(0xFFE2DED7),
    error = Color(0xFFD0103A), onError = Color.White,
)

private val Dark = darkColorScheme(
    primary = Color(0xFFFF9A2E), onPrimary = Color(0xFF1A0E00),
    primaryContainer = Color(0xFF4A2600), onPrimaryContainer = Color(0xFFFFDDB8),
    secondary = Color(0xFF5AA2FF), onSecondary = Color(0xFF001A40),
    secondaryContainer = Color(0xFF2E3136), onSecondaryContainer = Color(0xFFF2F3F5),
    tertiary = Color(0xFFFFB866), onTertiary = Color(0xFF2A1400),
    background = Color(0xFF0E0F11), onBackground = Color(0xFFF2F3F5),
    surface = Color(0xFF1A1C1F), onSurface = Color(0xFFF2F3F5),
    surfaceVariant = Color(0xFF24272B), onSurfaceVariant = Color(0xFFB4B9C0), surfaceContainerHighest = Color(0xFF2E3136),
    outline = Color(0xFF4A4E55), outlineVariant = Color(0xFF2E3136),
    error = Color(0xFFFF4D6A), onError = Color(0xFF2A0008),
)

private val shapes = Shapes(
    small = RoundedCornerShape(10.dp), medium = RoundedCornerShape(14.dp), large = RoundedCornerShape(18.dp),
)

@Composable
fun OpenrideTheme(content: @Composable () -> Unit) =
    MaterialTheme(colorScheme = if (isSystemInDarkTheme()) Dark else Light, shapes = shapes, content = content)

/** 主操作按钮：亮橙底、近黑字（对比 7.8:1，深色主题 8.7:1），和码表上转向卡、选中行同一块橙 */
@Composable
fun accentButtonColors() = ButtonDefaults.buttonColors(
    containerColor = if (isSystemInDarkTheme()) Color(0xFFFF9A2E) else Color(0xFFFF8A00), contentColor = Color(0xFF141414),
)

/** 一组设置：白卡片，组和组之间靠页面底色分开，组内不再画分隔线 */
@Composable
fun Section(title: String, content: @Composable ColumnScope.() -> Unit) {
    Surface(Modifier.fillMaxWidth(), shape = MaterialTheme.shapes.large, color = MaterialTheme.colorScheme.surface) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(title, style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold))
            content()
        }
    }
}

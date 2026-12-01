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
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.font.Typeface
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/*
 * App 的两套配色（docs/design/app.md 第 7 节，提案）。白天按码表方向 C：白底黑字，橙色只表示「路」（路线、导航按钮），
 * 其余主操作用黑；数据格按区间整格上色。夜间按方向 B：深色底、圆角块、橙色发光读数。跟随系统深浅色。
 * 色值只在这里写一份；码表色表定稿（visual.md）后在这里对齐。
 */
@Immutable
data class OrColors(
    val dark: Boolean,
    val bg: Color, val block: Color, val ink: Color, val ink2: Color, val line: Color,
    /** 路线、导航按钮底；夜间也是读数的发光色 */
    val road: Color,
    /** 和路有关的文字（「导航中」），白天要深一档才够对比 */
    val roadText: Color,
    /** 和路无关的主操作 */
    val strong: Color, val onStrong: Color,
    val blue: Color, val ok: Color, val err: Color, val warn: Color, val onWarn: Color,
    val radius: Dp,
    val map: MapColors,
)

@Immutable
data class MapColors(val land: Color, val block: Color, val park: Color, val water: Color, val road: Color, val edge: Color, val label: Color, val routeCase: Color)

val Day = OrColors(
    dark = false,
    bg = Color(0xFFFFFFFF), block = Color(0xFFF3F3F1), ink = Color(0xFF141414), ink2 = Color(0xFF545A62), line = Color(0xFFE2E0DB),
    road = Color(0xFFFF8A00), roadText = Color(0xFFB85A00), strong = Color(0xFF141414), onStrong = Color.White,
    blue = Color(0xFF1F5FD6), ok = Color(0xFF1A7F37), err = Color(0xFFD0103A), warn = Color(0xFFFFD400), onWarn = Color(0xFF141414),
    radius = 8.dp,
    map = MapColors(Color(0xFFF6F4EF), Color(0xFFECE9E2), Color(0xFFD9EDCF), Color(0xFFBFDDF5), Color.White, Color(0xFFD8D3CA), Color(0xFF6B6F75), Color(0x597A4100)),
)

val Night = OrColors(
    dark = true,
    bg = Color(0xFF0E1114), block = Color(0xFF1A2026), ink = Color(0xFFF2F4F6), ink2 = Color(0xFF8D97A1), line = Color(0xFF2A323A),
    road = Color(0xFFFF9A2E), roadText = Color(0xFFFF9A2E), strong = Color(0xFFF2F4F6), onStrong = Color(0xFF0E1114),
    blue = Color(0xFF5AA2FF), ok = Color(0xFF3EDB5A), err = Color(0xFFFF4D6A), warn = Color(0xFFFFD84A), onWarn = Color(0xFF141414),
    radius = 14.dp,
    map = MapColors(Color(0xFF12171B), Color(0xFF182027), Color(0xFF16281F), Color(0xFF132C44), Color(0xFF34404C), Color(0xFF0E1114), Color(0xFF8D97A1), Color(0x99000000)),
)

/** 区间色 Z1–Z7（visual.md 2.2，心率用前五个）。色片上的字一律近黑 */
val ZONES = listOf(0xFF9AA0A6, 0xFF2F7DF0, 0xFF1FA34A, 0xFFF2C200, 0xFFE5262B, 0xFFE0359F, 0xFF9B6BFF).map(::Color)

val LocalOr = staticCompositionLocalOf { Day }

/** 当前配色。`or.road` 这样取 */
val or: OrColors @Composable get() = LocalOr.current

private fun scheme(c: OrColors) = if (c.dark) darkColorScheme(
    // 夜间 B：选中、开关、当前页用橙
    primary = c.road, onPrimary = Color(0xFF141414), primaryContainer = Color(0xFF4A2600), onPrimaryContainer = Color(0xFFFFDDB8),
    secondary = c.blue, onSecondary = Color(0xFF001A40), secondaryContainer = Color(0xFF2A323A), onSecondaryContainer = c.ink,
    background = c.bg, onBackground = c.ink, surface = c.block, onSurface = c.ink,
    surfaceVariant = Color(0xFF222A31), onSurfaceVariant = c.ink2, surfaceContainerHighest = Color(0xFF2A323A),
    surfaceContainer = c.block, surfaceContainerHigh = Color(0xFF222A31),
    outline = Color(0xFF46505A), outlineVariant = c.line, error = c.err, onError = Color(0xFF2A0008),
) else lightColorScheme(
    // 白天 C：橙色只给路，开关、单选、标签页这些用黑
    primary = c.strong, onPrimary = c.onStrong, primaryContainer = c.block, onPrimaryContainer = c.ink,
    secondary = c.blue, onSecondary = Color.White, secondaryContainer = Color(0xFFE2E0DB), onSecondaryContainer = c.ink,
    background = c.bg, onBackground = c.ink, surface = c.bg, onSurface = c.ink,
    surfaceVariant = c.block, onSurfaceVariant = c.ink2, surfaceContainerHighest = Color(0xFFE2E0DB),
    surfaceContainer = c.block, surfaceContainerHigh = c.block,
    outline = Color(0xFFBDB8AF), outlineVariant = c.line, error = c.err, onError = Color.White,
)

private val type = Typography().let { t ->
    t.copy(
        headlineSmall = t.headlineSmall.copy(fontSize = 22.sp, fontWeight = FontWeight.Bold),
        titleLarge = t.titleLarge.copy(fontSize = 20.sp, fontWeight = FontWeight.Bold),
        titleMedium = t.titleMedium.copy(fontSize = 16.sp, fontWeight = FontWeight.Bold),
        bodyLarge = t.bodyLarge.copy(fontSize = 16.sp),
        labelMedium = t.labelMedium.copy(fontSize = 13.sp),
    )
}

/** 数字用窄体粗字，和码表的 Roboto Condensed Bold 一致（ui.md 14.2）；安卓自带的 sans-serif-condensed 就是它 */
val NumericFont = FontFamily(Typeface(android.graphics.Typeface.create("sans-serif-condensed", android.graphics.Typeface.BOLD)))

/** 大数字：窄体、粗、等宽数字 */
val Numeric = TextStyle(fontFamily = NumericFont, fontWeight = FontWeight.Bold, fontFeatureSettings = "tnum")

@Composable
fun OpenrideTheme(dark: Boolean = isSystemInDarkTheme(), content: @Composable () -> Unit) {
    val c = if (dark) Night else Day
    CompositionLocalProvider(LocalOr provides c) {
        MaterialTheme(colorScheme = scheme(c), typography = type,
            shapes = Shapes(small = RoundedCornerShape(c.radius), medium = RoundedCornerShape(c.radius), large = RoundedCornerShape(c.radius + 4.dp)),
            content = content)
    }
}

/** 和路有关的主操作（开始导航、发到码表）：橙底近黑字（7.8:1，夜间 8.7:1） */
@Composable
fun roadButtonColors() = ButtonDefaults.buttonColors(containerColor = or.road, contentColor = Color(0xFF141414))

/** 和路无关的主操作（连接码表、搜索、下载、开始录制）：白天黑底白字，夜间白底黑字 */
@Composable
fun strongButtonColors() = ButtonDefaults.buttonColors(containerColor = or.strong, contentColor = or.onStrong)

/**
 * 一组设置。白天：白底、小标题、组之间留白（C 的白纸黑字）；夜间：圆角深色块（B）。
 */
@Composable
fun Section(title: String?, content: @Composable ColumnScope.() -> Unit) {
    Column(Modifier.fillMaxWidth()) {
        if (title != null) Text(title, Modifier.padding(start = 4.dp, bottom = 6.dp), style = MaterialTheme.typography.labelMedium, color = or.ink2)
        Surface(Modifier.fillMaxWidth(), shape = RoundedCornerShape(or.radius + 4.dp), color = if (or.dark) or.block else or.bg,
            border = if (or.dark) null else androidx.compose.foundation.BorderStroke(1.dp, or.line)) {
            Column(Modifier.padding(horizontal = 16.dp, vertical = 12.dp), verticalArrangement = Arrangement.spacedBy(8.dp), content = content)
        }
    }
}

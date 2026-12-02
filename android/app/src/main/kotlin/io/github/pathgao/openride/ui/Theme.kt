package io.github.pathgao.openride.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.font.Typeface
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/*
 * App 的两套配色和尺寸（docs/design/app.md 第 7 节）。白天按码表方向 C：白底黑字，橙色只表示「路」（路线、导航按钮），
 * 其余主操作用黑；数据格按区间整格上色，格间留白加 1 单位细线。夜间按方向 B：深色底、圆角块、橙色发光读数。跟随系统深浅色。
 * 色值和尺寸只在这里写一份，页面和 ui/components 只从这里取。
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
    /** 错误红实底上的字 */
    val onErr: Color,
    /** 警告色当字用（白天黄字在白底上看不清，换深黄） */
    val warnText: Color,
    /** 橙色、区间色、黄色这些亮底上的字：一律近黑 */
    val onBright: Color,
    /** 徽章和提示条的浅底（状态色的低饱和版本），上面放对应的状态色字 */
    val okSoft: Color, val errSoft: Color, val warnSoft: Color, val roadSoft: Color, val blueSoft: Color,
    /** 页眉：白天是 C 的黑色粗页眉，夜间和页面同底 */
    val header: Color, val onHeader: Color, val onHeader2: Color,
    /** 圆角：白天偏方正，夜间是 B 的圆角块 */
    val radius: Dp,
    /** 数据格：格间距和格子圆角。白天 4 单位留白 + 1 单位线（码表 C），夜间 8 单位留白的圆角块（B） */
    val tileGap: Dp, val tileRadius: Dp,
    val map: MapColors,
)

@Immutable
data class MapColors(val land: Color, val block: Color, val park: Color, val water: Color, val road: Color, val edge: Color, val label: Color, val routeCase: Color)

private val NearBlack = Color(0xFF141414)

val Day = OrColors(
    dark = false,
    bg = Color(0xFFFFFFFF), block = Color(0xFFF3F3F1), ink = NearBlack, ink2 = Color(0xFF545A62), line = Color(0xFFC9C4BB),
    road = Color(0xFFFF8A00), roadText = Color(0xFFB85A00), strong = NearBlack, onStrong = Color.White,
    blue = Color(0xFF1F5FD6), ok = Color(0xFF1A7F37), err = Color(0xFFD0103A), warn = Color(0xFFFFD400), onWarn = NearBlack, onErr = Color.White,
    warnText = Color(0xFF7A5F00), onBright = NearBlack,
    okSoft = Color(0xFFE2F2E6), errSoft = Color(0xFFFBE3E8), warnSoft = Color(0xFFFFF3B8), roadSoft = Color(0xFFFFEAD1), blueSoft = Color(0xFFE2EBFB),
    header = NearBlack, onHeader = Color.White, onHeader2 = Color(0xFFB4B9C0),
    radius = 8.dp, tileGap = 4.dp, tileRadius = 2.dp,
    map = MapColors(Color(0xFFF6F4EF), Color(0xFFECE9E2), Color(0xFFD9EDCF), Color(0xFFBFDDF5), Color.White, Color(0xFFD8D3CA), Color(0xFF6B6F75), Color(0x597A4100)),
)

val Night = OrColors(
    dark = true,
    bg = Color(0xFF0E1114), block = Color(0xFF1A2026), ink = Color(0xFFF2F4F6), ink2 = Color(0xFF8D97A1), line = Color(0xFF2A323A),
    road = Color(0xFFFF9A2E), roadText = Color(0xFFFF9A2E), strong = Color(0xFFF2F4F6), onStrong = Color(0xFF0E1114),
    blue = Color(0xFF5AA2FF), ok = Color(0xFF3EDB5A), err = Color(0xFFFF4D6A), warn = Color(0xFFFFD84A), onWarn = NearBlack, onErr = Color(0xFF1A0006),
    warnText = Color(0xFFFFD84A), onBright = Color(0xFF000000),
    okSoft = Color(0xFF16301F), errSoft = Color(0xFF3A1720), warnSoft = Color(0xFF363016), roadSoft = Color(0xFF3A2510), blueSoft = Color(0xFF15263D),
    header = Color(0xFF0E1114), onHeader = Color(0xFFF2F4F6), onHeader2 = Color(0xFF8D97A1),
    radius = 14.dp, tileGap = 8.dp, tileRadius = 14.dp,
    map = MapColors(Color(0xFF12171B), Color(0xFF182027), Color(0xFF16281F), Color(0xFF132C44), Color(0xFF34404C), Color(0xFF0E1114), Color(0xFF8D97A1), Color(0x99000000)),
)

/**
 * 区间色 Z1–Z7，和码表 visual.md 2.2 一一对应（心率用前五个）。App 是自发光屏，取比码表略深、略饱和的一档，色相不变：
 *
 * | 级 | 码表 | App | 色相 |
 * |---|---|---|---|
 * | Z1 灰 | #D5D9DE | #C2C7CE | — |
 * | Z2 蓝 | #74A8FF | #5C97FF | 218° |
 * | Z3 绿 | #80D693 | #5CCB76 | 133° |
 * | Z4 黄 | #FFE24D | #FFD91A | 50° |
 * | Z5 红 | #FF6F8A | #FF5A78 | 349° |
 * | Z6 洋红 | #EB8AE6 | #E26ADC | 303° |
 * | Z7 紫 | #D2C2FF | #B9A0FF | 256° |
 *
 * 色片上的字一律近黑（对比度 6.1 以上）。两套主题共用。
 */
val ZONES = listOf(0xFFC2C7CE, 0xFF5C97FF, 0xFF5CCB76, 0xFFFFD91A, 0xFFFF5A78, 0xFFE26ADC, 0xFFB9A0FF).map(::Color)

/** 码表屏的预览（数据页缩略、插件预览、码表外形图）：按码表白天屏画，不随 App 深浅色变 */
object DeviceScreen {
    val bg = Color.White
    val ink = NearBlack
    val ink2 = Color(0xFF545A62)
    val line = NearBlack
    val alert = Color(0xFFFFD400)
    val body = Color(0xFF26292D)
    val bodyTop = Color(0xFF3A3E44)
    val edgeOff = Color(0xFF55595F)
    /** 数据页预览：格间 1 单位细线和码表白天 C_LINE 一样（firmware/ui/ui.c） */
    val hairline = Color(0xFFC9C4BB)
    /** 插件格右上角的蓝三角（C_LINK） */
    val link = Color(0xFF1F5FD6)
    /** 区间号签 Z1–Z7，取固件 ui_zone_rgb 现在的值，预览和模拟器截图一致 */
    val zones = listOf(0xFF9AA0A6, 0xFF2F7DF0, 0xFF1FA34A, 0xFFF2C200, 0xFFE5262B, 0xFFE0359F, 0xFF9B6BFF).map(::Color)
}

/** 和主题无关的尺寸。触控区不小于 48，列表行不小于 56（app.md 第 6 节） */
object Dims {
    val touch = 48.dp
    val row = 56.dp
    val page = 16.dp
    val button = 52.dp
    val buttonLarge = 56.dp
    val iconBox = 40.dp
    val icon = 22.dp
    val bigAction = 72.dp
    val sectionGap = 20.dp
}

val LocalOr = staticCompositionLocalOf { Day }

/** 当前配色。`or.road` 这样取 */
val or: OrColors @Composable get() = LocalOr.current

private fun scheme(c: OrColors) = if (c.dark) darkColorScheme(
    // 夜间 B：选中、开关、当前页用橙
    primary = c.road, onPrimary = c.onBright, primaryContainer = c.roadSoft, onPrimaryContainer = c.road,
    secondary = c.blue, onSecondary = Color(0xFF001A40), secondaryContainer = c.line, onSecondaryContainer = c.ink,
    background = c.bg, onBackground = c.ink, surface = c.block, onSurface = c.ink,
    surfaceVariant = Color(0xFF222A31), onSurfaceVariant = c.ink2, surfaceContainerHighest = c.line,
    surfaceContainer = c.block, surfaceContainerHigh = Color(0xFF222A31),
    outline = Color(0xFF46505A), outlineVariant = c.line, error = c.err, onError = c.onErr,
) else lightColorScheme(
    // 白天 C：橙色只给路，开关、单选、标签页这些用黑
    primary = c.strong, onPrimary = c.onStrong, primaryContainer = c.block, onPrimaryContainer = c.ink,
    secondary = c.blue, onSecondary = Color.White, secondaryContainer = Color(0xFFE2E0DB), onSecondaryContainer = c.ink,
    background = c.bg, onBackground = c.ink, surface = c.bg, onSurface = c.ink,
    surfaceVariant = c.block, onSurfaceVariant = c.ink2, surfaceContainerHighest = Color(0xFFE2E0DB),
    surfaceContainer = c.block, surfaceContainerHigh = c.block,
    outline = Color(0xFFBDB8AF), outlineVariant = c.line, error = c.err, onError = c.onErr,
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
fun roadButtonColors() = ButtonDefaults.buttonColors(containerColor = or.road, contentColor = or.onBright)

/** 和路无关的主操作（连接码表、搜索、下载、开始录制）：白天黑底白字，夜间白底黑字 */
@Composable
fun strongButtonColors() = ButtonDefaults.buttonColors(containerColor = or.strong, contentColor = or.onStrong)

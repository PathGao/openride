package io.github.pathgao.openride.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import io.github.pathgao.openride.ui.components.StatusBadge
import io.github.pathgao.openride.ui.components.Tone

/**
 * 页眉。白天是方向 C 的黑色粗页眉（白字），夜间按 B 和页面同底。状态栏也铺同一个颜色
 */
@Composable
fun Header(title: String, onBack: (() -> Unit)? = null, actions: @Composable RowScope.() -> Unit = {}) {
    StatusBarIcons(darkIcons = false)
    Row(Modifier.fillMaxWidth().background(or.header).statusBarsPadding().height(56.dp).padding(start = if (onBack == null) 16.dp else 4.dp, end = 4.dp),
        verticalAlignment = Alignment.CenterVertically) {
        onBack?.let { IconButton(onClick = it) { Icon(OrIcons.Back, "返回", tint = or.onHeader) } }
        Text(title, Modifier.weight(1f), style = MaterialTheme.typography.titleLarge, color = or.onHeader, maxLines = 1, overflow = TextOverflow.Ellipsis)
        actions()
    }
}

/** 二级页：页眉带返回，内容可滚动 */
@Composable
fun SubPage(title: String, onBack: () -> Unit, actions: @Composable RowScope.() -> Unit = {}, content: @Composable ColumnScope.() -> Unit) =
    TabPage(title, onBack, actions, content)

/** 标签页或二级页的骨架：页眉 + 可滚动内容 */
@Composable
fun TabPage(title: String, onBack: (() -> Unit)? = null, actions: @Composable RowScope.() -> Unit = {}, content: @Composable ColumnScope.() -> Unit) {
    Column(Modifier.fillMaxSize().background(or.bg)) {
        Header(title, onBack, actions)
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = Dims.page).padding(top = Dims.page, bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(Dims.sectionGap), content = content)
    }
}

/** 状态栏图标深浅跟着页面顶部：黑色页眉上用浅色图标，白天的地图上用深色图标 */
@Composable
fun StatusBarIcons(darkIcons: Boolean) {
    val view = androidx.compose.ui.platform.LocalView.current
    if (!view.isInEditMode) androidx.compose.runtime.SideEffect {
        val window = (view.context as? android.app.Activity)?.window ?: return@SideEffect
        androidx.core.view.WindowCompat.getInsetsController(window, view).isAppearanceLightStatusBars = darkIcons
    }
}

/** 演示数据的标记：中性徽章 */
@Composable
fun DemoTag(modifier: Modifier = Modifier) = StatusBadge("演示数据", Tone.NEUTRAL, modifier, icon = OrIcons.Code)

fun hms(s: Int) = if (s >= 3600) "%d:%02d:%02d".format(s / 3600, s / 60 % 60, s % 60) else "%d:%02d".format(s / 60, s % 60)
fun hm(s: Int) = "%d:%02d".format(s / 3600, s / 60 % 60)
fun relativeDay(days: Int) = when (days) { 0 -> "今天"; 1 -> "昨天"; 2 -> "前天"; in 3..6 -> "$days 天前"; else -> "${days / 7} 周前" }

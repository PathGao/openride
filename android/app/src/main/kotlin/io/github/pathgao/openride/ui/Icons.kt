package io.github.pathgao.openride.ui

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.addPathNodes
import androidx.compose.ui.unit.dp

/** 线条图标，24 格，2 单位描边。用 Icon(tint) 上色。项目不依赖 material-icons，几个图标自己画 */
private fun line(name: String, vararg paths: String) = ImageVector.Builder(name, 24.dp, 24.dp, 24f, 24f).apply {
    paths.forEach { d ->
        addPath(addPathNodes(d), stroke = SolidColor(Color.Black), strokeLineWidth = 2f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round)
    }
}.build()

private fun solid(name: String, d: String) = ImageVector.Builder(name, 24.dp, 24.dp, 24f, 24f).apply {
    addPath(addPathNodes(d), fill = SolidColor(Color.Black))
}.build()

object OrIcons {
    val Ride = line("ride", "M5.5 17.5m-3.5 0a3.5 3.5 0 1 0 7 0a3.5 3.5 0 1 0 -7 0", "M18.5 17.5m-3.5 0a3.5 3.5 0 1 0 7 0a3.5 3.5 0 1 0 -7 0",
        "M5.5 17.5 L9 9 H16 L18.5 17.5", "M9 9 L12.5 17.5 L16 9", "M7.5 6 H10.5", "M15 6 H17.5 L16 9")
    val Route = line("route", "M6 18.5m-2.5 0a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0 -5 0", "M18 5.5m-2.5 0a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0 -5 0",
        "M6 16 V12 a3 3 0 0 1 3 -3 h6 a3 3 0 0 0 3 -3")
    val History = line("history", "M3 20 H21", "M6 20 V12", "M11 20 V5", "M16 20 V9", "M20 20 V14")
    val Device = line("device", "M8.5 2.5 H15.5 L19 7 V20 a1.5 1.5 0 0 1 -1.5 1.5 H6.5 A1.5 1.5 0 0 1 5 20 V7 Z", "M8 10 H16 V18 H8 Z")
    val Gear = line("gear", "M12 12m-3 0a3 3 0 1 0 6 0a3 3 0 1 0 -6 0",
        "M19.4 15 a1.7 1.7 0 0 0 .3 1.8 l.1 .1 a2 2 0 1 1 -2.8 2.8 l-.1 -.1 a1.7 1.7 0 0 0 -1.8 -.3 a1.7 1.7 0 0 0 -1 1.5 V21 a2 2 0 1 1 -4 0 v-.1 a1.7 1.7 0 0 0 -1.1 -1.5 a1.7 1.7 0 0 0 -1.8 .3 l-.1 .1 a2 2 0 1 1 -2.8 -2.8 l.1 -.1 a1.7 1.7 0 0 0 .3 -1.8 a1.7 1.7 0 0 0 -1.5 -1 H3 a2 2 0 1 1 0 -4 h.1 a1.7 1.7 0 0 0 1.5 -1.1 a1.7 1.7 0 0 0 -.3 -1.8 l-.1 -.1 a2 2 0 1 1 2.8 -2.8 l.1 .1 a1.7 1.7 0 0 0 1.8 .3 H9 a1.7 1.7 0 0 0 1 -1.5 V3 a2 2 0 1 1 4 0 v.1 a1.7 1.7 0 0 0 1 1.5 a1.7 1.7 0 0 0 1.8 -.3 l.1 -.1 a2 2 0 1 1 2.8 2.8 l-.1 .1 a1.7 1.7 0 0 0 -.3 1.8 V9 a1.7 1.7 0 0 0 1.5 1 H21 a2 2 0 1 1 0 4 h-.1 a1.7 1.7 0 0 0 -1.5 1 Z")
    val Back = line("back", "M15 5 L8 12 L15 19")
    val Chevron = line("chevron", "M9 5 L16 12 L9 19")
    val Search = line("search", "M11 11m-6.5 0a6.5 6.5 0 1 0 13 0a6.5 6.5 0 1 0 -13 0", "M16 16 L20.5 20.5")
    val Close = line("close", "M6 6 L18 18", "M18 6 L6 18")
    val Plus = line("plus", "M12 5 V19", "M5 12 H19")
    val TurnRight = solid("turn", "M6 21 V12 a2 2 0 0 1 2 -2 H15 V6 L21 12 L15 18 V14 H10 V21 Z")
}

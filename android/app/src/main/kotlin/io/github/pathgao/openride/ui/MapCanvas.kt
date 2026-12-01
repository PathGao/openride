package io.github.pathgao.openride.ui

import androidx.compose.foundation.Canvas
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke

/**
 * 示意地图（演示）：MapLibre 接入前（ANDROID M6）用 Canvas 画几个街区、公园、水面和道路。
 * 路线用橙色，是画面里唯一的橙色（「橙色 = 路」）。坐标 0..1，按控件的较长边铺满。
 *
 * @param route 路线折线，null 不画
 * @param pending 算路中：路线位置画灰色虚线骨架
 * @param stale 路线过期：路线降一档透明度
 */
@Composable
fun MapCanvas(modifier: Modifier, route: List<Pair<Float, Float>>?, pending: Boolean = false, stale: Boolean = false, me: Pair<Float, Float> = 0.2f to 0.95f) {
    val m = or.map
    val road = or.road
    val blue = or.blue
    val ink = or.ink
    val bg = or.bg
    Canvas(modifier.clipToBounds()) {
        val s = maxOf(size.width, size.height)
        // 路线居中：取路线外框的中心对准控件中心，但不让地图边露出来
        val cx = route?.let { r -> (r.minOf { it.first } + r.maxOf { it.first }) / 2 } ?: 0.5f
        val cy = route?.let { r -> (r.minOf { it.second } + r.maxOf { it.second }) / 2 } ?: 0.5f
        val ox = (size.width / 2 - cx * s).coerceIn(size.width - s, 0f)
        val oy = (size.height / 2 - cy * s).coerceIn(size.height - s, 0f)
        fun p(x: Float, y: Float) = Offset(ox + x * s, oy + y * s)
        drawRect(m.land)
        BLOCKS.forEach { (x, y, w, h) -> drawRoundRect(m.block, p(x, y), Size(w * s, h * s), CornerRadius(6f)) }
        drawRect(m.park, p(0.33f, 0.28f), Size(0.22f * s, 0.26f * s))
        drawRoundRect(m.water, p(0.72f, 0.74f), Size(0.4f * s, 0.3f * s), CornerRadius(80f))
        fun road(a: Offset, b: Offset, w: Float) { drawLine(m.edge, a, b, (w + 3f) * density); drawLine(m.road, a, b, w * density) }
        road(p(0f, 0.24f), p(1f, 0.24f), 9f); road(p(0.63f, 0f), p(0.63f, 1f), 9f); road(p(0f, 0.56f), p(1f, 0.56f), 9f)
        road(p(0.3f, 0f), p(0.3f, 1f), 5f); road(p(0f, 0.8f), p(1f, 0.8f), 5f); road(p(0f, 0.03f), p(1f, 0.15f), 4f)
        route?.let { pts ->
            val path = Path().apply { pts.forEachIndexed { i, (x, y) -> val o = p(x, y); if (i == 0) moveTo(o.x, o.y) else lineTo(o.x, o.y) } }
            if (pending) {
                drawPath(path, Color.Gray.copy(alpha = .7f), style = Stroke(5f * density, cap = StrokeCap.Round, join = StrokeJoin.Round, pathEffect = PathEffect.dashPathEffect(floatArrayOf(18f, 14f))))
            } else {
                val a = if (stale) .45f else 1f
                drawPath(path, m.routeCase.copy(alpha = m.routeCase.alpha * a), style = Stroke(9f * density, cap = StrokeCap.Round, join = StrokeJoin.Round))
                drawPath(path, road.copy(alpha = a), style = Stroke(6f * density, cap = StrokeCap.Round, join = StrokeJoin.Round))
                val end = p(pts.last().first, pts.last().second)
                drawCircle(ink, 8f * density, end); drawCircle(bg, 3.5f * density, end)
            }
        }
        me(p(me.first, me.second), blue)
    }
}

private fun DrawScope.me(o: Offset, blue: Color) {
    drawCircle(blue.copy(alpha = .2f), 16f * density, o)
    drawCircle(Color.White, 8f * density, o)
    drawCircle(blue, 6f * density, o)
}

private data class B(val x: Float, val y: Float, val w: Float, val h: Float)

private val BLOCKS = listOf(
    B(0.03f, 0.05f, 0.24f, 0.15f), B(0.36f, 0.04f, 0.23f, 0.17f), B(0.67f, 0.07f, 0.3f, 0.13f), B(0.06f, 0.28f, 0.2f, 0.24f),
    B(0.67f, 0.3f, 0.3f, 0.22f), B(0.06f, 0.6f, 0.2f, 0.16f), B(0.35f, 0.6f, 0.24f, 0.16f), B(0.67f, 0.6f, 0.3f, 0.12f),
    B(0.06f, 0.84f, 0.2f, 0.14f), B(0.35f, 0.84f, 0.24f, 0.14f),
)

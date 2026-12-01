package io.github.pathgao.openride.core.map

import io.github.pathgao.openride.link.DeviceHello
import kotlin.math.ceil
import kotlin.math.sqrt

/**
 * 栅格底图的边长（PROTOCOL §13.4）：按码表报的屏幕尺寸出一张正方形图，任意角度旋转后仍盖满屏幕，再留 10% 平移余量，
 * 取 ceil(对角线 × 1.1) 向上取整到 16 的倍数。240×320 → 448，320×480 → 640。固件 core/link.c 的 link_map_frame_side 同一公式。
 * 码表没报尺寸（0）时按 240×320；结果不超过 DeviceHello.map_frame_max_bytes。
 */
object FrameSize {
    fun side(width: Int, height: Int): Int {
        val w = if (width > 0 && height > 0) width else 240
        val h = if (width > 0 && height > 0) height else 320
        val s = ceil(sqrt(w.toDouble() * w + h.toDouble() * h) * 1.1).toInt()
        return (s + 15) / 16 * 16
    }

    fun side(device: DeviceHello): Int {
        val s = side(device.displayWidth, device.displayHeight)
        val max = device.mapFrameMaxBytes
        if (max <= 0) return s
        var fit = s
        while (fit > 16 && fit.toLong() * fit * 2 > max) fit -= 16
        return fit
    }
}

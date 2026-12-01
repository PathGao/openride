package io.github.pathgao.openride.map

import android.content.Context
import android.graphics.Bitmap
import io.github.pathgao.openride.core.map.FrameSize
import io.github.pathgao.openride.link.DeviceHello

/**
 * 高德出图（ANDROID 7.3 虚拟屏、7.5 静态图）。full 变体实现，foss 变体没有（[createAmapRaster] 返回 null）。
 * 坐标一律 GCJ-02：WGS-84 的转换只在 core/geo 一处（K8，M4 实现），调用方转好再传。
 * 前提：用户已同意隐私说明并调过高德的 updatePrivacyShow/Agree（6.6），否则不要创建。
 */
interface AmapRaster {
    /** [stable] 为 false 表示 3 s 内没等到两张相同的图，用的是最后一张（7.3「可能不全」） */
    class Frame(val bitmap: Bitmap, val stable: Boolean)

    /**
     * 虚拟屏上的高德 SDK 出图。[bearingDeg] 是相机 bearing，方向待核（A9）。[night] 由 core 的 mapNight 按码表此刻的配色算（7.1）。
     * 失败返回 null，由调用方计入降级（7.2）
     */
    suspend fun renderSdk(latGcj: Double, lonGcj: Double, zoom: Float, bearingDeg: Float, night: Boolean): Frame?

    /** 静态图：正北朝上，[zoom] 夹到 1–17。没有 Web Key、请求失败或返回的不是图片时返回 null */
    suspend fun fetchStatic(latGcj: Double, lonGcj: Double, zoom: Int): Bitmap?

    fun close()
}

/** 按连上的码表出图：正方形，边长按它的屏幕尺寸算（PROTOCOL §13.4，[FrameSize]），2.8 寸 448，3.5 寸 640。 */
fun createAmapRaster(ctx: Context, device: DeviceHello): AmapRaster? = FrameSize.side(device).let { createAmapRaster(ctx, it, it) }

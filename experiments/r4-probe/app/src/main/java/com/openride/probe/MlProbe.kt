package com.openride.probe

import android.content.Context
import android.graphics.Bitmap
import org.maplibre.android.MapLibre
import org.maplibre.android.camera.CameraPosition
import org.maplibre.android.geometry.LatLng
import org.maplibre.android.maps.Style
import org.maplibre.android.snapshotter.MapSnapshotter

// MapLibre 离屏快照：自带 EGL 离屏渲染，不需要 View 和 Activity
class MlProbe(ctx: Context) {
    private val snapshotter: MapSnapshotter
    var busy = false; private set

    init {
        MapLibre.getInstance(ctx.applicationContext)
        snapshotter = MapSnapshotter(ctx.applicationContext,
            MapSnapshotter.Options(480, 480)
                .withStyleBuilder(Style.Builder().fromUri(STYLE))
                .withCameraPosition(camera(39.9087, 116.3975))
                .withLogo(false))
    }

    /** 回调在主线程；上一次还没返回就跳过本次（start 不允许重入，cancel 也打断不了正在渲染的那张） */
    fun shoot(lat: Double, lon: Double, cb: (Bitmap?, String?) -> Unit) {
        if (busy) return cb(null, "busy")
        busy = true
        snapshotter.setCameraPosition(camera(lat, lon))
        snapshotter.start({ s -> busy = false; cb(s.bitmap, null) },
            { err -> busy = false; cb(null, err) })
    }

    fun stop() = snapshotter.cancel()

    private fun camera(lat: Double, lon: Double) =
        CameraPosition.Builder().target(LatLng(lat, lon)).zoom(16.0).build()

    companion object { const val STYLE = "https://tiles.openfreemap.org/styles/liberty" }
}

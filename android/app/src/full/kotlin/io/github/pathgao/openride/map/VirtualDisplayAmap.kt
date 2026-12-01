package io.github.pathgao.openride.map

import android.app.Presentation
import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.PixelFormat
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.ImageReader
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.Handler
import android.os.Looper
import android.view.WindowManager
import com.amap.api.maps.AMap
import com.amap.api.maps.CameraUpdateFactory
import com.amap.api.maps.TextureMapView
import com.amap.api.maps.model.CameraPosition
import com.amap.api.maps.model.LatLng
import io.github.pathgao.openride.BuildConfig
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale
import kotlin.coroutines.resume

/**
 * r4-probe 的 VdProbe 整理而来（ANDROID 7.3）：服务自建私有 VirtualDisplay（不需要录屏授权），
 * Presentation 上放高德地图，熄屏也能出图（模拟器 119/119）。相对 probe 的改动：
 * 尺寸由调用方按 DeviceHello.display_* 算；取图改成等相机停下后用 getMapScreenShot，连续两张相同才算画完；
 * 没网时单色占绝大部分按失败算。按需渲染（两次出图之间停 GL）待 A7 实测后再加。
 * 所有 AMap 调用在主线程。
 */
class VirtualDisplayAmap(private val ctx: Context, private val width: Int, private val height: Int) : AmapRaster {
    private val main = Handler(Looper.getMainLooper())
    // 地图只画到这个 Surface 上；取图用 getMapScreenShot，ImageReader 只是虚拟屏需要的承载面
    private val reader = ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, 2).apply {
        setOnImageAvailableListener({ it.acquireLatestImage()?.close() }, main)
    }
    private var vd: VirtualDisplay? = null
    private var presentation: Presentation? = null
    private var mapView: TextureMapView? = null
    private var map: AMap? = null

    private fun ensureMap(): AMap? {
        map?.let { return it }
        return runCatching {
            val d = ctx.getSystemService(DisplayManager::class.java).createVirtualDisplay("openride-map", width, height, DENSITY_DPI,
                reader.surface, DisplayManager.VIRTUAL_DISPLAY_FLAG_OWN_CONTENT_ONLY, null, main)
            vd = d
            val p = Presentation(ctx, d.display)
            p.window?.setFlags(WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED, WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED)
            val mv = TextureMapView(p.context).also { it.onCreate(null) }
            p.setContentView(mv); p.show(); mv.onResume()
            presentation = p; mapView = mv
            // 6.6：缩放按钮、比例尺、指南针、定位蓝点关掉，logo 保留
            mv.map.uiSettings.apply {
                isZoomControlsEnabled = false; isScaleControlsEnabled = false; isCompassEnabled = false; isMyLocationButtonEnabled = false
            }
            mv.map.also { map = it }
        }.getOrNull()
    }

    override suspend fun renderSdk(latGcj: Double, lonGcj: Double, zoom: Float, bearingDeg: Float, night: Boolean): AmapRaster.Frame? = withContext(Dispatchers.Main) {
        val m = ensureMap() ?: return@withContext null
        val type = if (night) AMap.MAP_TYPE_NIGHT else AMap.MAP_TYPE_NORMAL
        if (m.mapType != type) m.mapType = type
        val target = CameraPosition(LatLng(latGcj, lonGcj), zoom, 0f, bearingDeg)
        withTimeoutOrNull(SETTLE_MS) {
            suspendCancellableCoroutine { c ->
                m.setOnCameraChangeListener(object : AMap.OnCameraChangeListener {
                    override fun onCameraChange(p: CameraPosition?) {}
                    override fun onCameraChangeFinish(p: CameraPosition?) { if (c.isActive) c.resume(Unit) }
                })
                m.moveCamera(CameraUpdateFactory.newCameraPosition(target))
            }
        }
        var last: Bitmap? = null
        val stable = withTimeoutOrNull(SETTLE_MS) {
            while (true) {
                val b = shot(m)
                if (b != null && last?.sameAs(b) == true) break
                if (b != null) last = b
                delay(STABLE_GAP_MS)
            }
            true
        } ?: false
        val b = last ?: return@withContext null
        if (!online() && b.dominantColorShare() >= SINGLE_COLOR_SHARE) return@withContext null
        AmapRaster.Frame(b, stable)
    }

    private suspend fun shot(m: AMap): Bitmap? = suspendCancellableCoroutine { c ->
        m.getMapScreenShot(object : AMap.OnMapScreenShotListener {
            override fun onMapScreenShot(b: Bitmap?) {}
            override fun onMapScreenShot(b: Bitmap?, status: Int) { if (c.isActive) c.resume(b) }
        })
    }

    override suspend fun fetchStatic(latGcj: Double, lonGcj: Double, zoom: Int): Bitmap? = withContext(Dispatchers.IO) {
        val key = BuildConfig.AMAP_WEB_KEY
        if (key.isEmpty()) return@withContext null
        // 7.5：经纬度最多 6 位小数；URL 含 Key，不写日志
        val loc = String.format(Locale.US, "%.6f,%.6f", lonGcj, latGcj)
        runCatching {
            val c = URL("https://restapi.amap.com/v3/staticmap?location=$loc&zoom=${zoom.coerceIn(1, 17)}&size=${width}*${height}&key=$key")
                .openConnection() as HttpURLConnection
            c.connectTimeout = 5_000; c.readTimeout = 5_000
            try {
                if (c.responseCode != 200 || c.contentType?.startsWith("image/") != true) null
                else c.inputStream.use { BitmapFactory.decodeStream(it) }
            } finally { c.disconnect() }
        }.getOrNull()
    }

    override fun close() {
        main.post {
            mapView?.onDestroy(); presentation?.dismiss(); vd?.release(); reader.close()
            map = null; mapView = null; presentation = null; vd = null
        }
    }

    private fun online(): Boolean {
        val cm = ctx.getSystemService(ConnectivityManager::class.java)
        return cm.getNetworkCapabilities(cm.activeNetwork)?.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED) == true
    }

    private fun Bitmap.dominantColorShare(): Double {
        val counts = HashMap<Int, Int>()
        var n = 0
        for (y in 0 until height step 4) for (x in 0 until width step 4) { counts.merge(getPixel(x, y), 1, Int::plus); n++ }
        return (counts.values.maxOrNull() ?: 0).toDouble() / n
    }

    companion object {
        /** 码表屏约 143 ppi，初值 160，看 LVGL 模拟器截图再调（A8） */
        const val DENSITY_DPI = 160
        const val SETTLE_MS = 3_000L
        const val STABLE_GAP_MS = 300L
        /** 没网时单色占比超过它按出图失败（7.3 提案值） */
        const val SINGLE_COLOR_SHARE = 0.95
    }
}

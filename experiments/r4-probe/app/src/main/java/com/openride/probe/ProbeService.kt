package com.openride.probe

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.Bitmap
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import com.amap.api.maps.AMap
import com.amap.api.maps.CameraUpdateFactory
import com.amap.api.maps.MapsInitializer
import com.amap.api.maps.model.LatLng
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.concurrent.thread

object Probe {
    @Volatile var map: AMap? = null
}

// 每 5 秒对每个 source 记一行日志（相机每次挪一点，模拟骑行，截到旧帧能看出来）：
//   sdk    —— 让 Activity 里的高德地图截图
//   static —— 用 HTTP 取高德静态地图（R4 的退路，不需要渲染）
//   vd     —— 服务自建 VirtualDisplay 上的高德地图，帧取自 ImageReader
//   vdshot —— 同一张 VirtualDisplay 地图的 getMapScreenShot
//   ml     —— MapLibre MapSnapshotter 离屏快照
class ProbeService : Service() {
    private val handler = Handler(Looper.getMainLooper())
    private lateinit var wakeLock: PowerManager.WakeLock
    private lateinit var dir: File
    private var tick = 0
    private val lastHash = HashMap<String, Int>()
    private var vdProbe: VdProbe? = null
    private var mlProbe: MlProbe? = null
    private val start = LatLng(39.9087, 116.3975)
    private val fmt = SimpleDateFormat("HH:mm:ss", Locale.US)

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(NotificationChannel("probe", "R4 Probe", NotificationManager.IMPORTANCE_LOW))
        val n = Notification.Builder(this, "probe").setContentTitle("R4 Probe 运行中")
            .setSmallIcon(android.R.drawable.ic_menu_mapmode).build()
        startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)

        wakeLock = getSystemService(PowerManager::class.java)
            .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "openride:probe").apply { acquire(60 * 60 * 1000L) }
        dir = File(getExternalFilesDir(null), "shots").apply { mkdirs() }
        log("time,tick,screenOn,source,result,width,height,blackRatio,sameAsPrev")
        MapsInitializer.updatePrivacyShow(this, true, true)
        MapsInitializer.updatePrivacyAgree(this, true)
        vdProbe = VdProbe(this, ::event).also { it.start() }
        mlProbe = try { MlProbe(this) } catch (e: Throwable) { event("ml-error:${e.javaClass.simpleName}: ${e.message}"); null }
        handler.post(loop)
        return START_STICKY
    }

    private val loop = object : Runnable {
        override fun run() {
            tick++
            val pos = LatLng(start.latitude + tick * 0.0003, start.longitude)
            val screenOn = getSystemService(PowerManager::class.java).isInteractive
            snapAmap(Probe.map, "sdk", pos, screenOn)
            snapStatic(pos, screenOn)
            snapVd(pos, screenOn)
            snapMl(pos, screenOn)
            handler.postDelayed(this, 5000)
        }
    }

    private fun snapAmap(map: AMap?, src: String, pos: LatLng, screenOn: Boolean) {
        if (map == null) return log(row(screenOn, src, "no-map"))
        map.moveCamera(CameraUpdateFactory.newLatLngZoom(pos, 16f))
        val t = tick
        // 截图回调可能永远不来，所以 3 秒后检查一次
        var answered = false
        handler.postDelayed({ if (!answered) log(row(screenOn, src, "timeout", t = t)) }, 3000)
        map.getMapScreenShot(object : AMap.OnMapScreenShotListener {
            override fun onMapScreenShot(bmp: Bitmap?) {}
            override fun onMapScreenShot(bmp: Bitmap?, status: Int) {
                answered = true
                if (bmp == null) return log(row(screenOn, src, "null:$status", t = t))
                saveAndLog(bmp, screenOn, src, "ok:$status", t)
            }
        })
    }

    // 挪相机，3 秒后取 ImageReader 最近一帧；f= 是这 5 秒内新到的帧数，0 说明虚拟屏没再出帧
    private fun snapVd(pos: LatLng, screenOn: Boolean) {
        val vd = vdProbe ?: return
        val map = vd.map ?: return log(row(screenOn, "vd", "err:${vd.error}"))
        snapAmap(map, "vdshot", pos, screenOn)
        val t = tick
        handler.postDelayed({
            vd.grab { bmp, n, state ->
                if (bmp == null) log(row(screenOn, "vd", "null:f=$n:$state", t = t))
                else saveAndLog(bmp, screenOn, "vd", "ok:f=$n:$state", t)
            }
        }, 3000)
    }

    // 4.5 秒内没返回记 timeout；之后才到的记 ok，汇总里算 lateOk
    private fun snapMl(pos: LatLng, screenOn: Boolean) {
        val ml = mlProbe ?: return log(row(screenOn, "ml", "err:init"))
        val t = tick
        var answered = false
        handler.postDelayed({ if (!answered) log(row(screenOn, "ml", "timeout", t = t)) }, 4500)
        ml.shoot(pos.latitude, pos.longitude) { bmp, err ->
            answered = true
            if (bmp == null) log(row(screenOn, "ml", "err:${err?.replace(',', ';')}", t = t))
            else saveAndLog(bmp, screenOn, "ml", "ok", t)
        }
    }

    private fun saveAndLog(bmp: Bitmap, screenOn: Boolean, src: String, result: String, t: Int) {
        val hash = bmp.sampleHash()
        save(bmp, "$src-$t.png")
        log(row(screenOn, src, result, bmp, hash == lastHash[src], t))
        lastHash[src] = hash
    }

    // 虚拟屏回调等非周期事件单独记，不混进 log.csv 的统计
    private fun event(msg: String) {
        val on = getSystemService(PowerManager::class.java).isInteractive
        File(dir, "events.csv").appendText("${fmt.format(Date())},$tick,$on,$msg\n")
    }

    private fun snapStatic(pos: LatLng, screenOn: Boolean) {
        val key = BuildConfig.AMAP_WEB_KEY
        if (key.isEmpty()) return
        val t = tick
        thread {
            val result = try {
                val url = URL("https://restapi.amap.com/v3/staticmap?location=${pos.longitude},${pos.latitude}&zoom=16&size=400*400&key=$key")
                val c = url.openConnection() as HttpURLConnection
                val bytes = c.inputStream.use { it.readBytes() }
                File(dir, "static-$t.png").writeBytes(bytes)
                "ok:${c.contentType}:${bytes.size}"
            } catch (e: Exception) {
                "err:${e.javaClass.simpleName}"
            }
            handler.post { log(row(screenOn, "static", result, t = t)) }
        }
    }

    private fun row(screenOn: Boolean, src: String, result: String, bmp: Bitmap? = null, same: Boolean? = null, t: Int = tick) =
        listOf(fmt.format(Date()), t, screenOn, src, result, bmp?.width ?: "", bmp?.height ?: "",
            bmp?.blackRatio()?.let { "%.2f".format(it) } ?: "", same ?: "").joinToString(",")

    private fun log(line: String) = File(dir, "log.csv").appendText(line + "\n")

    private fun save(bmp: Bitmap, name: String) =
        File(dir, name).outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }

    override fun onDestroy() {
        handler.removeCallbacksAndMessages(null)
        vdProbe?.stop(); mlProbe?.stop()
        if (::wakeLock.isInitialized && wakeLock.isHeld) wakeLock.release()
        super.onDestroy()
    }
}

// 全黑或几乎全黑说明截到的是没渲染的空帧
private fun Bitmap.blackRatio(): Double {
    var black = 0; var n = 0
    for (y in 0 until height step 8) for (x in 0 until width step 8) {
        val p = getPixel(x, y)
        if ((p shr 16 and 0xff) + (p shr 8 and 0xff) + (p and 0xff) < 30) black++
        n++
    }
    return black.toDouble() / n
}

private fun Bitmap.sampleHash(): Int {
    var h = 17
    for (y in 0 until height step 16) for (x in 0 until width step 16) h = h * 31 + getPixel(x, y)
    return h
}

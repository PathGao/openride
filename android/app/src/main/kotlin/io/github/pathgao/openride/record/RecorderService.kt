package io.github.pathgao.openride.record

import android.Manifest
import android.annotation.SuppressLint
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.location.OnNmeaMessageListener
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.os.IBinder
import android.os.PowerManager
import android.os.SystemClock
import io.github.pathgao.openride.MainActivity
import io.github.pathgao.openride.core.recording.BleInfo
import io.github.pathgao.openride.core.recording.Events
import io.github.pathgao.openride.core.recording.ImuKind
import io.github.pathgao.openride.core.recording.Meta
import io.github.pathgao.openride.core.recording.Recording
import io.github.pathgao.openride.core.recording.RecordingWriter
import io.github.pathgao.openride.core.recording.SensorInfo
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.io.IOException
import java.security.SecureRandom
import java.time.Instant
import java.time.LocalDateTime
import java.time.ZoneId
import java.util.Collections
import java.util.concurrent.atomic.AtomicLong

/**
 * 手机录骑行数据（ANDROID 第 13 节），写 RECORDING.md 定义的 .orrec.zip。
 * 状态只在主线程改，[Recorder.state] 是它的投影。传感器回调在 [sensorThread]，只写文件和计数。
 */
class RecorderService : Service() {
    private class Session(
        val writer: RecordingWriter,
        val parts: File,
        val zip: File,
        val meta: Meta,
        val salt: ByteArray,
    )

    @Volatile private var session: Session? = null
    private val sensorThread = HandlerThread("rec-sensors").apply { start() }
    private val sensorHandler = Handler(sensorThread.looper)
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private val locationCount = AtomicLong()
    private val nmeaCount = AtomicLong()
    private val imuCount = AtomicLong()
    private val baroCount = AtomicLong()
    private val bleCount = AtomicLong()
    private val marksCount = AtomicLong()
    private val bleInfo = Collections.synchronizedList(ArrayList<BleInfo>())
    private val bleSensors = ArrayList<BleSensorRecorder>()
    private var wakeLock: PowerManager.WakeLock? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_START -> if (Recorder.state.value is RecState.Idle) {
                start(intent.getStringExtra(EXTRA_MOUNT) ?: "unknown", intent.getStringArrayListExtra(EXTRA_SENSORS).orEmpty())
            }
            ACTION_MARK -> mark()
            ACTION_STOP -> stop()
            ACTION_RECOVER -> if (Recorder.state.value is RecState.Idle) recover()
        }
        if (session == null && Recorder.state.value !is RecState.Exporting) stopSelf()
        return START_NOT_STICKY
    }

    @SuppressLint("MissingPermission")  // 定位权限在 start 前检查过
    private fun start(mount: String, sensorAddresses: List<String>) {
        val problem = if (!granted(Manifest.permission.ACCESS_FINE_LOCATION)) "没有精确定位权限，无法录制" else gpsProblem(this)
        if (problem != null) return failStart(problem)
        val bleAllowed = sensorAddresses.isNotEmpty() && (Build.VERSION.SDK_INT < 31 || granted(Manifest.permission.BLUETOOTH_CONNECT))
        // Android 14 起 connectedDevice 类型要先有蓝牙权限，否则 startForeground 抛异常
        var type = ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION
        if (bleAllowed) type = type or ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(NOTIFICATION_ID, notification(), type) else startForeground(NOTIFICATION_ID, notification())
        } catch (e: Exception) {
            return failStart("无法启动前台服务：${e.message}")
        }

        val now = LocalDateTime.now()
        val startUtc = System.currentTimeMillis()
        val startNs = SystemClock.elapsedRealtimeNanos()
        val partsRoot = getExternalFilesDir(PARTS)
        val out = exportsDir(this)
        if (partsRoot == null || out == null) return failStart("手机存储不可用，无法录制")
        val parts = File(partsRoot, "$startNs")
        val sm = getSystemService(SensorManager::class.java)
        val sensors = IMU.mapNotNull { (type, kind) -> sm.getDefaultSensor(type)?.let { it to kind } }
        val baro = sm.getDefaultSensor(Sensor.TYPE_PRESSURE)
        val meta = Meta(
            device = "${Build.MANUFACTURER} ${Build.MODEL}", android = Build.VERSION.SDK_INT,
            start_utc_ms = startUtc, start_elapsed_ns = startNs,
            sensors = sensors.map { (s, k) -> s.info(k.csv) } + listOfNotNull(baro?.info("baro")),
            mount = mount,
        )
        val writer = try {
            RecordingWriter(parts).also { it.saveMeta(meta) }
        } catch (e: IOException) {
            parts.deleteRecursively()
            return failStart("无法写入手机存储，录制没有开始（${e.message}）")
        }
        val s = Session(writer, parts, File(out, RecordingWriter.fileName(now)), meta, ByteArray(16).also(SecureRandom()::nextBytes))
        session = s
        listOf(locationCount, nmeaCount, imuCount, baroCount, bleCount, marksCount).forEach { it.set(0) }; bleInfo.clear()
        writer.event(startNs, Events.START)

        sensors.forEach { (sensor, kind) ->
            sm.registerListener(listener { e -> writer.imu(e.timestamp, kind, e.values[0], e.values[1], e.values[2]); imuCount.incrementAndGet() },
                sensor, 10_000, sensorHandler)
        }
        baro?.let { sm.registerListener(listener { e -> writer.baro(e.timestamp, e.values[0]); baroCount.incrementAndGet() }, it, SensorManager.SENSOR_DELAY_FASTEST, sensorHandler) }

        val lm = getSystemService(LocationManager::class.java)
        lm.requestLocationUpdates(LocationManager.GPS_PROVIDER, 1_000L, 0f, locationListener, sensorThread.looper)
        lm.addNmeaListener(nmeaListener, sensorHandler)

        if (bleAllowed) {
            val bt = getSystemService(BluetoothManager::class.java).adapter
            sensorAddresses.forEach { addr ->
                val dev = bt.getRemoteDevice(addr)
                val name = runCatching { dev.name }.getOrNull().orEmpty()
                bleSensors += BleSensorRecorder(this, dev, scope,
                    onFound = { svc, chr ->
                        bleInfo += BleInfo(RecordingWriter.addrHash(addr, s.salt), svc, chr, name)
                        runCatching { writer.saveMeta(meta.copy(ble = bleInfo.toList())) }
                    },
                    // 几个传感器的通知在不同的 Binder 线程上到达：取时刻和写入放在同一把锁里，ble.csv 才按 t_ns 有序（RECORDING.md 第 3 节）
                    onValue = { svc, chr, v ->
                        synchronized(writer) { writer.ble(SystemClock.elapsedRealtimeNanos(), svc, chr, v) }
                        bleCount.incrementAndGet()
                    },
                ).also { it.start() }
            }
        }

        wakeLock = getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "openride:record").apply { acquire() }
        Recorder.mutable.value = RecState.Recording(startNs, Counts())
        scope.launch {
            while (isActive && session === s) {
                // 存储写满或出错：停止录制，已写的部分留给下次打开 App 时导出
                s.writer.error?.let { return@launch stop("存储写入失败，录制已停止（${it.message}）。空出存储空间后重新打开 App，会导出已录的部分") }
                withContext(Dispatchers.IO) { s.writer.flush() }
                Recorder.mutable.value = RecState.Recording(startNs, snapshot())
                delay(1_000)
            }
        }
    }

    /** 开始前的检查没过。可能已经 startForeground，所以连通知一起撤掉 */
    private fun failStart(error: String) {
        Recorder.mutable.value = RecState.Idle(error = error)
        stopForeground(STOP_FOREGROUND_REMOVE)
    }

    private fun mark() {
        val s = session ?: return
        s.writer.event(SystemClock.elapsedRealtimeNanos(), Events.MARK)
        marksCount.incrementAndGet()
        Recorder.mutable.value = (Recorder.state.value as? RecState.Recording)?.copy(counts = snapshot()) ?: return
    }

    /** [error] 不为空：录制方自己停的（存储出错），导出失败时报它 */
    private fun stop(error: String? = null) {
        val s = session ?: return
        session = null
        stopSources()
        s.writer.event(SystemClock.elapsedRealtimeNanos(), Events.STOP)
        Recorder.mutable.value = RecState.Exporting
        val meta = s.meta.copy(ble = bleInfo.toList())
        scope.launch(Dispatchers.IO) {
            val result = runCatching {
                s.writer.finish(meta, s.zip)
                s.parts.deleteRecursively()
                Export(s.zip, check(s.zip))
            }
            // 导出失败时目录留着，下次打开 App 由 recover 再试
            idle(result.fold({ RecState.Idle(last = it) }, { RecState.Idle(error = error ?: "导出失败（${it.message}），下次打开 App 会再试") }))
        }
    }

    /** 被中断的录制（进程被杀、关机、存储出错）留下的目录，导出成 zip（RECORDING.md 第 3 节「中断后导出」） */
    private fun recover() {
        val out = exportsDir(this) ?: return
        val dirs = getExternalFilesDir(PARTS)?.listFiles { f: File -> f.isDirectory }.orEmpty()
        if (dirs.isEmpty()) return
        Recorder.mutable.value = RecState.Exporting
        scope.launch(Dispatchers.IO) {
            var last: Export? = null
            var error: String? = null
            for (dir in dirs) {
                // 没有 meta 的是开始时就失败的目录，里面只有表头
                val meta = RecordingWriter.savedMeta(dir) ?: run { dir.deleteRecursively(); null } ?: continue
                val local = LocalDateTime.ofInstant(Instant.ofEpochMilli(meta.start_utc_ms), ZoneId.systemDefault())
                val zip = File(out, RecordingWriter.fileName(local))
                runCatching { RecordingWriter.recover(dir, zip); dir.deleteRecursively(); last = Export(zip, check(zip), interrupted = true) }
                    .onFailure { error = "被中断的录制导出失败（${it.message}），下次打开 App 会再试" }
            }
            idle(RecState.Idle(last, error))
        }
    }

    // 读回失败也已导出，按时基检查没通过报
    private fun check(zip: File) = runCatching { Recording.read(zip).timebaseProblems() }.getOrElse { listOf("读回失败：${it.message}") }

    /** 导出结束：回到 Idle 和停服务在主线程一起做。Exporting 期间不接受开始，所以这里不会停掉新开始的录制 */
    private suspend fun idle(state: RecState.Idle) = withContext(Dispatchers.Main) {
        Recorder.mutable.value = state
        stopForeground(STOP_FOREGROUND_REMOVE); stopSelf()
    }

    private fun stopSources() {
        val sm = getSystemService(SensorManager::class.java)
        listeners.forEach(sm::unregisterListener); listeners.clear()
        // 不在主线程退订定位：模拟器上 system_server 退订 NMEA 时和 GNSS HAL 互相等锁卡死过，主线程跟着卡就是 ANR，
        // 导出也停在那里。回调在 session 置空后什么都不写，退订晚一点无妨
        sensorHandler.post { getSystemService(LocationManager::class.java).run { removeUpdates(locationListener); removeNmeaListener(nmeaListener) } }
        bleSensors.forEach { it.stop() }; bleSensors.clear()
        wakeLock?.takeIf { it.isHeld }?.release(); wakeLock = null
    }

    override fun onDestroy() {
        // 系统停掉服务时还在录：停采集、关文件，已写的部分留在 recording-parts 下
        session?.let { stopSources(); it.writer.close(); Recorder.mutable.value = RecState.Idle(error = "录制被系统中断。重新打开 App 时会导出已录的部分") }
        session = null
        scope.cancel()
        sensorThread.quitSafely()
        super.onDestroy()
    }

    private val listeners = ArrayList<SensorEventListener>()

    private fun listener(f: (SensorEvent) -> Unit) = object : SensorEventListener {
        override fun onSensorChanged(e: SensorEvent) = f(e)
        override fun onAccuracyChanged(s: Sensor?, accuracy: Int) {}
    }.also { listeners += it }

    // 不写成 lambda：API 29 及以下这几个方法没有默认实现，系统一调（开关定位、GPS 状态变化）就是 AbstractMethodError
    private val locationListener = object : LocationListener {
        override fun onLocationChanged(l: Location) {
            val w = session?.writer ?: return
            w.location(l.elapsedRealtimeNanos, l.latitude, l.longitude,
                l.altitude.takeIf { l.hasAltitude() }, l.accuracy.takeIf { l.hasAccuracy() },
                l.verticalAccuracyMeters.takeIf { l.hasVerticalAccuracy() }, l.speed.takeIf { l.hasSpeed() },
                l.bearing.takeIf { l.hasBearing() })
            locationCount.incrementAndGet()
        }
        @Deprecated("API 29 及以下会调")
        override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) {}
        override fun onProviderEnabled(provider: String) {}
        override fun onProviderDisabled(provider: String) {}
    }

    // NMEA 回调给的时间戳不是 elapsedRealtime 时基，按收到的时刻记
    private val nmeaListener = OnNmeaMessageListener { msg, _ ->
        session?.writer?.nmea(SystemClock.elapsedRealtimeNanos(), msg) ?: return@OnNmeaMessageListener
        nmeaCount.incrementAndGet()
    }

    private fun snapshot() = Counts(locationCount.get(), nmeaCount.get(), imuCount.get(), baroCount.get(), bleCount.get(), marksCount.get())

    private fun granted(p: String) = checkSelfPermission(p) == PackageManager.PERMISSION_GRANTED

    private fun Sensor.info(type: String) = SensorInfo(type, name, vendor, resolution, maximumRange)

    private fun notification(): Notification {
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(NotificationChannel(CHANNEL, "录骑行数据", NotificationManager.IMPORTANCE_LOW))
        fun action(a: String, req: Int) = PendingIntent.getService(this, req, Intent(this, RecorderService::class.java).setAction(a), PendingIntent.FLAG_IMMUTABLE)
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.ic_menu_mylocation)
            .setContentTitle("正在录骑行数据")
            .setContentText("点「标记」打标记；打开本 App 时也可按音量键")
            .setContentIntent(open).setOngoing(true)
            .addAction(Notification.Action.Builder(null, "标记", action(ACTION_MARK, 1)).build())
            .addAction(Notification.Action.Builder(null, "停止并导出", action(ACTION_STOP, 2)).build())
            .build()
    }

    companion object {
        const val ACTION_START = "io.github.pathgao.openride.record.START"
        const val ACTION_MARK = "io.github.pathgao.openride.record.MARK"
        const val ACTION_STOP = "io.github.pathgao.openride.record.STOP"
        /** 导出被中断的录制。录制页每次回到前台时发，失败的下次再试 */
        const val ACTION_RECOVER = "io.github.pathgao.openride.record.RECOVER"
        const val EXTRA_MOUNT = "mount"
        const val EXTRA_SENSORS = "sensors"
        private const val CHANNEL = "recording"
        private const val NOTIFICATION_ID = 1
        private const val PARTS = "recording-parts"
        /** 导出的 zip 所在目录，和 res/xml/file_paths.xml 的 recordings/ 一致（分享用） */
        fun exportsDir(ctx: Context): File? = ctx.getExternalFilesDir("recordings")

        /** 100 Hz（10 000 µs），未校准版另录（13.1） */
        private val IMU = listOf(
            Sensor.TYPE_ACCELEROMETER to ImuKind.ACC, Sensor.TYPE_GYROSCOPE to ImuKind.GYRO, Sensor.TYPE_MAGNETIC_FIELD to ImuKind.MAG,
            Sensor.TYPE_ACCELEROMETER_UNCALIBRATED to ImuKind.ACC_U, Sensor.TYPE_GYROSCOPE_UNCALIBRATED to ImuKind.GYRO_U,
            Sensor.TYPE_MAGNETIC_FIELD_UNCALIBRATED to ImuKind.MAG_U,
        )

        /** 录制页在申请前台服务前先查，服务里再查一次：没有 GPS 时 requestLocationUpdates 会抛异常，关着时录不到定位 */
        fun gpsProblem(ctx: Context): String? {
            val lm = ctx.getSystemService(LocationManager::class.java)
            return when {
                LocationManager.GPS_PROVIDER !in lm.allProviders -> "这部手机没有卫星定位，无法录制"
                !lm.isProviderEnabled(LocationManager.GPS_PROVIDER) -> "定位服务已关闭，请在系统设置里打开后再录制"
                else -> null
            }
        }

        /**
         * 一律 startService：只从录制页（前台）和录制中的通知发。不用 startForegroundService，
         * 否则前置检查没过、服务不调 startForeground 就退出时，系统会让 App 崩溃
         */
        fun send(ctx: Context, action: String, f: Intent.() -> Unit = {}) {
            ctx.startService(Intent(ctx, RecorderService::class.java).setAction(action).apply(f))
        }
    }
}

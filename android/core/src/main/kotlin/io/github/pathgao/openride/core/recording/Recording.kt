package io.github.pathgao.openride.core.recording

import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import java.io.BufferedWriter
import java.io.Closeable
import java.io.File
import java.io.IOException
import java.io.OutputStream
import java.io.RandomAccessFile
import java.nio.file.StandardCopyOption
import java.security.MessageDigest
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.util.PriorityQueue
import java.util.zip.ZipEntry
import java.util.zip.ZipFile
import java.util.zip.ZipOutputStream

// 回放文件格式的唯一实现（docs/RECORDING.md）。App 写，core 单测和工具读。

@Serializable
data class SensorInfo(val type: String, val name: String, val vendor: String, val resolution: Float, val max_range: Float)

@Serializable
data class BleInfo(val addr_hash: String, val service: String, val char: String, val name: String)

@Serializable
data class Meta(
    val format: String = FORMAT,
    val version: Int = VERSION,
    val device: String,
    val android: Int,
    val start_utc_ms: Long,
    val start_elapsed_ns: Long,
    val sensors: List<SensorInfo> = emptyList(),
    val ble: List<BleInfo> = emptyList(),
    val mount: String = "unknown",
) {
    companion object {
        const val FORMAT = "openride-recording"
        const val VERSION = 1
    }
}

enum class ImuKind(val csv: String) { ACC("acc"), GYRO("gyro"), MAG("mag"), ACC_U("acc_u"), GYRO_U("gyro_u"), MAG_U("mag_u") }

/** events.csv 的取值（RECORDING.md 第 1 节） */
object Events {
    const val START = "start"
    const val STOP = "stop"
    const val MARK = "mark"
}

/** 文件名和表头，读写共用这一份。 */
internal object Files {
    const val META = "meta.json"
    const val IMU = "imu.csv"
    val headers = linkedMapOf(
        "location.csv" to "t_ns,lat,lon,alt_m,h_acc_m,v_acc_m,speed_mps,bearing_deg,bearing_valid",
        "nmea.txt" to null,
        "imu.csv" to "t_ns,kind,x,y,z",
        "baro.csv" to "t_ns,hpa",
        "ble.csv" to "t_ns,service,char,hex",
        "events.csv" to "t_ns,event",
    )
}

internal val json = Json { encodeDefaults = true; ignoreUnknownKeys = true; prettyPrint = true }

/**
 * 边录边写到 [dir] 下的各个文件，[finish] 时打成 zip。各方法可从不同线程调用（每个文件各自加锁）。
 * 缺失的值写空串。浮点数用 Kotlin 的 toString（可能带指数，如 1.5E-4，C 的 strtod 能解析）。
 */
class RecordingWriter(private val dir: File) : Closeable {
    // 惯性数据每路一个临时文件。每路自身按时间递增，但几路的回调交错到达（模拟器上前后差到 9 ms，批量上报时更多），
    // 导出时按 t_ns 归并，imu.csv 整体才有序（RECORDING.md 第 3 节，固件的读取器按各文件有序来合并）
    private val out: Map<String, BufferedWriter> = run {
        dir.mkdirs()
        (Files.headers.keys.filter { it != Files.IMU } + ImuKind.entries.map(::part)).associateWith { name ->
            File(dir, name).bufferedWriter().also { w -> Files.headers[name]?.let { w.write(it); w.write("\n") }; w.flush() }
        }
    }

    // 停止后还会有迟到的传感器回调，关闭后的写入直接丢弃
    @Volatile private var closed = false

    /** 第一次写入失败（存储满、被拔出）。之后的写入都丢弃，录制方读到后停止录制 */
    @Volatile var error: IOException? = null
        private set

    /** 把缓冲写到存储。录制方每秒调一次：进程被杀时只丢最后约 1 s，低频的文件（定位、事件）不会整份还在内存里 */
    fun flush() = out.values.forEach { w ->
        synchronized(w) { if (!closed && error == null) try { w.flush() } catch (e: IOException) { error = e } }
    }

    private fun write(file: String, line: String) {
        val w: BufferedWriter = out.getValue(file)
        synchronized(w) {
            if (closed || error != null) return
            try { w.write(line); w.write("\n") } catch (e: IOException) { error = e }
        }
    }

    /** 把 [meta] 存进目录，录制被中断时 [recover] 靠它导出。开始时和 meta 有变化（发现蓝牙传感器）时调用 */
    fun saveMeta(meta: Meta) = synchronized(this) {
        val tmp = File(dir, "${Files.META}.tmp")
        tmp.writeText(json.encodeToString(Meta.serializer(), meta))
        java.nio.file.Files.move(tmp.toPath(), File(dir, Files.META).toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
    }

    private fun row(file: String, vararg cells: Any?) = write(file, cells.joinToString(",") { it?.toString() ?: "" })

    fun location(tNs: Long, lat: Double, lon: Double, altM: Double?, hAccM: Float?, vAccM: Float?, speedMps: Float?, bearingDeg: Float?) =
        row("location.csv", tNs, lat, lon, altM, hAccM, vAccM, speedMps, bearingDeg, if (bearingDeg != null) 1 else 0)

    fun nmea(tNs: Long, sentence: String) = write("nmea.txt", "$tNs\t${sentence.trimEnd('\r', '\n')}")

    fun imu(tNs: Long, kind: ImuKind, x: Float, y: Float, z: Float) = row(part(kind), tNs, kind.csv, x, y, z)

    fun baro(tNs: Long, hpa: Float) = row("baro.csv", tNs, hpa)

    fun ble(tNs: Long, service: String, char: String, value: ByteArray) =
        row("ble.csv", tNs, service, char, value.joinToString("") { "%02x".format(it) })

    fun event(tNs: Long, event: String) = row("events.csv", tNs, event)

    override fun close() {
        closed = true
        out.values.forEach { w -> synchronized(w) { try { w.close() } catch (e: IOException) { if (error == null) error = e } } }
    }

    /** 关闭各文件并打包到 [zip]。写入出过错时抛出，目录留给 [recover]。 */
    fun finish(meta: Meta, zip: File) {
        close()
        error?.let { throw it }
        pack(dir, meta, zip)
    }

    companion object {
        /** RECORDING.md：BLE 地址不存原值。每次录制一个随机盐（不写进文件），同一文件内同一地址哈希相同，跨文件不能关联 */
        fun addrHash(address: String, salt: ByteArray): String =
            MessageDigest.getInstance("SHA-256").digest(salt + address.uppercase().toByteArray())
                .take(8).joinToString("") { "%02x".format(it) }

        /** 文件名：ride-YYYYMMDD-HHMMSS.orrec.zip，时间取本地时间 */
        fun fileName(local: LocalDateTime): String =
            "ride-" + local.format(DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss")) + ".orrec.zip"

        /** [dir] 里存的 meta；没有（开始前就中断了）时返回 null */
        fun savedMeta(dir: File): Meta? =
            File(dir, Files.META).takeIf { it.isFile }?.let { json.decodeFromString(Meta.serializer(), it.readText()) }

        /**
         * 录制被中断（进程被杀、存储出错）后，把 [dir] 里已写的部分导出到 [zip]（RECORDING.md 第 3 节「中断后导出」）：
         * 截掉每个文件末尾没写完的半行，没有 stop 事件时补一个，时刻取各文件最后一行的最大 t_ns。可重复调用。
         */
        fun recover(dir: File, zip: File): Meta {
            val meta = requireNotNull(savedMeta(dir)) { "$dir 里没有 ${Files.META}" }
            val tails = dir.listFiles()!!.filter { it.name != Files.META && !it.name.endsWith(".tmp") }
                .associate { it.name to lastCompleteLine(it) }
            val last = tails.values.mapNotNull { line -> line?.takeWhile { it.isDigit() }?.toLongOrNull() }.fold(meta.start_elapsed_ns, ::maxOf)
            if (tails["events.csv"]?.endsWith(",${Events.STOP}") != true) File(dir, "events.csv").appendText("$last,${Events.STOP}\n")
            pack(dir, meta, zip)
            return meta
        }

        /** 截掉 [f] 末尾不以换行结束的半行（进程死时缓冲区只写出了一部分），返回最后一个完整行 */
        private fun lastCompleteLine(f: File): String? = RandomAccessFile(f, "rw").use { raf ->
            // 一行远短于 64 KB，只读尾部
            val n = minOf(raf.length(), 65_536L).toInt()
            val tail = ByteArray(n).also { raf.seek(raf.length() - n); raf.readFully(it) }
            val nl = tail.lastIndexOf('\n'.code.toByte())
            raf.setLength(raf.length() - n + nl + 1)
            tail.copyOf(nl + 1).decodeToString().trimEnd('\n').substringAfterLast('\n').ifEmpty { null }
        }

        private fun part(kind: ImuKind) = "${Files.IMU}.${kind.csv}"

        private fun pack(dir: File, meta: Meta, zip: File) {
            ZipOutputStream(zip.outputStream().buffered()).use { z ->
                z.putNextEntry(ZipEntry(Files.META)); z.write(json.encodeToString(Meta.serializer(), meta).toByteArray()); z.closeEntry()
                Files.headers.keys.forEach { name ->
                    z.putNextEntry(ZipEntry(name))
                    if (name == Files.IMU) mergeImu(dir, z) else File(dir, name).inputStream().use { it.copyTo(z) }
                    z.closeEntry()
                }
            }
        }

        private fun mergeImu(dir: File, to: OutputStream) {
            val w = to.bufferedWriter()
            w.write(Files.headers.getValue(Files.IMU)); w.write("\n")
            val readers = ImuKind.entries.map { File(dir, part(it)).bufferedReader() }
            try {
                val line = arrayOfNulls<String>(readers.size)
                val t = LongArray(readers.size)
                val heads = PriorityQueue<Int>(compareBy { t[it] })
                fun advance(i: Int) { line[i] = readers[i].readLine()?.also { t[i] = it.substringBefore(',').toLong(); heads += i } }
                readers.indices.forEach(::advance)
                while (heads.isNotEmpty()) { val i = heads.poll(); w.write(line[i]); w.write("\n"); advance(i) }
            } finally {
                readers.forEach { it.close() }
            }
            w.flush()  // 不关：关了会关掉 zip 流
        }
    }
}

/**
 * 读回一个 .orrec.zip。行按需从 zip 里流式读出，不整份进内存：一小时的六路 100 Hz 惯性数据约 200 万行，
 * 整份读进来在手机上会内存不足。值是原始字符串，由使用方解析。
 */
class Recording private constructor(val meta: Meta, private val zip: File) {
    /** 逐行读 [name]（不含表头），CSV 按逗号切开，nmea.txt 切成 t_ns 和原始句子两列。 */
    fun <R> rows(name: String, block: (Sequence<List<String>>) -> R): R = ZipFile(zip).use { z ->
        val header = Files.headers.getValue(name)
        z.getInputStream(z.getEntry(name)).bufferedReader().useLines { all ->
            val lines = all.filter { it.isNotEmpty() }.iterator()
            if (header != null) require(lines.hasNext() && lines.next() == header) { "$name 表头不对" }
            block(lines.asSequence().map { if (header == null) it.split('\t', limit = 2) else it.split(',') })
        }
    }

    /**
     * 时基检查（RECORDING.md 第 3 节、ANDROID A19）：每个文件的 t_ns 都应落在 start 事件到 stop 事件之间（各放宽 [slackNs]）、
     * 不倒退，start 事件的时刻等于 meta 的 start_elapsed_ns。返回不一致的说明，空表示通过。
     */
    fun timebaseProblems(slackNs: Long = 2_000_000_000L): List<String> {
        val events = rows("events.csv") { it.toList() }
        val start = events.firstOrNull { it[1] == Events.START }?.get(0)?.toLong() ?: return listOf("events.csv 没有 start")
        val stop = events.lastOrNull { it[1] == Events.STOP }?.get(0)?.toLong() ?: return listOf("events.csv 没有 stop")
        val problems = ArrayList<String>()
        if (start != meta.start_elapsed_ns) problems += "start 事件 $start 与 meta.start_elapsed_ns ${meta.start_elapsed_ns} 不一致"
        Files.headers.keys.forEach { name ->
            var prev = Long.MIN_VALUE
            var back = 0
            val bad = rows(name) { r ->
                r.count { val t = it[0].toLong(); if (t < prev) back++; prev = t; t !in (start - slackNs)..(stop + slackNs) }
            }
            if (bad > 0) problems += "$name 有 $bad 行 t_ns 不在录制时段内"
            if (back > 0) problems += "$name 有 $back 处 t_ns 倒退"
        }
        return problems
    }

    companion object {
        /** 读 meta.json 并核对每个文件都在、表头正确。 */
        fun read(zip: File): Recording {
            val meta = ZipFile(zip).use { z ->
                (Files.headers.keys + Files.META).forEach { require(z.getEntry(it) != null) { "缺少 $it" } }
                json.decodeFromString(Meta.serializer(), z.getInputStream(z.getEntry(Files.META)).bufferedReader().readText())
            }
            require(meta.format == Meta.FORMAT) { "不是回放文件：${meta.format}" }
            require(meta.version == Meta.VERSION) { "不支持的版本 ${meta.version}" }
            return Recording(meta, zip).also { r -> Files.headers.keys.forEach { r.rows(it) { } } }
        }
    }
}

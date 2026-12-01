package io.github.pathgao.openride.core.recording

import java.io.File
import java.nio.file.Files as NioFiles
import java.time.LocalDateTime
import java.util.zip.ZipFile
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNotEquals
import kotlin.test.assertTrue

private fun Recording.all(name: String) = rows(name) { it.toList() }

class RecordingTest {
    private val tmp = NioFiles.createTempDirectory("rec").toFile().also { it.deleteOnExit() }
    private val t0 = 5_000_000_000L
    private val meta = Meta(device = "Pixel 8", android = 35, start_utc_ms = 1_796_083_200_000L, start_elapsed_ns = t0,
        sensors = listOf(SensorInfo("gyro", "LSM6DSO Gyroscope", "STMicro", 0.0012f, 34.9f)),
        ble = listOf(BleInfo(RecordingWriter.addrHash("aa:bb:cc:dd:ee:ff", byteArrayOf(1)), "180d", "2a37", "HRM-Dual")), mount = "handlebar")

    private fun record(lastT: Long = t0 + 10_000_000_000L): File {
        val w = RecordingWriter(File(tmp, "parts"))
        w.event(t0, Events.START)
        w.location(t0 + 1, 30.2741234, 120.1551234, 12.5, 3.9f, null, 5.5f, null)
        w.nmea(t0 + 2, "\$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n")
        w.imu(t0 + 3, ImuKind.GYRO_U, 0.00015f, -1f, 9.81f)
        w.baro(t0 + 4, 1013.25f)
        w.ble(t0 + 5, "180d", "2a37", byteArrayOf(0x16, 0x48, 0x00, 0x7f))
        w.event(t0 + 6, Events.MARK)
        w.event(lastT, Events.STOP)
        return File(tmp, RecordingWriter.fileName(LocalDateTime.of(2026, 11, 30, 8, 15, 2))).also { w.finish(meta, it) }
    }

    @Test fun writeThenReadBack() {
        val zip = record()
        assertEquals("ride-20261130-081502.orrec.zip", zip.name)
        val r = Recording.read(zip)
        assertEquals(meta, r.meta)
        assertEquals(listOf("5000000001", "30.2741234", "120.1551234", "12.5", "3.9", "", "5.5", "", "0"), r.all("location.csv").single())
        assertEquals(listOf(t0 + 2 to "\$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"), r.all("nmea.txt").map { it[0].toLong() to it[1] })
        val imu = r.all("imu.csv").single()
        assertEquals(listOf("gyro_u", -1f, 9.81f, 1.5e-4f), listOf(imu[1], imu[3].toFloat(), imu[4].toFloat(), imu[2].toFloat()))
        assertEquals(listOf("5000000004", "1013.25"), r.all("baro.csv").single())
        assertEquals(listOf("5000000005", "180d", "2a37", "1648007f"), r.all("ble.csv").single())
        assertEquals(listOf("start", "mark", "stop"), r.all("events.csv").map { it[1] })
        assertEquals(listOf(), r.timebaseProblems())
    }

    @Test fun zipHoldsExactlyTheDocumentedFiles() {
        val names = ZipFile(record()).use { z -> z.entries().toList().map { it.name } }
        assertEquals(listOf("meta.json", "location.csv", "nmea.txt", "imu.csv", "baro.csv", "ble.csv", "events.csv"), names)
    }

    @Test fun timebaseCheckFlagsRowsOutsideTheRecording() {
        val w = RecordingWriter(File(tmp, "bad"))
        w.event(t0, Events.START)
        w.imu(123_456L, ImuKind.ACC, 0f, 0f, 9.8f)   // 传感器用了别的时基
        w.event(t0 + 1_000_000_000L, Events.STOP)
        val zip = File(tmp, "bad.orrec.zip").also { w.finish(meta, it) }
        val problems = Recording.read(zip).timebaseProblems()
        assertEquals(1, problems.size)
        assertTrue("imu.csv" in problems.single())
    }

    @Test fun bleAddressIsHashedAndSalted() {
        val raw = "AA:BB:CC:DD:EE:FF"
        val h = RecordingWriter.addrHash(raw.lowercase(), byteArrayOf(1))
        assertEquals(h, RecordingWriter.addrHash(raw, byteArrayOf(1)))
        assertNotEquals(h, RecordingWriter.addrHash(raw, byteArrayOf(2)))
        assertEquals(16, h.length)
        val all = ZipFile(record()).use { z -> z.entries().toList().joinToString { z.getInputStream(it).readBytes().decodeToString() } }
        assertTrue(raw !in all.uppercase())
    }

    @Test fun imuRowsAreSortedAcrossSensors() {
        val w = RecordingWriter(File(tmp, "imu"))
        w.event(t0, Events.START)
        // 各路自身递增，但回调交错到达
        w.imu(t0 + 30, ImuKind.ACC, 0f, 0f, 0f); w.imu(t0 + 50, ImuKind.ACC, 0f, 0f, 0f)
        w.imu(t0 + 10, ImuKind.GYRO, 0f, 0f, 0f); w.imu(t0 + 40, ImuKind.GYRO, 0f, 0f, 0f)
        w.imu(t0 + 20, ImuKind.MAG_U, 0f, 0f, 0f)
        w.event(t0 + 100, Events.STOP)
        val zip = File(tmp, "imu.orrec.zip").also { w.finish(meta, it) }
        val rows = Recording.read(zip).all("imu.csv")
        assertEquals(listOf(10L, 20, 30, 40, 50), rows.map { it[0].toLong() - t0 })
        assertEquals(listOf("gyro", "mag_u", "acc", "gyro", "acc"), rows.map { it[1] })
    }

    @Test fun readRejectsMissingFileAndWrongHeader() {
        val zip = record()
        fun copy(name: String, edit: (String, ByteArray) -> ByteArray?) = File(tmp, name).also { out ->
            ZipFile(zip).use { z -> java.util.zip.ZipOutputStream(out.outputStream()).use { o ->
                z.entries().toList().forEach { e -> edit(e.name, z.getInputStream(e).readBytes())?.let { o.putNextEntry(java.util.zip.ZipEntry(e.name)); o.write(it) } }
            } }
        }
        val missing = copy("missing.orrec.zip") { n, b -> b.takeIf { n != "baro.csv" } }
        assertTrue("baro.csv" in assertFailsWith<IllegalArgumentException> { Recording.read(missing) }.message!!)
        val header = copy("header.orrec.zip") { n, b -> if (n == "imu.csv") "t,kind,x,y,z\n".toByteArray() else b }
        assertTrue("imu.csv" in assertFailsWith<IllegalArgumentException> { Recording.read(header) }.message!!)
    }

    @Test fun writesAfterFinishAreDropped() {
        val w = RecordingWriter(File(tmp, "late"))
        w.event(t0, Events.START); w.event(t0 + 1, Events.STOP)
        val zip = File(tmp, "late.orrec.zip").also { w.finish(meta, it) }
        w.imu(t0 + 2, ImuKind.ACC, 0f, 0f, 0f)   // 停止后迟到的传感器回调
        assertEquals(0, Recording.read(zip).all("imu.csv").size)
    }
}

class RecordingRecoverTest {
    private val tmp = NioFiles.createTempDirectory("recover").toFile().also { it.deleteOnExit() }
    private val t0 = 5_000_000_000L
    private val meta = Meta(device = "Pixel 8", android = 35, start_utc_ms = 1_796_083_200_000L, start_elapsed_ns = t0)

    @Test fun interruptedRecordingIsExportedUpToTheLastCompleteLine() {
        val dir = File(tmp, "parts")
        val w = RecordingWriter(dir)
        w.saveMeta(meta)
        w.event(t0, Events.START)
        w.imu(t0 + 10, ImuKind.ACC, 0f, 0f, 9.8f)
        w.baro(t0 + 30, 1013f)
        w.flush()   // 录制方每秒一次。之后进程被杀，不会再有 close
        w.saveMeta(meta)   // 第二次存 meta 要覆盖第一次
        // 进程被杀时缓冲区只写出了半行
        File(dir, "imu.csv.gyro").appendText("${t0 + 99},gyro,0.0")
        val zip = File(tmp, "r.orrec.zip")
        assertEquals(meta, RecordingWriter.recover(dir, zip))
        val r = Recording.read(zip)
        assertEquals(listOf(t0 + 10), r.all("imu.csv").map { it[0].toLong() })
        assertEquals(listOf(t0 to "start", t0 + 30 to "stop"), r.all("events.csv").map { it[0].toLong() to it[1] })
        assertEquals(listOf(), r.timebaseProblems())
    }

    @Test fun recoveringTwiceAddsOneStop() {
        val dir = File(tmp, "twice")
        RecordingWriter(dir).apply { saveMeta(meta); event(t0, Events.START); baro(t0 + 5, 1013f); close() }
        val zip = File(tmp, "twice.orrec.zip")
        RecordingWriter.recover(dir, zip); RecordingWriter.recover(dir, zip)
        assertEquals(listOf("start", "stop"), Recording.read(zip).all("events.csv").map { it[1] })
    }

    @Test fun directoryWithoutMetaIsNotARecording() {
        assertEquals(null, RecordingWriter.savedMeta(File(tmp, "empty").also { it.mkdirs() }))
    }

    @Test fun timebaseCheckFlagsRowsGoingBackwards() {
        val w = RecordingWriter(File(tmp, "back"))
        w.event(t0, Events.START)
        w.baro(t0 + 20, 1013f); w.baro(t0 + 10, 1013f)
        w.event(t0 + 100, Events.STOP)
        val zip = File(tmp, "back.orrec.zip").also { w.finish(meta, it) }
        assertEquals(listOf("baro.csv 有 1 处 t_ns 倒退"), Recording.read(zip).timebaseProblems())
    }
}

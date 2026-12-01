package io.github.pathgao.openride.core.link

import com.google.protobuf.ByteString
import com.google.protobuf.MessageLite
import io.github.pathgao.openride.link.Compression
import io.github.pathgao.openride.link.DeviceHello
import io.github.pathgao.openride.link.DeviceLocation
import io.github.pathgao.openride.link.DeviceMsg
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.Hello
import io.github.pathgao.openride.link.LatLng
import io.github.pathgao.openride.link.LiveData
import io.github.pathgao.openride.link.Location
import io.github.pathgao.openride.link.LocationSource
import io.github.pathgao.openride.link.Maneuver
import io.github.pathgao.openride.link.ManeuverType
import io.github.pathgao.openride.link.MapFrameMeta
import io.github.pathgao.openride.link.MapMode
import io.github.pathgao.openride.link.MapSource
import io.github.pathgao.openride.link.NavState
import io.github.pathgao.openride.link.NavStatus
import io.github.pathgao.openride.link.PhoneMsg
import io.github.pathgao.openride.link.PixelFormat
import io.github.pathgao.openride.link.Platform
import io.github.pathgao.openride.link.Result
import io.github.pathgao.openride.link.ResultCode
import io.github.pathgao.openride.link.RoutePart
import io.github.pathgao.openride.link.SetSettings
import io.github.pathgao.openride.link.Settings
import io.github.pathgao.openride.link.TimeSync
import io.github.pathgao.openride.link.TransferBegin
import io.github.pathgao.openride.link.TransferChunk
import io.github.pathgao.openride.link.TransferKind
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/**
 * 共享测试向量（ANDROID 第 16 节「协议一致性」）：proto/testdata 下的字节由这里的消息定义，
 * 固件的 nanopb 测试读同一批文件，解出来的字段要和 proto/testdata/README.md 的表一致，再编回去字节相同。
 * 改消息后用 `./gradlew :core:test -Dopenride.updateVectors=true` 重写文件，并同步改 README 的表。
 */
class SharedVectorsTest {
    private val dir = File(System.getProperty("openride.testdata") ?: "../../proto/testdata")
    private val update = System.getProperty("openride.updateVectors") == "true"

    private fun phone(req: Int, f: PhoneMsg.Builder.() -> Unit) = PhoneMsg.newBuilder().setReq(req).apply(f).build()
    private fun device(req: Int, f: DeviceMsg.Builder.() -> Unit) = DeviceMsg.newBuilder().setReq(req).apply(f).build()

    private val routePart = phone(0) {
        setRoutePart(RoutePart.newBuilder().setRouteId(0x9e3779b9.toInt()).setPartIndex(0).setPartCount(2)
            .setFirstPointIndex(0).setFirstLatE6(30_274_100).setFirstLonE6(120_155_100)
            .addAllDeltaLatE6(listOf(12, -7, 0, -300_000)).addAllDeltaLonE6(listOf(-5, 64, 1, 299_999))
            .addManeuvers(Maneuver.newBuilder().setIndex(0).setType(ManeuverType.MANEUVER_TURN_LEFT).setPointIndex(2)
                .setRoadName("文三路").setDistanceFromStartM(1520))
            .addManeuvers(Maneuver.newBuilder().setIndex(1).setType(ManeuverType.MANEUVER_ROUNDABOUT).setPointIndex(4).setRoundaboutExit(3))
            .setTotalDistanceM(42_195).setTotalPoints(400).setFirstEleDm(-35).addAllDeltaEleDm(listOf(1, -2, 0, 64)))
    }

    private val vectors: List<Pair<String, MessageLite>> = listOf(
        "phone_hello" to phone(1) {
            setHello(Hello.newBuilder().setLinkVersion(1).setPlatform(Platform.PLATFORM_ANDROID).setAppVersion("0.1.0")
                .addAllFeatures(listOf(Feature.FEATURE_NAV, Feature.FEATURE_MAP_RASTER, Feature.FEATURE_PHONE_MAP_PROVIDER, Feature.FEATURE_PHONE_NAV_CONTROL))
                .setMaxMessage(8192))
        },
        "device_hello" to device(1) {
            setDeviceHello(DeviceHello.newBuilder().setLinkVersion(1).setMinLinkVersion(1).setFwVersion("fw-v0.1.0")
                .setHwRevision("proto-a").setSerial("OR-0001")
                .addAllFeatures(listOf(Feature.FEATURE_TIME_SYNC, Feature.FEATURE_NAV, Feature.FEATURE_MAP_RASTER, Feature.FEATURE_COMPRESSION_LZ4, Feature.FEATURE_RIDES))
                .setMaxMessage(8192).setDisplayWidth(240).setDisplayHeight(320).setMapFrameMaxBytes(524_288)
                .setCode(ResultCode.RESULT_OK).setMapFormatMajor(1).setMapStyleMajor(1))
        },
        "phone_time_sync" to phone(2) { setTimeSync(TimeSync.newBuilder().setUtcMs(1_796_083_200_123L).setTzOffsetMin(-210).setTzName("America/St_Johns")) },
        "phone_route_part" to routePart,
        "phone_nav_state" to phone(0) {
            setNavState(NavState.newBuilder().setStatus(NavStatus.NAV_ACTIVE).setRouteId(0x9e3779b9.toInt()).setNextManeuverIndex(1)
                .setDistanceToNextM(85).setCurrentRoad("文三路").setNextRoad("教工路").setRemainingDistanceM(40_675)
                .setRemainingTimeS(5_400).setEtaUtcMs(1_796_088_600_000L).setMatchedPointIndex(3))
        },
        "phone_transfer_begin_map_frame" to phone(9) {
            setTransferBegin(TransferBegin.newBuilder().setXferId(3).setKind(TransferKind.TRANSFER_MAP_FRAME).setTotalSize(1500)
                .setCrc32(0xcbf43926.toInt()).setCompression(Compression.COMPRESSION_NONE)
                .setMapFrame(MapFrameMeta.newBuilder().setFrameId(77).setSource(MapSource.MAP_SOURCE_AMAP_SDK).setWidth(448).setHeight(448)
                    .setPixelFormat(PixelFormat.PIXEL_RGB565_LE).setStripCompression(Compression.COMPRESSION_LZ4_BLOCK).setStripRows(14)
                    .addAllStripSizes(listOf(500, 600, 400)).setCenter(LatLng.newBuilder().setLatE7(-338_688_000).setLonE7(1_512_093_000))
                    .setMmPerPixel(1194).setZoomX100(1650).setBearingX10(3599).setCapturedUtcMs(1_796_083_200_000L).setNight(true)))
        },
        "phone_transfer_chunk" to phone(0) {
            setTransferChunk(TransferChunk.newBuilder().setXferId(127).setOffset(-1).setData(ByteString.copyFrom(ByteArray(229) { it.toByte() })))
        },
        "phone_set_settings" to phone(5) {
            setSetSettings(SetSettings.newBuilder().setBaseRevision(12).setChanges(Settings.newBuilder()
                .setAutoPause(false).setWheelCircumferenceMm(0).setLanguage("zh-CN").setMapMode(MapMode.MAP_MODE_OSM_VECTOR)))
        },
        "device_result_conflict" to device(5) { setResult(Result.newBuilder().setCode(ResultCode.RESULT_CONFLICT).setDetail("设置已被修改")) },
        "device_live_data" to device(0) { setLiveData(LiveData.newBuilder().setUtcMs(1_796_083_200_000L).setSpeedCmS(0).setPowerW(250).setTemperatureDc(-55).setGradeX10(-123)) },
        "device_location" to device(0) {
            setDeviceLocation(DeviceLocation.newBuilder().setLocation(Location.newBuilder().setUtcMs(1_796_083_200_000L)
                .setPosition(LatLng.newBuilder().setLatE7(302_741_000).setLonE7(-1_201_551_000)).setAltitudeDm(-123).setAltitudeMsl(true)
                .setHAccuracyDm(35).setSpeedCmS(833).setBearingX10(2700).setBearingValid(true)
                .setSource(LocationSource.LOCATION_DEAD_RECKONING).setSatellites(0)))
        },
    )

    @Test fun bytesMatchCommittedVectors() {
        val mismatched = vectors.filter { (name, msg) ->
            val f = File(dir, "$name.bin")
            if (update) f.writeBytes(msg.toByteArray())
            !f.exists() || !f.readBytes().contentEquals(msg.toByteArray())
        }.map { it.first }
        assertEquals(emptyList(), mismatched, "向量与代码不一致；确认是有意改协议后加 -Dopenride.updateVectors=true 重写")
    }

    @Test fun committedVectorsDecodeToTheSameMessages() {
        for ((name, msg) in vectors) {
            val bytes = File(dir, "$name.bin").readBytes()
            val parsed = if (name.startsWith("phone_")) PhoneMsg.parseFrom(bytes) else DeviceMsg.parseFrom(bytes)
            assertEquals(msg, parsed, name)
        }
    }

    @Test fun everyVectorFileIsListed() {
        val names = vectors.map { "${it.first}.bin" }.toSet() + "frag_route_part_mtu23.hex"
        val files = dir.listFiles()!!.map { it.name }.filter { it.endsWith(".bin") || it.endsWith(".hex") }.toSet()
        assertEquals(names, files)
        val readme = File(dir, "README.md").readText()
        assertTrue(names.all { it in readme }, "README.md 没有列全")
    }

    // 分片向量：phone_route_part 按 MTU 23 从序号 0 切，一行一片十六进制
    @Test fun fragmentVector() {
        val f = File(dir, "frag_route_part_mtu23.hex")
        val text = Fragments.split(routePart.toByteArray(), 23, 0).first
            .joinToString("") { b -> b.joinToString("") { "%02x".format(it) } + "\n" }
        if (update) f.writeText(text)
        assertEquals(text, f.readText())
        val r = Reassembler(8192)
        val whole = f.readLines().map { l -> ByteArray(l.length / 2) { l.substring(it * 2, it * 2 + 2).toInt(16).toByte() } }.mapNotNull(r::accept)
        assertEquals(routePart, PhoneMsg.parseFrom(whole.single()))
    }
}

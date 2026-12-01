package io.github.pathgao.openride.core.link

import io.github.pathgao.openride.link.DeviceMsg
import io.github.pathgao.openride.link.DeviceStatus
import io.github.pathgao.openride.link.RadarData
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.KeyAction
import io.github.pathgao.openride.link.LightData
import io.github.pathgao.openride.link.LightZoneColors
import io.github.pathgao.openride.link.LiveTopic
import io.github.pathgao.openride.link.PhoneMsg
import io.github.pathgao.openride.link.RideEvent
import io.github.pathgao.openride.link.RideEventType
import io.github.pathgao.openride.link.Sensor
import io.github.pathgao.openride.link.SensorAction
import io.github.pathgao.openride.link.SensorCommand
import io.github.pathgao.openride.link.SensorTransport
import io.github.pathgao.openride.link.SensorType
import io.github.pathgao.openride.link.Settings
import io.github.pathgao.openride.link.Side
import io.github.pathgao.openride.link.Drivetrain
import java.util.TimeZone
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** 会话上层对假码表（经内存 GATT）：就绪序列、设置读写与冲突、传感器、事件、断开重连。 */
class LinkClientTest {
    private var now = 0L
    private val dev = FakeDevice { now }
    private val t = FakeTransport(dev) { now }
    private val events = ArrayList<RideEvent>()
    private val client = LinkClient("test", t, { now }, { 1_700_000_000_000 }, { TimeZone.getTimeZone("Asia/Shanghai") })
        .also { it.onRideEvent = { e -> events += e } }

    private fun run(ms: Long = 200) { val end = now + ms; while (now < end) { t.pump(); now += 20 } }
    private fun ready() { t.connect(0); run(); assertEquals(Session.State.READY, client.state.session) }
    private fun sent(f: (PhoneMsg) -> Boolean) = dev.inbox.filter(f)

    @Test fun helloDeclaresWhatThePhoneImplements() {
        ready()
        val hello = dev.inbox.first().hello
        assertTrue(hello.featuresList.containsAll(LinkClient.FEATURES))
        assertFalse(Feature.FEATURE_PHONE_MAP_PROVIDER in hello.featuresList)
    }

    @Test fun readySequenceInProtocolOrder() {
        ready()
        val order = dev.inbox.drop(1).map { it.bodyCase }
        assertEquals(listOf(PhoneMsg.BodyCase.TIME_SYNC, PhoneMsg.BodyCase.LIVE_SUBSCRIBE, PhoneMsg.BodyCase.GET_SETTINGS, PhoneMsg.BodyCase.SENSOR_COMMAND), order)
        val ts = dev.inbox[1].timeSync
        assertEquals(480, ts.tzOffsetMin); assertEquals("Asia/Shanghai", ts.tzName)
        assertEquals(listOf(LiveTopic.LIVE_TOPIC_RADAR, LiveTopic.LIVE_TOPIC_RIDE_EVENTS), dev.inbox[2].liveSubscribe.topicsList)
        assertEquals(dev.settings, client.state.settings)
    }

    @Test fun onlyDeclaredFeaturesAreUsed() {
        dev.features = listOf(Feature.FEATURE_SETTINGS)
        ready()
        assertEquals(listOf(PhoneMsg.BodyCase.GET_SETTINGS), dev.inbox.drop(1).map { it.bodyCase })
        assertNull(client.voiceEncoder())
        client.sensorCommand(SensorCommand.newBuilder().setAction(SensorAction.SENSOR_SCAN_START).build())
        run()
        assertTrue(sent { it.hasSensorCommand() }.isEmpty())
    }

    @Test fun settingsSaveReplacesMessageFieldsWhole() {
        ready()
        assertTrue(client.setSettings(Settings.newBuilder().setDrivetrain(Drivetrain.newBuilder().addChainrings(50).addCogs(11)).build()))
        run()
        assertTrue(client.setSettings(Settings.newBuilder().setKey5Double(KeyAction.KEY_ACTION_MAP_PAGE).setLightData(LightData.LIGHT_DATA_POWER_ZONE)
            .setLightZoneColors(LightZoneColors.newBuilder().addPowerRgb(0xFF0000)).setDrivetrain(Drivetrain.newBuilder().addAllChainrings(listOf(34, 50)).addAllCogs(listOf(28, 11))).build()))
        assertTrue(client.state.saving)
        run()
        val s = client.state.settings!!
        assertEquals(LinkClient.SettingsResult.SAVED, client.state.settingsResult)
        assertFalse(client.state.saving)
        assertEquals(3, s.revision)
        assertEquals(KeyAction.KEY_ACTION_MAP_PAGE, s.key5Double)
        assertEquals(listOf(34, 50), s.drivetrain.chainringsList)
        assertEquals(listOf(0xFF0000), s.lightZoneColors.powerRgbList)
        assertEquals(dev.settings, s)
    }

    @Test fun secondWriteWhileSavingIsRefused() {
        ready()
        assertTrue(client.setSettings(Settings.newBuilder().setVolumePercent(10).build()))
        assertFalse(client.setSettings(Settings.newBuilder().setVolumePercent(20).build()))
        run()
        assertEquals(10, dev.settings.volumePercent)
    }

    @Test fun conflictShowsDeviceValueAndKeepsIt() {
        ready()
        // 码表菜单刚改过，推送还在路上时手机就发了写入
        dev.editOnDevice { volumePercent = 0 }
        client.setSettings(Settings.newBuilder().setVolumePercent(90).build())
        run()
        assertEquals(LinkClient.SettingsResult.CONFLICT, client.state.settingsResult)
        assertEquals(0, client.state.settings!!.volumePercent)
        assertEquals(0, dev.settings.volumePercent)
    }

    @Test fun deviceMenuEditIsPushed() {
        ready()
        dev.editOnDevice { voicePrompts = false }
        run()
        assertFalse(client.voiceEnabled())
    }

    @Test fun disconnectWhileSavingFailsAndSettingsStayForDisplay() {
        ready()
        client.setSettings(Settings.newBuilder().setVolumePercent(10).build())
        t.drop()
        assertEquals(LinkClient.SettingsResult.FAILED, client.state.settingsResult)
        assertFalse(client.state.saving)
        assertFalse(client.setSettings(Settings.newBuilder().setVolumePercent(10).build()))
        assertTrue(client.state.settings != null)
    }

    @Test fun disconnectDropsPerConnectionState() {
        ready()
        dev.push(DeviceMsg.newBuilder().setDeviceStatus(DeviceStatus.newBuilder().setBatteryPercent(50)).build())
        dev.push(DeviceMsg.newBuilder().setRadarData(RadarData.newBuilder().setConnected(true)).build())
        run()
        assertTrue(client.state.status != null && client.state.radar != null && client.state.sensors != null)
        t.drop()
        assertNull(client.state.status); assertNull(client.state.radar); assertNull(client.state.sensors)
        assertTrue(client.state.settings != null)
    }

    @Test fun reconnectRepeatsTheReadySequence() {
        ready()
        t.drop(); run(2_000)
        assertEquals(Session.State.READY, client.state.session)
        assertEquals(2, sent { it.hasLiveSubscribe() }.size)
        assertEquals(2, sent { it.hasGetSettings() }.size)
    }

    @Test fun radarSensorPairsOverAnt() {
        val radar = Sensor.newBuilder().setTransport(SensorTransport.SENSOR_TRANSPORT_ANT).setAntDeviceNumber(4321).setType(SensorType.SENSOR_RADAR).setName("Bike Radar").build()
        dev.nearby += radar
        ready()
        client.sensorCommand(SensorCommand.newBuilder().setAction(SensorAction.SENSOR_SCAN_START).build())
        run()
        assertTrue(client.state.sensors!!.scanning)
        client.sensorCommand(SensorCommand.newBuilder().setAction(SensorAction.SENSOR_PAIR).setTransport(radar.transport)
            .setAntDeviceNumber(radar.antDeviceNumber).setType(SensorType.SENSOR_RADAR).build())
        run()
        assertEquals(listOf(4321), client.state.sensors!!.sensorsList.map { it.antDeviceNumber })
        assertFalse(client.state.sensors!!.scanning)
    }

    @Test fun rideEventsAreForwarded() {
        ready()
        dev.push(DeviceMsg.newBuilder().setRideEvent(RideEvent.newBuilder().setSeq(5).setType(RideEventType.RIDE_EVENT_TURN).setActive(true).setSide(Side.SIDE_LEFT)).build())
        run()
        assertEquals(listOf(5), events.map { it.seq })
    }
}

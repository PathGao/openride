package io.github.pathgao.openride.hub

import com.google.protobuf.ByteString
import io.github.pathgao.openride.core.link.FakeDevice
import io.github.pathgao.openride.core.link.FakeTransport
import io.github.pathgao.openride.link.AudioCodec
import io.github.pathgao.openride.link.Sensor
import io.github.pathgao.openride.link.SensorTransport
import io.github.pathgao.openride.link.SensorType

fun createDemo(clock: () -> Long): Demo? {
    val dev = FakeDevice(clock).apply {
        fun ble(name: String, type: SensorType, last: Int) = Sensor.newBuilder().setName(name).setType(type)
            .setAddress(ByteString.copyFrom(byteArrayOf(0x12, 0x34, 0x56, 0x78, 0x9a.toByte(), last.toByte()))).build()
        nearby += Sensor.newBuilder().setName("ANT+ 雷达 4321").setType(SensorType.SENSOR_RADAR)
            .setTransport(SensorTransport.SENSOR_TRANSPORT_ANT).setAntDeviceNumber(4321).setAntTransmissionType(1).build()
        nearby += ble("RTL515 尾灯雷达", SensorType.SENSOR_RADAR, 1)
        nearby += ble("Di2 电子变速", SensorType.SENSOR_SHIFTING, 2)
    }
    val t = FakeTransport(dev, clock)
    return object : Demo {
        override val transport = t
        override fun pump() = t.pump()
        override fun lastVoice() = dev.voiceClips.lastOrNull()?.let { (h, data) ->
            val codec = if (h.codec == AudioCodec.AUDIO_OPUS) "Opus" else "IMA ADPCM"
            "演示码表收到第 ${dev.voiceClips.size} 段语音：$codec，%.1f 秒，${data.size} 字节".format(h.durationMs / 1000.0)
        }
    }
}

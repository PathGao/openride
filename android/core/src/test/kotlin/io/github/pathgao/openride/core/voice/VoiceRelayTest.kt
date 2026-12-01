package io.github.pathgao.openride.core.voice

import io.github.pathgao.openride.core.link.FakeDevice
import io.github.pathgao.openride.core.link.FakeTransport
import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.link.AudioCodec
import io.github.pathgao.openride.link.VoicePurpose
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** ANDROID 6.7：路由（发码表 / 手机自己念 / 不念）与「新播报取代旧播报」的交错（L4，手动控制合成完成的顺序）。 */
class VoiceRelayTest {
    private class FakeSynth : VoiceRelay.Synth {
        val pending = ArrayList<Pair<String, (ShortArray?) -> Unit>>()
        val spoken = ArrayList<String>()
        override fun synthesize(text: String, done: (ShortArray?) -> Unit) { pending += text to done }
        override fun speak(text: String) { spoken += text }
        fun finish(text: String, pcm: ShortArray? = tone(300)) = pending.first { it.first == text }.second(pcm)
    }

    private class FakeOut : VoiceRelay.Out {
        var enabled = true
        var encoder: VoiceEncoder? = VoiceClips.adpcm
        val sent = ArrayList<EncodedClip>()
        override fun enabled() = enabled
        override fun encoder() = encoder
        override fun send(clip: EncodedClip) { sent += clip }
    }

    private val synth = FakeSynth()
    private val out = FakeOut()
    private val relay = VoiceRelay(synth, out)

    @Test fun connectedDeviceGetsTheClip() {
        relay.onNavText("前方 200 米右转")
        synth.finish("前方 200 米右转")
        assertEquals(1, out.sent.size)
        assertEquals(AudioCodec.AUDIO_IMA_ADPCM, out.sent[0].codec)
        assertEquals(300, out.sent[0].durationMs)
        assertTrue(synth.spoken.isEmpty())
    }

    @Test fun noDeviceSpeaksOnPhone() {
        out.encoder = null
        relay.onNavText("到达目的地")
        assertEquals(listOf("到达目的地"), synth.spoken)
        assertTrue(synth.pending.isEmpty())
    }

    @Test fun voicePromptsOffDropsEverything() {
        out.enabled = false
        relay.onNavText("左转")
        assertTrue(synth.pending.isEmpty() && synth.spoken.isEmpty() && out.sent.isEmpty())
    }

    @Test fun olderSynthesisFinishingLateIsDropped() {
        relay.onNavText("旧")
        relay.onNavText("新")
        synth.finish("新")
        synth.finish("旧")
        assertEquals(1, out.sent.size)
        assertTrue(synth.spoken.isEmpty())
    }

    @Test fun olderSynthesisFinishingFirstIsAlsoDroppedOnceNewerStarted() {
        relay.onNavText("旧")
        relay.onNavText("新")
        synth.finish("旧")
        assertTrue(out.sent.isEmpty())
        synth.finish("新")
        assertEquals(1, out.sent.size)
    }

    @Test fun deviceLostDuringSynthesisFallsBackToPhone() {
        relay.onNavText("右转")
        out.encoder = null
        synth.finish("右转")
        assertTrue(out.sent.isEmpty())
        assertEquals(listOf("右转"), synth.spoken)
    }

    @Test fun voiceTurnedOffDuringSynthesisSaysNothing() {
        relay.onNavText("右转")
        out.enabled = false
        synth.finish("右转")
        assertTrue(out.sent.isEmpty() && synth.spoken.isEmpty())
    }

    @Test fun failedSynthesisFallsBackToPhone() {
        relay.onNavText("右转")
        synth.finish("右转", null)
        assertEquals(listOf("右转"), synth.spoken)
    }

    @Test fun emptySynthesisFallsBackToPhone() {
        relay.onNavText("右转")
        synth.finish("右转", ShortArray(0))
        assertTrue(out.sent.isEmpty())
        assertEquals(listOf("右转"), synth.spoken)
    }

    /** 合成 → 编码 → 分片 → BLE 消息层 → 假码表按 §13.13 的接收表重组 → 解码，和合成出的声音一致 */
    @Test fun pipelineThroughLinkToDevice() {
        var now = 0L
        val dev = FakeDevice { now }.apply { audioCodecs = listOf(AudioCodec.AUDIO_IMA_ADPCM); mtu = 185 }
        val t = FakeTransport(dev) { now }
        val client = LinkClient("test", t, { now })
        val pcm = tone(2_000, hz = 300.0)
        val synth = FakeSynth()
        val relay = VoiceRelay(synth, object : VoiceRelay.Out {
            override fun enabled() = client.voiceEnabled()
            override fun encoder() = client.voiceEncoder()
            override fun send(clip: EncodedClip) = client.sendVoice(clip)
        })
        fun run(ms: Long) { val end = now + ms; while (now < end) { t.pump(); now += 20 } }
        t.connect(0); run(500)
        assertEquals(Session.State.READY, client.state.session)

        relay.onNavText("第一句")
        synth.finish("第一句", tone(1_000, hz = 600.0))
        relay.onNavText("第二句")
        synth.finish("第二句", pcm)
        run(500)
        // 第一句还在队列里就被第二句撤回，码表只收到第二句
        assertEquals(1, dev.voiceClips.size)
        val (head, data) = dev.voiceClips[0]
        assertEquals(AudioCodec.AUDIO_IMA_ADPCM, head.codec)
        assertEquals(VoicePurpose.VOICE_NAV, head.purpose)
        assertEquals(2_000, head.durationMs)
        val heard = ImaAdpcm.decode(data)
        assertTrue(snr(pcm, heard) > 20, "SNR ${snr(pcm, heard)}")

        // 断开重连后 clip_id 从 1 重新开始，码表照常收
        t.drop(); run(3_000)
        assertEquals(Session.State.READY, client.state.session)
        relay.onNavText("第三句")
        synth.finish("第三句")
        run(500)
        assertEquals(2, dev.voiceClips.size)
        assertEquals(1, dev.voiceClips[1].first.clipId)
    }

    @Test fun deviceWithoutVoiceFeatureMakesPhoneSpeak() {
        var now = 0L
        val dev = FakeDevice { now }.apply { audioCodecs = emptyList() }
        val t = FakeTransport(dev) { now }
        val client = LinkClient("test", t, { now })
        t.connect(0); repeat(20) { t.pump(); now += 20 }
        assertEquals(null, client.voiceEncoder())
    }
}

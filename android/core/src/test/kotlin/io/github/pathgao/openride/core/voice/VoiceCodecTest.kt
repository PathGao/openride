package io.github.pathgao.openride.core.voice

import io.github.pathgao.openride.core.link.Fragments
import io.github.pathgao.openride.link.AudioCodec
import io.github.pathgao.openride.link.VoicePurpose
import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.PI
import kotlin.math.log10
import kotlin.math.sin
import kotlin.random.Random
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

fun tone(ms: Int, hz: Double = 440.0, amp: Double = 8000.0) =
    ShortArray(VoiceClips.SAMPLE_RATE * ms / 1000) { (amp * sin(2 * PI * hz * it / VoiceClips.SAMPLE_RATE)).toInt().toShort() }

/** 信噪比（dB），[b] 和 [a] 等长部分比较 */
fun snr(a: ShortArray, b: ShortArray): Double {
    var sig = 0.0; var err = 0.0
    for (i in 0 until minOf(a.size, b.size)) { sig += a[i] * a[i].toDouble(); val d = (a[i] - b[i]).toDouble(); err += d * d }
    return 10 * log10(sig / maxOf(err, 1.0))
}

class VoiceCodecTest {
    @Test fun adpcmRoundTripKeepsTheSignal() {
        val pcm = tone(1_000)
        val enc = ImaAdpcm.encode(pcm)
        assertEquals(ImaAdpcm.encodedSize(pcm.size), enc.size)
        val dec = ImaAdpcm.decode(enc)
        assertTrue(dec.size - pcm.size in 0..1, "解出 ${dec.size} 个样本")
        assertTrue(snr(pcm, dec) > 20, "SNR ${snr(pcm, dec)}")
    }

    @Test fun adpcmBlockHeaderIsFirstSampleAndIndex() {
        val pcm = tone(200)
        val enc = ImaAdpcm.encode(pcm)
        for (b in enc.indices step ImaAdpcm.BLOCK_BYTES) {
            val first = ByteBuffer.wrap(enc, b, 2).order(ByteOrder.LITTLE_ENDIAN).short
            assertEquals(pcm[b / ImaAdpcm.BLOCK_BYTES * ImaAdpcm.SAMPLES_PER_BLOCK], first)
            assertTrue(enc[b + 2] in 0..88)
            assertEquals(0, enc[b + 3].toInt())
        }
    }

    @Test fun adpcmClipIsCutToByteLimit() {
        val clip = VoiceClips.adpcm.encode(tone(8_000))!!
        assertTrue(clip.data.size <= VoiceClips.MAX_BYTES)
        assertEquals(3030, clip.durationMs)
        assertEquals(1_000, VoiceClips.adpcm.encode(tone(1_000))!!.durationMs)
    }

    @Test fun opusPayloadIsLengthPrefixedAndCut() {
        val packets = List(600) { ByteArray(40) { i -> i.toByte() } }
        val clip = VoiceClips.opus(packets)!!
        assertEquals(10_000, clip.durationMs)
        assertEquals(500 * 41, clip.data.size)
        assertEquals(40, clip.data[0].toInt())
        assertNull(VoiceClips.opus(listOf(ByteArray(256))))
        val big = VoiceClips.opus(List(500) { ByteArray(60) })!!
        assertTrue(big.data.size <= VoiceClips.MAX_BYTES)
    }

    @Test fun choosesDevicePreferenceThatPhoneCanEncode() {
        val opus = object : VoiceEncoder {
            override val codec = AudioCodec.AUDIO_OPUS
            override fun encode(pcm: ShortArray) = null
        }
        assertEquals(opus, VoiceClips.choose(listOf(AudioCodec.AUDIO_OPUS, AudioCodec.AUDIO_IMA_ADPCM), listOf(VoiceClips.adpcm, opus)))
        assertEquals(VoiceClips.adpcm, VoiceClips.choose(listOf(AudioCodec.AUDIO_OPUS, AudioCodec.AUDIO_IMA_ADPCM), listOf(VoiceClips.adpcm)))
        assertNull(VoiceClips.choose(emptyList(), listOf(VoiceClips.adpcm)))
    }

    @Test fun splitFitsOneFragmentAtEveryMtuAndReassembles() {
        val data = Random(3).nextBytes(5_000)
        val clip = EncodedClip(AudioCodec.AUDIO_IMA_ADPCM, data, 1234)
        for (mtu in listOf(23, 185, 247, 517)) {
            val msgs = VoiceClips.split(7, VoicePurpose.VOICE_NAV, clip, mtu)
            val buf = ByteArrayOutputStream()
            msgs.forEachIndexed { i, m ->
                assertTrue(m.serializedSize <= Fragments.payload(mtu), "MTU $mtu 第 $i 条 ${m.serializedSize} 字节")
                assertEquals(1, Fragments.split(m.toByteArray(), mtu, 0).first.size)
                val v = m.voiceClip
                assertEquals(7, v.clipId); assertEquals(i, v.seq); assertEquals(i == msgs.lastIndex, v.last)
                assertEquals(if (i == 0) 1234 else 0, v.durationMs)
                assertEquals(if (i == 0) AudioCodec.AUDIO_IMA_ADPCM else AudioCodec.AUDIO_CODEC_UNSPECIFIED, v.codec)
                buf.write(v.data.toByteArray())
            }
            assertContentEquals(data, buf.toByteArray(), "MTU $mtu")
        }
        // MTU 517 时按 TransferChunk 同样的大小切（§6：一片装满）
        assertTrue(VoiceClips.split(1, VoicePurpose.VOICE_NAV, clip, 517)[1].voiceClip.data.size() >= 499)
    }

    @Test fun emptyClipIsOneLastMessage() {
        val msgs = VoiceClips.split(1, VoicePurpose.VOICE_NAV, EncodedClip(AudioCodec.AUDIO_OPUS, ByteArray(0), 0), 247)
        assertEquals(1, msgs.size)
        assertTrue(msgs[0].voiceClip.last)
    }

    @Test fun wavFromTtsBecomes16kMono() {
        // 22.05 kHz 立体声，两声道相同
        val src = 22_050
        val n = src / 2
        val body = ByteBuffer.allocate(n * 4).order(ByteOrder.LITTLE_ENDIAN)
        repeat(n) { val s = (8000 * sin(2 * PI * 440 * it / src)).toInt().toShort(); body.putShort(s); body.putShort(s) }
        val wav = ByteBuffer.allocate(44 + n * 4).order(ByteOrder.LITTLE_ENDIAN).apply {
            put("RIFF".toByteArray()); putInt(36 + n * 4); put("WAVE".toByteArray())
            put("fmt ".toByteArray()); putInt(16); putShort(1); putShort(2); putInt(src); putInt(src * 4); putShort(4); putShort(16)
            put("data".toByteArray()); putInt(n * 4); put(body.array())
        }.array()
        val pcm = assertNotNull(Wav.toPcm16k(wav))
        assertEquals(8_000, pcm.size)
        assertTrue(snr(tone(500), pcm) > 20, "SNR ${snr(tone(500), pcm)}")
        assertNull(Wav.toPcm16k("not a wav file at all".toByteArray()))
    }
}

package io.github.pathgao.openride.core.voice

import com.google.protobuf.ByteString
import io.github.pathgao.openride.core.generated.Limits
import io.github.pathgao.openride.core.link.Fragments
import io.github.pathgao.openride.link.AudioCodec
import io.github.pathgao.openride.link.PhoneMsg
import io.github.pathgao.openride.link.VoiceClip
import io.github.pathgao.openride.link.VoicePurpose

/** 编码好的一个语音片段，已按 [VoiceClips] 的上限截过。 */
class EncodedClip(val codec: AudioCodec, val data: ByteArray, val durationMs: Int)

/** 16 kHz 单声道 PCM → 一个片段。实现：core 的 IMA ADPCM，app 的 MediaCodec Opus。 */
interface VoiceEncoder {
    val codec: AudioCodec
    /** 编不了（如系统没有编码器）返回 null */
    fun encode(pcm: ShortArray): EncodedClip?
}

/** PROTOCOL §13.13：片段上限与切分。 */
object VoiceClips {
    const val SAMPLE_RATE = 16_000
    const val MAX_MS = 10_000
    const val MAX_BYTES = 24 * 1024

    /**
     * 一段播报只发一个片段：码表上新的导航语音取代旧的，拆成几段发时后一段会打断前一段，所以超限一律截断。
     * IMA ADPCM 受 24 KB 限制，最长约 3 s。
     */
    val adpcm = object : VoiceEncoder {
        override val codec = AudioCodec.AUDIO_IMA_ADPCM
        override fun encode(pcm: ShortArray): EncodedClip {
            val maxSamples = minOf(SAMPLE_RATE / 1000 * MAX_MS, MAX_BYTES / ImaAdpcm.BLOCK_BYTES * ImaAdpcm.SAMPLES_PER_BLOCK)
            val cut = if (pcm.size > maxSamples) pcm.copyOf(maxSamples) else pcm
            return EncodedClip(codec, ImaAdpcm.encode(cut), cut.size * 1000 / SAMPLE_RATE)
        }
    }

    /** Opus 包（每包 [frameMs]）拼成「1 字节长度 + 包」，超过 10 s 或 24 KB 的部分丢掉。超过 255 字节的包无法表示，返回 null。 */
    fun opus(packets: List<ByteArray>, frameMs: Int = 20): EncodedClip? {
        val out = java.io.ByteArrayOutputStream()
        var ms = 0
        for (p in packets) {
            if (p.size > 255) return null
            if (ms + frameMs > MAX_MS || out.size() + 1 + p.size > MAX_BYTES) break
            out.write(p.size); out.write(p); ms += frameMs
        }
        return EncodedClip(AudioCodec.AUDIO_OPUS, out.toByteArray(), ms)
    }

    /** 码表在 DeviceHello.audio_codecs 里按偏好列出，取第一种手机能编的（§13.13）。 */
    fun choose(deviceCodecs: List<AudioCodec>, phone: List<VoiceEncoder>): VoiceEncoder? =
        deviceCodecs.firstNotNullOfOrNull { c -> phone.firstOrNull { it.codec == c } }

    /** 切成若干条 VoiceClip，每条整条 PhoneMsg 装进 [mtu] 下的一个分片（§6）。 */
    fun split(clipId: Int, purpose: VoicePurpose, clip: EncodedClip, mtu: Int): List<PhoneMsg> {
        require(clipId != 0)
        val room = Fragments.payload(mtu)
        val out = ArrayList<PhoneMsg>()
        var off = 0
        while (true) {
            val head = VoiceClip.newBuilder().setClipId(clipId).setSeq(out.size)
            if (out.isEmpty()) head.setCodec(clip.codec).setPurpose(purpose).setDurationMs(clip.durationMs)
            fun build(n: Int) = PhoneMsg.newBuilder().setVoiceClip(
                head.clone().setLast(off + n == clip.data.size).setData(ByteString.copyFrom(clip.data, off, n))).build()
            var n = minOf(Limits.VOICE_CLIP_DATA_BYTES, clip.data.size - off)
            while (n > 0 && build(n).serializedSize > room) n--
            val m = build(n)
            require(m.serializedSize <= room && (n > 0 || m.voiceClip.last)) { "MTU $mtu 装不下 VoiceClip" }
            out += m
            off += n
            if (m.voiceClip.last) return out
        }
    }
}

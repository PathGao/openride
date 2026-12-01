package io.github.pathgao.openride.voice

import android.media.MediaCodec
import android.media.MediaCodecList
import android.media.MediaFormat
import android.os.Build
import android.os.SystemClock
import io.github.pathgao.openride.core.voice.EncodedClip
import io.github.pathgao.openride.core.voice.VoiceClips
import io.github.pathgao.openride.core.voice.VoiceEncoder
import io.github.pathgao.openride.link.AudioCodec
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * ANDROID 6.7 第 3 步：系统自带的 Opus 编码器（API 29 起），16 kHz 单声道 16 kbit/s，每包 20 ms（系统编码器的默认帧长）。
 * 同步调用，跑在调用方线程上；一段 10 s 以内的播报编一次是几十毫秒量级（推测，没量）。
 */
class OpusEncoder private constructor(private val codecName: String) : VoiceEncoder {
    override val codec = AudioCodec.AUDIO_OPUS

    override fun encode(pcm: ShortArray): EncodedClip? = runCatching {
        val c = MediaCodec.createByCodecName(codecName)
        try {
            c.configure(format(), null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            c.start()
            val input = ByteBuffer.allocate(pcm.size * 2).order(ByteOrder.LITTLE_ENDIAN).apply { asShortBuffer().put(pcm) }.array()
            val packets = ArrayList<ByteArray>()
            val info = MediaCodec.BufferInfo()
            var off = 0
            var inputDone = false
            val deadline = SystemClock.elapsedRealtime() + TIMEOUT_MS
            while (SystemClock.elapsedRealtime() < deadline) {
                if (!inputDone) {
                    val i = c.dequeueInputBuffer(WAIT_US)
                    if (i >= 0) {
                        val buf = c.getInputBuffer(i)!!
                        val n = minOf(buf.remaining(), input.size - off)
                        buf.put(input, off, n)
                        val us = off / 2 * 1_000_000L / VoiceClips.SAMPLE_RATE
                        off += n
                        inputDone = off >= input.size
                        c.queueInputBuffer(i, 0, n, us, if (inputDone) MediaCodec.BUFFER_FLAG_END_OF_STREAM else 0)
                    }
                }
                val o = c.dequeueOutputBuffer(info, WAIT_US)
                if (o < 0) continue
                if (info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG == 0 && info.size > 0) {
                    val buf = c.getOutputBuffer(o)!!
                    packets += ByteArray(info.size).also { buf.position(info.offset); buf.get(it) }
                }
                c.releaseOutputBuffer(o, false)
                if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) return@runCatching VoiceClips.opus(packets)
            }
            null
        } finally {
            c.release()
        }
    }.getOrNull()

    companion object {
        private const val WAIT_US = 10_000L
        private const val TIMEOUT_MS = 5_000L

        private fun format() = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_OPUS, VoiceClips.SAMPLE_RATE, 1)
            .apply { setInteger(MediaFormat.KEY_BIT_RATE, 16_000) }

        /** 系统没有 Opus 编码器（API 29 以下或厂商删了）时为 null，码表要 Opus 时退到 IMA ADPCM */
        fun createIfAvailable(): OpusEncoder? {
            if (Build.VERSION.SDK_INT < 29) return null
            return runCatching { MediaCodecList(MediaCodecList.REGULAR_CODECS).findEncoderForFormat(format()) }.getOrNull()?.let(::OpusEncoder)
        }
    }
}

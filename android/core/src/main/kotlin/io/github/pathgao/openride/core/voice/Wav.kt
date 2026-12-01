package io.github.pathgao.openride.core.voice

import java.nio.ByteBuffer
import java.nio.ByteOrder

/** 系统 TTS 的 synthesizeToFile 写出的 WAV → 16 kHz 单声道 PCM（ANDROID 6.7 第 2 步）。只认 16 位 PCM。 */
object Wav {
    fun toPcm16k(wav: ByteArray): ShortArray? {
        val b = ByteBuffer.wrap(wav).order(ByteOrder.LITTLE_ENDIAN)
        if (wav.size < 12 || String(wav, 0, 4) != "RIFF" || String(wav, 8, 4) != "WAVE") return null
        var rate = 0; var channels = 0; var bits = 0
        var p = 12
        while (p + 8 <= wav.size) {
            val id = String(wav, p, 4)
            // TTS 引擎边写边合成时 data 块长度可能还是 0 或不准，按文件剩余长度取
            val len = b.getInt(p + 4).let { if (it <= 0 || p + 8 + it > wav.size) wav.size - p - 8 else it }
            when (id) {
                "fmt " -> {
                    if (b.getShort(p + 8).toInt() != 1) return null
                    channels = b.getShort(p + 10).toInt(); rate = b.getInt(p + 12); bits = b.getShort(p + 22).toInt()
                }
                "data" -> {
                    if (bits != 16 || channels < 1 || rate <= 0) return null
                    val frames = len / 2 / channels
                    val mono = ShortArray(frames) { f ->
                        var s = 0
                        for (c in 0 until channels) s += b.getShort(p + 8 + (f * channels + c) * 2)
                        (s / channels).toShort()
                    }
                    return resample(mono, rate, VoiceClips.SAMPLE_RATE)
                }
            }
            p += 8 + len + (len and 1)
        }
        return null
    }

    /** 线性插值重采样。语音降到 16 kHz 前没有低通，混叠对导航语音的可懂度影响小（推测）。 */
    private fun resample(pcm: ShortArray, from: Int, to: Int): ShortArray {
        if (from == to || pcm.isEmpty()) return pcm
        val n = (pcm.size.toLong() * to / from).toInt()
        return ShortArray(n) { i ->
            val x = i.toDouble() * from / to
            val k = x.toInt().coerceAtMost(pcm.size - 1)
            val k1 = minOf(k + 1, pcm.size - 1)
            (pcm[k] + (pcm[k1] - pcm[k]) * (x - k)).toInt().toShort()
        }
    }
}

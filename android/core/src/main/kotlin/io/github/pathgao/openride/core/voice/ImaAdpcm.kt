package io.github.pathgao.openride.core.voice

/**
 * PROTOCOL §13.13 的 IMA ADPCM：16 kHz 单声道，256 字节一块，与 WAV 的 IMA ADPCM（微软格式）单声道块相同。
 * 块头 4 字节：首个样本 int16 小端、步长索引、0；其后每字节两个样本，低 4 位在前。整块 505 个样本。
 * 最后一块可以不满：4 + ceil((样本数 - 1) / 2) 字节，样本数为偶数时末尾多解出一个补位样本。
 */
object ImaAdpcm {
    const val BLOCK_BYTES = 256
    const val SAMPLES_PER_BLOCK = 1 + (BLOCK_BYTES - 4) * 2

    private val STEPS = intArrayOf(
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
        130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
        1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
        7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
    )
    private val INDEX = intArrayOf(-1, -1, -1, -1, 2, 4, 6, 8)

    fun encodedSize(samples: Int): Int {
        val full = samples / SAMPLES_PER_BLOCK
        val rest = samples % SAMPLES_PER_BLOCK
        return full * BLOCK_BYTES + if (rest == 0) 0 else 4 + rest / 2
    }

    fun encode(pcm: ShortArray): ByteArray {
        val out = ByteArray(encodedSize(pcm.size))
        var o = 0
        var index = 0
        var i = 0
        while (i < pcm.size) {
            val n = minOf(SAMPLES_PER_BLOCK, pcm.size - i)
            var pred = pcm[i].toInt()
            out[o] = pred.toByte(); out[o + 1] = (pred shr 8).toByte(); out[o + 2] = index.toByte(); out[o + 3] = 0
            o += 4
            var k = 1
            while (k < n) {
                var byte = 0
                for (half in 0..1) {
                    // 奇数样本数的块末尾补一个和前一样本相同的值
                    val s = if (k + half < n) pcm[i + k + half].toInt() else pred
                    var diff = s - pred
                    var nib = 0
                    if (diff < 0) { nib = 8; diff = -diff }
                    var step = STEPS[index]
                    var delta = step shr 3
                    if (diff >= step) { nib = nib or 4; diff -= step; delta += step }
                    step = step shr 1
                    if (diff >= step) { nib = nib or 2; diff -= step; delta += step }
                    step = step shr 1
                    if (diff >= step) { nib = nib or 1; delta += step }
                    pred = (if (nib and 8 != 0) pred - delta else pred + delta).coerceIn(-32768, 32767)
                    index = (index + INDEX[nib and 7]).coerceIn(0, STEPS.size - 1)
                    byte = byte or (nib shl (4 * half))
                }
                out[o++] = byte.toByte()
                k += 2
            }
            i += n
        }
        return out
    }

    /** 码表侧解码的参考实现，测试和固件对照用。 */
    fun decode(data: ByteArray): ShortArray {
        val out = ShortArray(data.size * 2)
        var n = 0
        var b = 0
        while (b + 4 <= data.size) {
            val end = minOf(b + BLOCK_BYTES, data.size)
            var pred = (data[b].toInt() and 0xff) or (data[b + 1].toInt() shl 8)
            var index = (data[b + 2].toInt() and 0xff).coerceIn(0, STEPS.size - 1)
            out[n++] = pred.toShort()
            for (p in b + 4 until end) {
                for (half in 0..1) {
                    val nib = (data[p].toInt() shr (4 * half)) and 0xf
                    val step = STEPS[index]
                    var delta = step shr 3
                    if (nib and 4 != 0) delta += step
                    if (nib and 2 != 0) delta += step shr 1
                    if (nib and 1 != 0) delta += step shr 2
                    pred = (if (nib and 8 != 0) pred - delta else pred + delta).coerceIn(-32768, 32767)
                    index = (index + INDEX[nib and 7]).coerceIn(0, STEPS.size - 1)
                    out[n++] = pred.toShort()
                }
            }
            b = end
        }
        return out.copyOf(n)
    }
}

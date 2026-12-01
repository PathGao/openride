package io.github.pathgao.openride.core.link

import java.io.ByteArrayOutputStream

/** PROTOCOL §5 分片：头 1 字节，bit7 START，bit6 END，bit5..0 序号（每方向 0..63 循环）。 */
object Fragments {
    const val START = 0x80
    const val END = 0x40
    const val SEQ_MASK = 0x3f

    /** 一片能带的消息字节数：MTU - 3（ATT 头）- 1（分片头）。 */
    fun payload(mtu: Int) = mtu - 4

    /** 按 [mtu] 切片，第一片用序号 [seq]。返回各片和下一条消息该用的序号。空消息也占一片。 */
    fun split(msg: ByteArray, mtu: Int, seq: Int): Pair<List<ByteArray>, Int> {
        val n = payload(mtu)
        require(n > 0) { "MTU $mtu 太小" }
        val count = maxOf(1, (msg.size + n - 1) / n)
        var s = seq
        val out = List(count) { i ->
            val from = i * n
            val len = minOf(n, msg.size - from)
            val head = (if (i == 0) START else 0) or (if (i == count - 1) END else 0) or (s and SEQ_MASK)
            s = (s + 1) and SEQ_MASK
            ByteArray(len + 1).also { it[0] = head.toByte(); msg.copyInto(it, 1, from, from + len) }
        }
        return out to s
    }
}

/**
 * PROTOCOL §5 重组。跳号、中途 START、没有 START 的续片、超 [maxMessage]：丢掉半条消息并计数，
 * 等下一个 START。新连接的第一片不检查序号：App 重启而链路没断时码表的序号不从 0 开始（§10.2）。
 */
class Reassembler(private val maxMessage: Int) {
    var errors = 0
        private set
    private var buf: ByteArrayOutputStream? = null
    private var expect = -1

    fun reset() {
        buf = null; expect = -1
    }

    /** 收到一片。凑齐一条消息时返回它。 */
    fun accept(frag: ByteArray): ByteArray? {
        if (frag.isEmpty()) { errors++; return null }
        val head = frag[0].toInt() and 0xff
        val seq = head and Fragments.SEQ_MASK
        val start = head and Fragments.START != 0
        val jumped = expect >= 0 && seq != expect
        expect = (seq + 1) and Fragments.SEQ_MASK
        if (jumped || (start && buf != null) || (!start && buf == null)) {
            errors++; buf = null
            if (!start) return null
        }
        if (start) buf = ByteArrayOutputStream()
        val b = buf!!
        b.write(frag, 1, frag.size - 1)
        if (b.size() > maxMessage) { errors++; buf = null; return null }
        if (head and Fragments.END == 0) return null
        buf = null
        return b.toByteArray()
    }
}

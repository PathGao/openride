package io.github.pathgao.openride.core.link

import com.google.protobuf.ByteString
import io.github.pathgao.openride.link.PhoneMsg
import io.github.pathgao.openride.link.TransferChunk
import kotlin.test.Test
import kotlin.test.assertEquals

class TxQueueTest {
    @Test fun lanesAreStrictlyPrioritised() {
        val q = TxQueue<String>()
        q.offer(Lane.FILE, "f1"); q.offer(Lane.MAP_FRAME, "m1"); q.offer(Lane.FILE, "f2")
        q.offer(Lane.CONTROL, "c1"); q.offer(Lane.MAP_FRAME, "m2")
        assertEquals("c1", q.poll()); assertEquals("m1", q.poll())
        q.offer(Lane.CONTROL, "c2")
        assertEquals(listOf("c2", "m2", "f1", "f2", null), List(5) { q.poll() })
    }

    @Test fun removeOnlyTouchesOneLane() {
        val q = TxQueue<String>()
        q.offer(Lane.MAP_FRAME, "x"); q.offer(Lane.FILE, "x")
        q.remove(Lane.MAP_FRAME) { it == "x" }
        assertEquals(listOf("x", null), List(2) { q.poll() })
    }

    // §6：块按「整条消息正好装进一个分片」取大小，所以控制消息最多等一个分片
    @Test fun chunkMessageFillsExactlyOneFragment() {
        assertEquals(listOf(167, 229, 499, 5), listOf(185, 247, 517, 23).map(::chunkDataSize))
        for (mtu in listOf(23, 185, 247, 517)) for (offset in listOf(0, 300, Int.MAX_VALUE, -1)) {
            val m = PhoneMsg.newBuilder().setTransferChunk(TransferChunk.newBuilder().setXferId(127).setOffset(offset)
                .setData(ByteString.copyFrom(ByteArray(chunkDataSize(mtu))))).build()
            assert(m.serializedSize <= Fragments.payload(mtu)) { "mtu=$mtu offset=$offset size=${m.serializedSize}" }
            assertEquals(1, Fragments.split(m.toByteArray(), mtu, 0).first.size)
        }
    }
}

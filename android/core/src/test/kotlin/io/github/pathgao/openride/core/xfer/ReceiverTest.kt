package io.github.pathgao.openride.core.xfer

import io.github.pathgao.openride.core.xfer.Receiver.Out
import io.github.pathgao.openride.core.xfer.Receiver.State
import io.github.pathgao.openride.link.ResultCode
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** PROTOCOL §11.5 接收方表（RECEIVING 行和终态行）。 */
class ReceiverTest {
    private class Mem(size: Int, val ok: Boolean = true) : Sink {
        val data = ByteArray(size)
        override fun write(offset: Int, data: ByteArray) { data.copyInto(this.data, offset) }
        override fun verify() = if (ok) ResultCode.RESULT_OK else ResultCode.RESULT_CHECKSUM
    }
    private fun bytes(n: Int, v: Int = 1) = ByteArray(n) { v.toByte() }

    @Test fun readyAndRepeatedBegin() {
        val r = Receiver(1000, 300, 400, Mem(1000), 0)
        assertEquals(listOf<Out>(Out.Ready(300, 400)), r.ready())
        assertEquals(listOf<Out>(Out.Ready(300, 400)), r.ready())
    }

    @Test fun inOrderChunksAckAtHalfWindow() {
        val m = Mem(1000)
        val r = Receiver(1000, 0, 400, m, 0)
        assertTrue(r.onChunk(0, bytes(100, 7), 1).isEmpty())
        assertEquals(listOf<Out>(Out.Ack(200, 400, false)), r.onChunk(100, bytes(100, 8), 2))
        assertEquals(7, m.data[0].toInt()); assertEquals(8, m.data[199].toInt())
    }

    @Test fun idleAfterChunkAcksAfter200ms() {
        val r = Receiver(1000, 0, 400, Mem(1000), 0)
        r.onChunk(0, bytes(10), 1_000)
        assertTrue(r.tick(1_199).isEmpty())
        assertEquals(listOf<Out>(Out.Ack(10, 400, false)), r.tick(1_200))
        assertTrue(r.tick(1_400).isEmpty())
    }

    @Test fun gapAndBeyondWindowAreDroppedWithGapAck() {
        val r = Receiver(1000, 0, 400, Mem(1000), 0)
        assertEquals(listOf<Out>(Out.Ack(0, 400, true)), r.onChunk(100, bytes(10), 1))
        assertEquals(listOf<Out>(Out.Ack(0, 400, true)), r.onChunk(0, bytes(401), 1))
        assertEquals(0, r.received)
    }

    @Test fun duplicateIsDroppedSilently() {
        val r = Receiver(1000, 0, 400, Mem(1000), 0)
        r.onChunk(0, bytes(50), 1)
        assertTrue(r.onChunk(0, bytes(50), 2).isEmpty())
        assertEquals(50, r.received)
    }

    @Test fun endVerifies() {
        Receiver(10, 0, 400, Mem(10), 0).also {
            it.onChunk(0, bytes(10), 1)
            assertEquals(listOf<Out>(Out.Done(ResultCode.RESULT_OK)), it.onEnd()); assertEquals(State.DONE, it.state)
        }
        Receiver(10, 0, 400, Mem(10, ok = false), 0).also {
            it.onChunk(0, bytes(10), 1)
            assertEquals(listOf<Out>(Out.Done(ResultCode.RESULT_CHECKSUM)), it.onEnd()); assertEquals(State.FAILED, it.state)
        }
        Receiver(10, 0, 400, Mem(10), 0).also {
            it.onChunk(0, bytes(4), 1)
            assertEquals(listOf<Out>(Out.Ack(4, 400, true)), it.onEnd()); assertEquals(State.RECEIVING, it.state)
        }
    }

    @Test fun cancelIdleDisconnect() {
        Receiver(10, 0, 400, Mem(10), 0).also {
            assertEquals(listOf<Out>(Out.Cancel(ResultCode.RESULT_STORAGE_BUSY)), it.cancelLocal(ResultCode.RESULT_STORAGE_BUSY))
            assertEquals(State.CANCELLED, it.state)
        }
        Receiver(10, 0, 400, Mem(10), 0).also { it.onPeerCancel(); assertEquals(State.CANCELLED, it.state) }
        Receiver(10, 0, 400, Mem(10), 0).also { it.tick(15_000); assertEquals(State.FAILED, it.state) }
        Receiver(10, 0, 400, Mem(10), 0).also { it.onDisconnected(); assertEquals(State.FAILED, it.state) }
    }

    @Test fun terminalDropsEverything() {
        val m = Mem(10)
        val r = Receiver(10, 0, 400, m, 0).also { it.onPeerCancel() }
        assertTrue(r.onChunk(0, bytes(10, 9), 1).isEmpty() && r.onEnd().isEmpty() && r.ready().isEmpty() && r.tick(1).isEmpty())
        assertContentEquals(ByteArray(10), m.data)
    }
}

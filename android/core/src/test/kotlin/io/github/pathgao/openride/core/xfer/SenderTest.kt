package io.github.pathgao.openride.core.xfer

import io.github.pathgao.openride.core.xfer.Sender.Out
import io.github.pathgao.openride.core.xfer.Sender.State
import io.github.pathgao.openride.link.ResultCode
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** PROTOCOL §11.4 发送方表，按行列逐格。 */
class SenderTest {
    // 1000 字节，块 100，窗口 300
    private fun streaming() = Sender(1000, 100, 0).also { it.onReady(0, 300, 0) }
    private fun endSent() = Sender(200, 100, 0).also { it.onReady(0, 1000, 0) }

    @Test fun readyStreamsFromStartOffsetWithinWindow() {
        val s = Sender(1000, 100, 0)
        assertEquals(listOf<Out>(Out.Chunk(400, 100), Out.Chunk(500, 100), Out.Chunk(600, 50)), s.onReady(400, 250, 0))
        assertEquals(State.STREAMING, s.state)
    }

    @Test fun ackBeyondSentSkipsAhead() {
        val s = streaming()
        assertEquals(listOf<Out>(Out.Chunk(500, 100), Out.Chunk(600, 100), Out.Chunk(700, 100)), s.onAck(500, 300, false, 1))
    }

    @Test fun resumeAtTotalSizeGoesStraightToEnd() {
        val s = Sender(1000, 100, 0)
        assertEquals(listOf<Out>(Out.End), s.onReady(1000, 300, 0))
        assertEquals(State.END_SENT, s.state)
    }

    @Test fun beginSentRow() {
        val s = Sender(1000, 100, 0)
        assertTrue(s.onAck(100, 300, false, 0).isEmpty()); assertTrue(s.onAck(0, 300, true, 0).isEmpty())
        assertTrue(s.onDone(ResultCode.RESULT_OK).isEmpty()); assertEquals(State.BEGIN_SENT, s.state)
        assertEquals(listOf<Out>(Out.Begin), s.tick(2_000))
        assertEquals(listOf<Out>(Out.Begin), s.tick(4_000))
        assertTrue(s.tick(6_000).isEmpty()); assertEquals(State.FAILED, s.state)
        assertEquals(ResultCode.RESULT_TIMEOUT, s.reason)
        Sender(1000, 100, 0).also { it.onResultError(ResultCode.RESULT_BUSY); assertEquals(State.FAILED, it.state) }
        Sender(1000, 100, 0).also {
            assertEquals(listOf<Out>(Out.Cancel(ResultCode.RESULT_CANCELLED)), it.cancelLocal()); assertEquals(State.CANCELLED, it.state)
        }
        Sender(1000, 100, 0).also { it.onPeerCancel(ResultCode.RESULT_NO_SPACE); assertEquals(State.CANCELLED, it.state) }
        Sender(1000, 100, 0).also { it.onDisconnected(); assertEquals(State.FAILED, it.state) }
    }

    @Test fun streamingRow() {
        streaming().also { assertTrue(it.onReady(0, 300, 1).isEmpty()) }
        streaming().also { assertEquals(listOf<Out>(Out.Chunk(300, 100), Out.Chunk(400, 100)), it.onAck(200, 300, false, 1)) }
        streaming().also { assertEquals(listOf<Out>(Out.Chunk(100, 100), Out.Chunk(200, 100)), it.onAck(100, 200, true, 1)) }
        streaming().also { it.onResultError(ResultCode.RESULT_INTERNAL); assertEquals(State.FAILED, it.state) }
        streaming().also {
            assertEquals(listOf<Out>(Out.Chunk(0, 100), Out.Chunk(100, 100), Out.Chunk(200, 100)), it.tick(2_000))
            it.tick(4_000)
            assertEquals(listOf<Out>(Out.Cancel(ResultCode.RESULT_TIMEOUT)), it.tick(6_000)); assertEquals(State.FAILED, it.state)
        }
        streaming().also { it.onDone(ResultCode.RESULT_OK); assertEquals(State.FAILED, it.state) }  // 协议错误
        streaming().also { it.onDone(ResultCode.RESULT_CHECKSUM); assertEquals(State.FAILED, it.state) }
        streaming().also {
            assertEquals(listOf<Out>(Out.Cancel(ResultCode.RESULT_CANCELLED)), it.cancelLocal()); assertEquals(State.CANCELLED, it.state)
        }
        streaming().also { it.onPeerCancel(ResultCode.RESULT_STORAGE_BUSY); assertEquals(State.CANCELLED, it.state) }
        streaming().also { it.onDisconnected(); assertEquals(State.FAILED, it.state) }
    }

    @Test fun progressResetsStallCount() {
        val s = streaming()
        s.tick(2_000); s.tick(4_000)
        s.onAck(100, 300, false, 4_500)
        s.tick(6_500); s.tick(8_500)
        assertEquals(State.STREAMING, s.state)
    }

    @Test fun zeroWindowWaitsWithoutTimeout() {
        val s = Sender(1000, 100, 0)
        assertTrue(s.onReady(0, 0, 0).isEmpty())
        assertTrue(s.tick(60_000).isEmpty()); assertEquals(State.STREAMING, s.state)
        assertEquals(listOf<Out>(Out.Chunk(0, 100)), s.onAck(0, 100, false, 60_001))
    }

    @Test fun sendingTheLastChunkSendsEnd() {
        val s = Sender(200, 100, 0)
        assertEquals(listOf<Out>(Out.Chunk(0, 100), Out.Chunk(100, 100), Out.End), s.onReady(0, 1000, 0))
    }

    @Test fun endSentRow() {
        endSent().also { assertTrue(it.onReady(0, 1, 1).isEmpty()) }
        endSent().also { assertTrue(it.onAck(200, 1000, false, 1).isEmpty()); assertEquals(State.END_SENT, it.state) }
        endSent().also { assertEquals(listOf<Out>(Out.Chunk(100, 100), Out.End), it.onAck(100, 1000, true, 1)) }
        endSent().also { it.onResultError(ResultCode.RESULT_INTERNAL); assertEquals(State.FAILED, it.state) }
        endSent().also {
            assertEquals(listOf<Out>(Out.End), it.tick(2_000))
            assertEquals(State.END_SENT, it.state)
            assertTrue(it.tick(30_000).isEmpty()); assertEquals(State.FAILED, it.state)
        }
        endSent().also { it.onDone(ResultCode.RESULT_OK); assertEquals(State.DONE, it.state) }
        endSent().also { it.onDone(ResultCode.RESULT_CHECKSUM); assertEquals(State.FAILED, it.state) }
        endSent().also { it.cancelLocal(); assertEquals(State.CANCELLED, it.state) }
        endSent().also { it.onPeerCancel(ResultCode.RESULT_CANCELLED); assertEquals(State.CANCELLED, it.state) }
        endSent().also { it.onDisconnected(); assertEquals(State.FAILED, it.state) }
    }

    @Test fun terminalIgnoresEverything() {
        val s = endSent().also { it.onDone(ResultCode.RESULT_OK) }
        assertTrue(s.onAck(0, 100, true, 1).isEmpty() && s.cancelLocal().isEmpty() && s.tick(100_000).isEmpty())
        s.onDisconnected(); s.onResultError(ResultCode.RESULT_BUSY)
        assertEquals(State.DONE, s.state)
    }
}

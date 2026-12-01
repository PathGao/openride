package io.github.pathgao.openride.core.xfer

import io.github.pathgao.openride.link.ResultCode

/**
 * PROTOCOL §11.4 发送方状态机。两端共用：手机上传、码表（含 FakeDevice）发 FIT。
 * 只管偏移、窗口、超时，消息由调用方按 [Out] 组装。单线程使用，时间由调用方传入。
 */
class Sender(private val size: Int, private val chunkSize: Int, now: Long) {
    enum class State { BEGIN_SENT, STREAMING, END_SENT, DONE, FAILED, CANCELLED }

    sealed interface Out {
        data object Begin : Out
        data class Chunk(val offset: Int, val length: Int) : Out
        data object End : Out
        data class Cancel(val reason: ResultCode) : Out
    }

    var state = State.BEGIN_SENT
        private set
    /** 失败或取消的原因，给界面和日志 */
    var reason: ResultCode = ResultCode.RESULT_OK
        private set
    private var acked = 0
    private var sent = 0
    private var window = 0
    private var stalls = 0
    private var lastProgress = now
    private var endSince = 0L

    val terminal get() = state == State.DONE || state == State.FAILED || state == State.CANCELLED

    fun onReady(startOffset: Int, window: Int, now: Long): List<Out> {
        if (state != State.BEGIN_SENT) return emptyList()
        acked = startOffset.coerceIn(0, size); sent = acked; this.window = window
        state = State.STREAMING; stalls = 0; lastProgress = now
        return pump(now)
    }

    fun onAck(offset: Int, window: Int, gap: Boolean, now: Long): List<Out> {
        if (state != State.STREAMING && state != State.END_SENT) return emptyList()
        if (state == State.END_SENT && !gap) return emptyList()
        this.window = window
        if (offset > acked) { acked = minOf(offset, size); sent = maxOf(sent, acked); stalls = 0; lastProgress = now }
        if (gap) { sent = offset.coerceIn(acked, size); state = State.STREAMING }
        return pump(now)
    }

    fun onResultError(code: ResultCode) = fail(code)

    fun onDone(code: ResultCode): List<Out> = when {
        terminal || state == State.BEGIN_SENT -> emptyList()
        state == State.END_SENT && code == ResultCode.RESULT_OK -> { state = State.DONE; emptyList() }
        // STREAMING 下收到 Done{OK} 是协议错误（§11.4）
        state == State.STREAMING && code == ResultCode.RESULT_OK -> fail(ResultCode.RESULT_BAD_REQUEST)
        else -> fail(code)
    }

    fun cancelLocal(reason: ResultCode = ResultCode.RESULT_CANCELLED): List<Out> {
        if (terminal) return emptyList()
        state = State.CANCELLED; this.reason = reason
        return listOf(Out.Cancel(reason))
    }

    fun onPeerCancel(reason: ResultCode): List<Out> {
        if (!terminal) { state = State.CANCELLED; this.reason = reason }
        return emptyList()
    }

    /** 断开：可续传的由调用方按 sha256 记下，重连后发新 Begin（§11.6）。 */
    fun onDisconnected() = fail(ResultCode.RESULT_CANCELLED)

    fun tick(now: Long): List<Out> {
        when (state) {
            State.BEGIN_SENT -> if (now - lastProgress >= STALL_MS) {
                lastProgress = now
                return if (++stalls >= MAX_STALLS) fail(ResultCode.RESULT_TIMEOUT) else listOf(Out.Begin)
            }
            State.STREAMING -> if (sent > acked && now - lastProgress >= STALL_MS) {
                lastProgress = now
                if (++stalls >= MAX_STALLS) return fail(ResultCode.RESULT_TIMEOUT) + Out.Cancel(ResultCode.RESULT_TIMEOUT)
                sent = acked
                return pump(now)
            }
            State.END_SENT -> when {
                now - endSince >= END_TOTAL_MS -> return fail(ResultCode.RESULT_TIMEOUT)
                now - lastProgress >= STALL_MS -> { lastProgress = now; return listOf(Out.End) }
            }
            else -> {}
        }
        return emptyList()
    }

    private fun pump(now: Long): List<Out> {
        if (state != State.STREAMING) return emptyList()
        val out = ArrayList<Out>()
        while (sent < size) {
            val len = minOf(chunkSize, size - sent, acked + window - sent)
            if (len <= 0) break
            out += Out.Chunk(sent, len); sent += len
        }
        if (sent == size) { state = State.END_SENT; endSince = now; lastProgress = now; out += Out.End }
        return out
    }

    private fun fail(code: ResultCode): List<Out> {
        if (!terminal) { state = State.FAILED; reason = code }
        return emptyList()
    }

    companion object {
        const val STALL_MS = 2_000L
        const val MAX_STALLS = 3
        const val END_TOTAL_MS = 30_000L
    }
}

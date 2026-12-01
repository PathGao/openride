package io.github.pathgao.openride.core.xfer

import io.github.pathgao.openride.link.ResultCode

/** 接收方把数据交给它。[write] 返回时数据已持久保存（§11.3「确认的含义」）。 */
interface Sink {
    fun write(offset: Int, data: ByteArray)
    /** 收完后校验：OK 或 CHECKSUM */
    fun verify(): ResultCode
}

/**
 * PROTOCOL §11.5 接收方状态机。两端共用：手机下载 FIT、FakeDevice 收上传。
 * 「（无）」状态由调用方处理（查种类、空间、名额后才建本对象）。校验在 [onEnd] 里同步完成，
 * 所以 VERIFYING 不单独出现。单线程使用，时间由调用方传入。
 */
class Receiver(
    private val size: Int,
    startOffset: Int,
    private val window: Int,
    private val sink: Sink,
    now: Long,
) {
    enum class State { RECEIVING, DONE, FAILED, CANCELLED }

    sealed interface Out {
        data class Ready(val startOffset: Int, val window: Int) : Out
        data class Ack(val offset: Int, val window: Int, val gap: Boolean) : Out
        data class Done(val code: ResultCode) : Out
        data class Cancel(val reason: ResultCode) : Out
    }

    var state = State.RECEIVING
        private set
    var received = startOffset
        private set
    private var acked = startOffset
    private var lastChunk = now
    private var ackDue = false

    val terminal get() = state != State.RECEIVING

    /** 第一次和 Begin 重发时都回这个（§11.5「同 xfer_id：重回 Ready」）。 */
    fun ready(): List<Out> = if (terminal) emptyList() else listOf(Out.Ready(received, window))

    fun onChunk(offset: Int, data: ByteArray, now: Long): List<Out> {
        if (terminal) return emptyList()
        lastChunk = now
        if (offset < received) return emptyList()  // 重复块，不回 gap
        if (offset > received || offset + data.size > acked + window || offset + data.size > size) {
            return ack(gap = true)
        }
        sink.write(offset, data)
        received += data.size
        ackDue = true
        return if (received - acked >= window / 2) ack(gap = false) else emptyList()
    }

    fun onEnd(): List<Out> {
        if (terminal) return emptyList()
        // 没收齐：回 gap，留在 RECEIVING，发送方在 END_SENT 收到 gap 回到 STREAMING（§11.5）
        if (received < size) return ack(gap = true)
        val code = sink.verify()
        state = if (code == ResultCode.RESULT_OK) State.DONE else State.FAILED
        return listOf(Out.Done(code))
    }

    fun cancelLocal(reason: ResultCode): List<Out> {
        if (terminal) return emptyList()
        state = State.CANCELLED
        return listOf(Out.Cancel(reason))
    }

    fun onPeerCancel() { if (!terminal) state = State.CANCELLED }

    fun onDisconnected() { if (!terminal) state = State.FAILED }

    fun tick(now: Long): List<Out> {
        if (terminal) return emptyList()
        if (now - lastChunk >= IDLE_MS) { state = State.FAILED; return emptyList() }
        if (ackDue && now - lastChunk >= ACK_DELAY_MS) return ack(gap = false)
        return emptyList()
    }

    private fun ack(gap: Boolean): List<Out> {
        acked = received; ackDue = false
        return listOf(Out.Ack(received, window, gap))
    }

    companion object {
        const val ACK_DELAY_MS = 200L
        const val IDLE_MS = 15_000L
    }
}

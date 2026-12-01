package io.github.pathgao.openride.core.link

import io.github.pathgao.openride.link.DeviceMsg
import io.github.pathgao.openride.link.PhoneMsg

/**
 * PROTOCOL §8 请求表：req 本连接内从 1 递增；最多 [maxInFlight] 个未回复，超出的排队；
 * 超时 [timeoutMs] 重试一次（同一 req），再超时算失败。所有请求都可安全重试（§8）。
 * 时间由调用方传入，单线程使用。
 */
class RequestTable<T>(private val maxInFlight: Int = 4, private val timeoutMs: Long = 5_000) {
    sealed interface Outcome<T> {
        val tag: T
        data class Reply<T>(override val tag: T, val msg: DeviceMsg) : Outcome<T>
        data class Failed<T>(override val tag: T) : Outcome<T>
    }

    /** 一次操作的结果：要发出的消息和结束了的请求。 */
    data class Step<T>(val send: List<PhoneMsg> = emptyList(), val done: List<Outcome<T>> = emptyList())

    private class Entry<T>(val msg: PhoneMsg, val tag: T, var sentAt: Long, var retried: Boolean = false)

    private var nextReq = 1
    private val inFlight = LinkedHashMap<Int, Entry<T>>()
    private val waiting = ArrayDeque<Pair<PhoneMsg, T>>()

    val pending get() = inFlight.size + waiting.size

    /** 分配一个 req。Hello 不走请求表（超时规则不同，§10.2），但和请求共用编号。 */
    fun allocate(): Int = nextReq++

    /** [msg] 的 req 字段由这里填。 */
    fun submit(msg: PhoneMsg, tag: T, now: Long): Step<T> {
        waiting.addLast(msg to tag)
        return Step(send = drain(now))
    }

    fun onReply(msg: DeviceMsg, now: Long): Step<T> {
        val e = inFlight.remove(msg.req) ?: return Step()
        return Step(send = drain(now), done = listOf(Outcome.Reply(e.tag, msg)))
    }

    fun tick(now: Long): Step<T> {
        val send = ArrayList<PhoneMsg>()
        val done = ArrayList<Outcome<T>>()
        val it = inFlight.values.iterator()
        while (it.hasNext()) {
            val e = it.next()
            if (now - e.sentAt < timeoutMs) continue
            if (e.retried) { it.remove(); done += Outcome.Failed(e.tag) }
            else { e.retried = true; e.sentAt = now; send += e.msg }
        }
        send += drain(now)
        return Step(send, done)
    }

    /** 断开：req 计数归零（§10.4），未完成的全部失败。 */
    fun reset(): List<Outcome<T>> {
        val failed = (inFlight.values.map { it.tag } + waiting.map { it.second }).map { Outcome.Failed(it) }
        inFlight.clear(); waiting.clear(); nextReq = 1
        return failed
    }

    private fun drain(now: Long): List<PhoneMsg> {
        val out = ArrayList<PhoneMsg>()
        while (inFlight.size < maxInFlight) {
            val (m, tag) = waiting.removeFirstOrNull() ?: break
            val req = allocate()
            val msg = m.toBuilder().setReq(req).build()
            inFlight[req] = Entry(msg, tag, now)
            out += msg
        }
        return out
    }
}

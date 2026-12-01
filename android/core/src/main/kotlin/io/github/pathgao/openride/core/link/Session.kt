package io.github.pathgao.openride.core.link

/**
 * PROTOCOL §10.2 手机侧会话状态机，写成纯函数 [step]。表里的「—」（不可达）返回原状态加 [Action.Unreachable]。
 * 退避（§10.2、ANDROID 4.3）：断开后按 1、2、4 … 30 s 重连，被 BUSY 断开直接 30 s，进 READY 归零。
 * 重连请求本身失败（没到连接成功就报错，如安卓的 status 133）是 DISCONNECTED 里的 [Event.CONNECT_FAILED]，按同一退避再挂。
 */
data class Session(
    val state: State = State.DISCONNECTED,
    val helloTries: Int = 0,
    val backoffMs: Long = 0,
) {
    enum class State { DISCONNECTED, SECURING, SUBSCRIBING, HELLO_SENT, READY, OTA_ONLY, NEED_PAIRING }

    enum class Event {
        CONNECTED, SECURED, SECURE_FAILED, SUBSCRIBED,
        HELLO_OK, HELLO_INCOMPATIBLE, HELLO_BUSY, HELLO_TIMEOUT, DISCONNECTED,
        /** 连接请求失败，链路没建立过 */
        CONNECT_FAILED,
        /** 用户在 NEED_PAIRING 下点「重新配对」 */
        USER_REPAIR,
    }

    sealed interface Action {
        /** 发 Hello 并开始 3 s 计时 */
        data object SendHello : Action
        data object Disconnect : Action
        data class Reconnect(val delayMs: Long) : Action
        data class Tell(val notice: Notice) : Action
        data class Unreachable(val state: State, val event: Event) : Action
    }

    enum class Notice { NEED_PAIRING, DEVICE_BUSY, INCOMPATIBLE }

    companion object {
        const val HELLO_TIMEOUT_MS = 3_000L
        const val HELLO_MAX_TRIES = 3
        const val BACKOFF_MAX_MS = 30_000L

        fun step(s: Session, e: Event): Pair<Session, List<Action>> {
            fun to(st: State, vararg a: Action) = s.copy(state = st) to a.toList()
            fun lost(busy: Boolean = false, vararg extra: Action): Pair<Session, List<Action>> {
                val delay = if (busy) BACKOFF_MAX_MS else if (s.backoffMs == 0L) 1_000L else minOf(s.backoffMs * 2, BACKOFF_MAX_MS)
                return Session(State.DISCONNECTED, 0, delay) to (extra.toList() + Action.Reconnect(delay))
            }
            val unreachable = s to listOf<Action>(Action.Unreachable(s.state, e))
            return when (s.state) {
                State.DISCONNECTED -> when (e) {
                    Event.CONNECTED -> to(State.SECURING)
                    Event.CONNECT_FAILED -> lost()
                    Event.DISCONNECTED, Event.USER_REPAIR -> s to emptyList()
                    else -> unreachable
                }
                State.SECURING -> when (e) {
                    Event.SECURED -> to(State.SUBSCRIBING)
                    Event.SECURE_FAILED -> to(State.NEED_PAIRING, Action.Disconnect, Action.Tell(Notice.NEED_PAIRING))
                    Event.DISCONNECTED -> lost()
                    Event.USER_REPAIR -> s to emptyList()
                    else -> unreachable
                }
                State.SUBSCRIBING -> when (e) {
                    Event.SUBSCRIBED -> s.copy(state = State.HELLO_SENT, helloTries = 1) to listOf(Action.SendHello)
                    Event.DISCONNECTED -> lost()
                    Event.USER_REPAIR -> s to emptyList()
                    else -> unreachable
                }
                State.HELLO_SENT -> when (e) {
                    Event.HELLO_OK -> Session(State.READY) to emptyList()
                    Event.HELLO_INCOMPATIBLE -> Session(State.OTA_ONLY) to listOf(Action.Tell(Notice.INCOMPATIBLE))
                    Event.HELLO_BUSY -> lost(busy = true, Action.Disconnect, Action.Tell(Notice.DEVICE_BUSY))
                    Event.HELLO_TIMEOUT ->
                        if (s.helloTries < HELLO_MAX_TRIES) s.copy(helloTries = s.helloTries + 1) to listOf(Action.SendHello)
                        else lost(false, Action.Disconnect)
                    Event.DISCONNECTED -> lost()
                    Event.USER_REPAIR -> s to emptyList()
                    else -> unreachable
                }
                State.READY, State.OTA_ONLY -> when (e) {
                    Event.DISCONNECTED -> lost()
                    Event.USER_REPAIR -> s to emptyList()
                    else -> unreachable
                }
                State.NEED_PAIRING -> when (e) {
                    // 「不自动连接」：系统替我们连上了也断掉，等用户点重新配对
                    Event.CONNECTED -> s to listOf(Action.Disconnect)
                    Event.DISCONNECTED, Event.CONNECT_FAILED -> s to emptyList()
                    Event.USER_REPAIR -> Session(State.DISCONNECTED) to listOf(Action.Reconnect(0))
                    else -> unreachable
                }
            }
        }
    }
}

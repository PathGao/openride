package io.github.pathgao.openride.core.link

import io.github.pathgao.openride.core.link.Session.Action
import io.github.pathgao.openride.core.link.Session.Event
import io.github.pathgao.openride.core.link.Session.Notice
import io.github.pathgao.openride.core.link.Session.State
import kotlin.test.Test
import kotlin.test.assertEquals

/** PROTOCOL §10.2 每格一条，最后一列是 ANDROID 4.3 的「连接请求失败」。「—」格断言返回 Unreachable 且状态不变。 */
class SessionTest {
    private val ev = listOf(Event.CONNECTED, Event.SECURED, Event.SECURE_FAILED, Event.SUBSCRIBED, Event.HELLO_OK,
        Event.HELLO_INCOMPATIBLE, Event.HELLO_BUSY, Event.HELLO_TIMEOUT, Event.DISCONNECTED, Event.CONNECT_FAILED)
    private val U = null  // 不可达
    private val lost = State.DISCONNECTED to listOf<Action>(Action.Reconnect(1_000))
    private fun stay(s: State) = s to emptyList<Action>()

    private val table: Map<State, List<Pair<State, List<Action>>?>> = mapOf(
        State.DISCONNECTED to listOf(stay(State.SECURING), U, U, U, U, U, U, U, stay(State.DISCONNECTED), lost),
        State.SECURING to listOf(U, stay(State.SUBSCRIBING),
            State.NEED_PAIRING to listOf(Action.Disconnect, Action.Tell(Notice.NEED_PAIRING)), U, U, U, U, U, lost, U),
        State.SUBSCRIBING to listOf(U, U, U, State.HELLO_SENT to listOf(Action.SendHello), U, U, U, U, lost, U),
        State.HELLO_SENT to listOf(U, U, U, U, stay(State.READY),
            State.OTA_ONLY to listOf(Action.Tell(Notice.INCOMPATIBLE)),
            State.DISCONNECTED to listOf(Action.Disconnect, Action.Tell(Notice.DEVICE_BUSY), Action.Reconnect(30_000)),
            State.HELLO_SENT to listOf(Action.SendHello), lost, U),
        State.READY to listOf(U, U, U, U, U, U, U, U, lost, U),
        State.OTA_ONLY to listOf(U, U, U, U, U, U, U, U, lost, U),
        State.NEED_PAIRING to listOf(State.NEED_PAIRING to listOf(Action.Disconnect), U, U, U, U, U, U, U, stay(State.NEED_PAIRING), stay(State.NEED_PAIRING)),
    )

    @Test fun everyCell() {
        assertEquals(State.entries.toSet(), table.keys)
        for ((state, row) in table) {
            assertEquals(ev.size, row.size, "$state")
            for ((i, want) in row.withIndex()) {
                val s = Session(state, helloTries = if (state == State.HELLO_SENT) 1 else 0)
                val (next, actions) = Session.step(s, ev[i])
                if (want == null) {
                    assertEquals(s, next, "$state × ${ev[i]}")
                    assertEquals(listOf<Action>(Action.Unreachable(state, ev[i])), actions, "$state × ${ev[i]}")
                } else {
                    assertEquals(want, next.state to actions, "$state × ${ev[i]}")
                }
            }
        }
    }

    @Test fun helloIsSentThreeTimesThenDisconnects() {
        var s = Session.step(Session(State.SUBSCRIBING), Event.SUBSCRIBED).first
        val sent = mutableListOf<List<Action>>()
        repeat(3) { val (n, a) = Session.step(s, Event.HELLO_TIMEOUT); s = n; sent += a }
        assertEquals(listOf(listOf<Action>(Action.SendHello), listOf(Action.SendHello), listOf(Action.Disconnect, Action.Reconnect(1_000))), sent)
        assertEquals(State.DISCONNECTED, s.state)
    }

    @Test fun backoffDoublesToThirtySecondsAndResetsOnReady() {
        var s = Session(State.READY)
        val delays = (1..7).map {
            s = Session.step(s.copy(state = State.SECURING), Event.DISCONNECTED).first
            s.backoffMs
        }
        assertEquals(listOf(1_000L, 2_000, 4_000, 8_000, 16_000, 30_000, 30_000), delays)
        s = Session.step(s.copy(state = State.HELLO_SENT), Event.HELLO_OK).first
        assertEquals(0L, s.backoffMs)
    }

    @Test fun failedConnectAttemptsBackOff() {
        var s = Session()
        val delays = (1..3).map { Session.step(s, Event.CONNECT_FAILED).also { s = it.first }.second }
        assertEquals(listOf(listOf<Action>(Action.Reconnect(1_000)), listOf(Action.Reconnect(2_000)), listOf(Action.Reconnect(4_000))), delays)
    }

    @Test fun repairOnlyLeavesNeedPairing() {
        assertEquals(State.DISCONNECTED to listOf<Action>(Action.Reconnect(0)),
            Session.step(Session(State.NEED_PAIRING), Event.USER_REPAIR).let { it.first.state to it.second })
        for (st in State.entries - State.NEED_PAIRING) {
            assertEquals(st to emptyList(), Session.step(Session(st), Event.USER_REPAIR).let { it.first.state to it.second })
        }
    }
}

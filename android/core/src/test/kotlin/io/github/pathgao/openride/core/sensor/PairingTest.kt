package io.github.pathgao.openride.core.sensor

import io.github.pathgao.openride.core.sensor.Pairing.Event
import io.github.pathgao.openride.core.sensor.Pairing.State
import io.github.pathgao.openride.core.state.Step
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs

/** docs/design/app.md F4 */
class PairingTest {
    private fun go(p: Pairing, vararg es: Event): Pairing = es.fold(p) { s, e ->
        val r = s.on(e); assertIs<Step.Ok<Pairing>>(r, "$e 在 ${s.state} 下被拒绝：$r"); r.next
    }

    private fun sample(s: State): Pairing {
        val idle = go(Pairing(), Event.LinkUp)
        val pairing = go(idle, Event.StartScan, Event.Pair("hr"))
        return when (s) {
            State.UNAVAILABLE -> Pairing()
            State.IDLE -> idle
            State.SCANNING -> go(idle, Event.StartScan)
            State.PAIRING -> pairing
            State.PAIRED -> go(pairing, Event.PairResult(pairing.request, true))
            State.FAILED -> go(pairing, Event.PairResult(pairing.request, false))
        }.also { assertEquals(s, it.state) }
    }

    private fun events(p: Pairing) = linkedMapOf(
        "LinkUp" to Event.LinkUp, "LinkDown" to Event.LinkDown, "StartScan" to Event.StartScan, "StopScan" to Event.StopScan,
        "Pair" to Event.Pair("power"), "PairResult" to Event.PairResult(p.request, true), "Dismiss" to Event.Dismiss,
    )

    private val accepted = mapOf(
        State.UNAVAILABLE to setOf("LinkDown", "LinkUp"),
        State.IDLE to setOf("LinkDown", "StartScan", "Pair"),
        State.SCANNING to setOf("LinkDown", "StopScan", "Pair"),
        State.PAIRING to setOf("LinkDown", "StopScan", "PairResult"),
        State.PAIRED to setOf("LinkDown", "StartScan", "Pair", "Dismiss"),
        State.FAILED to setOf("LinkDown", "StartScan", "Pair", "Dismiss"),
    )

    @Test fun everyCell() {
        assertEquals(State.entries.toSet(), accepted.keys)
        for (s in State.entries) {
            val p = sample(s)
            for ((name, e) in events(p)) {
                val r = p.on(e)
                if (name in accepted.getValue(s)) assertIs<Step.Ok<Pairing>>(r, "$s × $name")
                else assertIs<Step.Rejected>(r, "$s × $name 应该被拒绝")
            }
        }
    }

    @Test fun onlyOneSensorPairsAtATime() {
        val p = sample(State.PAIRING)
        assertIs<Step.Rejected>(p.on(Event.Pair("power")))
        assertEquals("hr", p.target)
    }

    @Test fun resultAfterStopIsDropped() {
        val pairing = sample(State.PAIRING)
        val stopped = go(pairing, Event.StopScan)
        assertIs<Step.Rejected>(stopped.on(Event.PairResult(pairing.request, true)))
        assertEquals(State.IDLE, stopped.state)
    }

    @Test fun resultAfterDisconnectAndReconnectIsDropped() {
        val pairing = sample(State.PAIRING)
        val back = go(pairing, Event.LinkDown, Event.LinkUp)
        assertEquals(State.IDLE, back.state, "重连后不自动继续搜索")
        assertIs<Step.Rejected>(back.on(Event.PairResult(pairing.request, true)))
    }

    @Test fun resultForAnEarlierAttemptIsDropped() {
        val first = sample(State.FAILED)
        val retry = go(first, Event.Pair("hr"))
        assertIs<Step.Rejected>(retry.on(Event.PairResult(first.request, true)))
        assertEquals(State.PAIRED, go(retry, Event.PairResult(retry.request, true)).state)
    }

    @Test fun dismissReturnsToWhereTheUserWas() {
        assertEquals(State.SCANNING, go(sample(State.PAIRED), Event.Dismiss).state, "从搜索里配的，配完继续搜索")
        val fromIdle = go(sample(State.IDLE), Event.Pair("hr"))
        assertEquals(State.IDLE, go(fromIdle, Event.PairResult(fromIdle.request, false), Event.Dismiss).state)
    }
}

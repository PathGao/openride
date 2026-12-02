package io.github.pathgao.openride.core.nav

import io.github.pathgao.openride.core.nav.RoutePlan.Event
import io.github.pathgao.openride.core.nav.RoutePlan.Failure
import io.github.pathgao.openride.core.nav.RoutePlan.Provider
import io.github.pathgao.openride.core.nav.RoutePlan.State
import io.github.pathgao.openride.core.nav.RoutePlan.Stop
import io.github.pathgao.openride.core.state.Step
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs

/** docs/design/app.md F2：状态 × 事件逐格，接受的列出来，其余必须拒绝且状态不变；再测异步结果的交错 */
class RoutePlanTest {
    private val lake = Stop("西丽湖", 22.6, 113.9)
    private val bay = Stop("深圳湾", 22.5, 113.95)
    private val park = Stop("南山公园", 22.52, 113.92)
    private val route = RoutePlan.Route(32_400, 410, 5_880, listOf(0f to 0f, 1f to 1f))

    private fun go(p: RoutePlan, vararg es: Event): RoutePlan = es.fold(p) { s, e ->
        val r = s.on(e); assertIs<Step.Ok<RoutePlan>>(r, "$e 在 ${s.state} 下被拒绝：$r"); r.next
    }
    private fun routed(p: RoutePlan) = Event.Routed(p.request, route)

    private fun sample(s: State): RoutePlan {
        val routing = go(RoutePlan(), Event.SetDestination(lake))
        val ready = go(routing, routed(routing))
        val nav = go(ready, Event.Start)
        val rerouting = go(nav, Event.OffRoute)
        return when (s) {
            State.EMPTY -> RoutePlan()
            State.ROUTING -> routing
            State.READY -> ready
            State.FAILED -> go(routing, Event.RouteFailed(routing.request, Failure.NO_NETWORK))
            State.STALE -> go(ready, Event.OriginMoved)
            State.NAVIGATING -> nav
            State.REROUTING -> rerouting
            State.REROUTE_FAILED -> go(rerouting, Event.RouteFailed(rerouting.request, Failure.NO_NETWORK))
        }.also { assertEquals(s, it.state) }
    }

    private fun events(p: RoutePlan): Map<String, Event> = linkedMapOf(
        "SetDestination" to Event.SetDestination(bay), "AddWaypoint" to Event.AddWaypoint(park), "RemoveWaypoint" to Event.RemoveWaypoint(1),
        "SetProvider" to Event.SetProvider(Provider.OSM), "Retry" to Event.Retry, "Cancel" to Event.Cancel,
        "Routed" to Event.Routed(p.request, route), "RouteFailed" to Event.RouteFailed(p.request, Failure.NO_ROUTE),
        "Start" to Event.Start, "End" to Event.End, "OffRoute" to Event.OffRoute, "OriginMoved" to Event.OriginMoved,
    )

    private val accepted = mapOf(
        State.EMPTY to setOf("SetDestination", "SetProvider"),
        State.ROUTING to setOf("SetDestination", "AddWaypoint", "SetProvider", "Cancel", "Routed", "RouteFailed"),
        State.READY to setOf("SetDestination", "AddWaypoint", "SetProvider", "Start", "OriginMoved"),
        State.FAILED to setOf("SetDestination", "AddWaypoint", "SetProvider", "Retry"),
        State.STALE to setOf("SetDestination", "AddWaypoint", "SetProvider", "Retry"),
        State.NAVIGATING to setOf("End", "OffRoute"),
        State.REROUTING to setOf("Routed", "RouteFailed", "End"),
        State.REROUTE_FAILED to setOf("Retry", "End", "OffRoute"),
    )

    @Test fun everyCell() {
        assertEquals(State.entries.toSet(), accepted.keys)
        for (s in State.entries) {
            val p = sample(s)
            for ((name, e) in events(p)) {
                val r = p.on(e)
                if (name in accepted.getValue(s)) assertIs<Step.Ok<RoutePlan>>(r, "$s × $name")
                else assertIs<Step.Rejected>(r, "$s × $name 应该被拒绝")
            }
        }
    }

    @Test fun navigationLocksTheStops() {
        val nav = sample(State.NAVIGATING)
        assertIs<Step.Rejected>(nav.on(Event.SetDestination(bay)))
        assertIs<Step.Rejected>(nav.on(Event.SetProvider(Provider.OSM)))
        assertIs<Step.Rejected>(sample(State.STALE).on(Event.Start), "过期的路线不能直接开始导航")
    }

    @Test fun oldResultArrivingAfterNewDestinationIsDropped() {
        val first = go(RoutePlan(), Event.SetDestination(lake))
        val second = go(first, Event.SetDestination(bay))
        assertIs<Step.Rejected>(second.on(Event.Routed(first.request, route)))
        assertIs<Step.Rejected>(second.on(Event.RouteFailed(first.request, Failure.NO_ROUTE)))
        val done = go(second, routed(second))
        assertEquals(State.READY, done.state)
        assertEquals(listOf(Stop.ME, bay), done.stops)
    }

    @Test fun switchingProviderWhileRoutingDropsTheOldAnswer() {
        val amap = go(RoutePlan(), Event.SetDestination(lake))
        val osm = go(amap, Event.SetProvider(Provider.OSM))
        assertEquals(Provider.OSM, osm.pending?.provider)
        assertIs<Step.Rejected>(osm.on(Event.Routed(amap.request, route)))
        assertEquals(State.FAILED, go(osm, Event.RouteFailed(osm.request, Failure.NO_OFFLINE_MAP)).state)
    }

    @Test fun cancelledRoutingIgnoresTheLateResult() {
        val routing = go(RoutePlan(), Event.SetDestination(lake))
        val cancelled = go(routing, Event.Cancel)
        assertEquals(State.EMPTY, cancelled.state)
        assertIs<Step.Rejected>(cancelled.on(Event.Routed(routing.request, route)))
        val replanned = go(sample(State.READY), Event.AddWaypoint(park), Event.Cancel)
        assertEquals(State.STALE, replanned.state, "有旧路线时取消，旧路线留着但标过期")
    }

    @Test fun endingNavigationDropsTheRerouteThatArrivesLate() {
        val rerouting = sample(State.REROUTING)
        val ended = go(rerouting, Event.End)
        assertEquals(State.STALE, ended.state)
        assertIs<Step.Rejected>(ended.on(Event.Routed(rerouting.request, route)))
    }

    @Test fun rerouteResultReturnsToNavigation() {
        val rerouting = sample(State.REROUTING)
        assertEquals(State.NAVIGATING, go(rerouting, routed(rerouting)).state)
        val failed = sample(State.REROUTE_FAILED)
        val again = go(failed, Event.Retry)
        assertEquals(State.REROUTING, again.state)
        assertIs<Step.Rejected>(again.on(Event.Routed(failed.request, route)), "上一次重算的结果过期")
    }

    @Test fun waypointsKeepTheDestinationLast() {
        val p = go(sample(State.READY), Event.AddWaypoint(park))
        assertEquals(listOf(Stop.ME, park, lake), p.stops)
        assertEquals(listOf(Stop.ME, lake), go(p, Event.RemoveWaypoint(1)).stops)
        assertIs<Step.Rejected>(p.on(Event.RemoveWaypoint(0)), "起点不是途经点")
        assertIs<Step.Rejected>(p.on(Event.RemoveWaypoint(2)), "终点不是途经点")
    }
}

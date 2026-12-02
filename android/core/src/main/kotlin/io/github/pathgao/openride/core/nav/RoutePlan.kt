package io.github.pathgao.openride.core.nav

import io.github.pathgao.openride.core.state.Step

/**
 * 路线规划与导航的界面状态（docs/design/app.md F2）。一个枚举表达阶段，不用几个布尔拼。
 *
 * 算路是异步的：每次发起算路，[request] 加一，算路器回结果时带上发起时的代号，对不上的结果拒绝（L3）。
 * 所以「改了终点后旧结果才回来」「结束导航后重算结果才回来」都不会改状态。
 */
data class RoutePlan(
    val state: State = State.EMPTY,
    val provider: Provider = Provider.AMAP,
    /** 起点在前，终点在后，中间是途经点。少于 2 个表示还没有终点 */
    val stops: List<Stop> = listOf(Stop.ME),
    val route: Route? = null,
    val failure: Failure? = null,
    /** 最近一次算路的代号。只在 ROUTING、REROUTING 时有在途请求 */
    val request: Long = 0,
) {
    enum class State { EMPTY, ROUTING, READY, FAILED, STALE, NAVIGATING, REROUTING, REROUTE_FAILED }
    enum class Provider { AMAP, OSM }
    enum class Failure { NO_NETWORK, NO_OFFLINE_MAP, TOO_FAR, NO_ROUTE }

    data class Stop(val name: String, val lat: Double, val lon: Double) {
        companion object { val ME = Stop("我的位置", 0.0, 0.0) }
    }

    data class Route(val distanceM: Int, val ascentM: Int, val durationS: Int, val points: List<Pair<Float, Float>>)

    /** 交给算路器的请求。结果回来时原样带回 [id] */
    data class Request(val id: Long, val provider: Provider, val stops: List<Stop>)

    sealed interface Event {
        data class SetDestination(val stop: Stop) : Event
        data class AddWaypoint(val stop: Stop) : Event
        data class RemoveWaypoint(val index: Int) : Event
        data class SetProvider(val provider: Provider) : Event
        data object Retry : Event
        data object Cancel : Event
        data class Routed(val request: Long, val route: Route) : Event
        data class RouteFailed(val request: Long, val failure: Failure) : Event
        data object Start : Event
        data object End : Event
        data object OffRoute : Event
        /** 手机离开算路时的起点太远（或路网数据更新），路线不再可信 */
        data object OriginMoved : Event
    }

    val hasDestination get() = stops.size >= 2
    val navigating get() = state in NAV

    /** 当前在途请求，没有时为 null。驱动层看到它变了就去算路 */
    val pending: Request? get() = if (state == State.ROUTING || state == State.REROUTING) Request(request, provider, stops) else null

    fun on(e: Event): Step<RoutePlan> = when (e) {
        is Event.SetDestination ->
            if (navigating) no("导航中不能改终点，先结束导航")
            else route(copy(stops = stops.dropLast(if (hasDestination) 1 else 0) + e.stop))
        is Event.AddWaypoint ->
            if (navigating) no("导航中不能改途经点")
            else if (!hasDestination) no("先选终点")
            else route(copy(stops = stops.dropLast(1) + e.stop + stops.last()))
        is Event.RemoveWaypoint ->
            if (navigating) no("导航中不能改途经点")
            else if (e.index <= 0 || e.index >= stops.size - 1) no("只能删途经点")
            else route(copy(stops = stops.filterIndexed { i, _ -> i != e.index }))
        is Event.SetProvider ->
            if (navigating) no("导航中不能切换地图")
            else if (e.provider == provider) no("已经是这个地图")
            else if (hasDestination) route(copy(provider = e.provider)) else Step.Ok(copy(provider = e.provider))
        Event.Retry -> when (state) {
            State.FAILED, State.STALE -> route(this)
            State.EMPTY -> if (hasDestination) route(this) else no("先选终点")
            State.REROUTE_FAILED -> Step.Ok(copy(state = State.REROUTING, request = request + 1, failure = null))
            else -> no("$state 下不能重试")
        }
        Event.Cancel ->
            if (state == State.ROUTING) Step.Ok(copy(state = if (route != null) State.STALE else State.EMPTY, request = request + 1))
            else no("没有在算路")
        is Event.Routed -> when {
            e.request != request -> no("过期的算路结果")
            state == State.ROUTING -> Step.Ok(copy(state = State.READY, route = e.route, failure = null))
            state == State.REROUTING -> Step.Ok(copy(state = State.NAVIGATING, route = e.route, failure = null))
            else -> no("$state 下没有在等算路结果")
        }
        is Event.RouteFailed -> when {
            e.request != request -> no("过期的算路结果")
            state == State.ROUTING -> Step.Ok(copy(state = State.FAILED, failure = e.failure))
            state == State.REROUTING -> Step.Ok(copy(state = State.REROUTE_FAILED, failure = e.failure))
            else -> no("$state 下没有在等算路结果")
        }
        Event.Start -> if (state == State.READY) Step.Ok(copy(state = State.NAVIGATING)) else no("没有可用的路线")
        Event.End -> if (navigating) Step.Ok(copy(state = State.STALE, request = request + 1, failure = null)) else no("没有在导航")
        Event.OffRoute -> when (state) {
            State.NAVIGATING, State.REROUTE_FAILED -> Step.Ok(copy(state = State.REROUTING, request = request + 1, failure = null))
            else -> no("$state 下不重算")
        }
        Event.OriginMoved -> if (state == State.READY) Step.Ok(copy(state = State.STALE)) else no("$state 下不需要标过期")
    }

    private fun route(p: RoutePlan) = Step.Ok(p.copy(state = State.ROUTING, request = request + 1, failure = null))
    private fun no(why: String) = Step.Rejected(why)

    private companion object {
        val NAV = setOf(State.NAVIGATING, State.REROUTING, State.REROUTE_FAILED)
    }
}

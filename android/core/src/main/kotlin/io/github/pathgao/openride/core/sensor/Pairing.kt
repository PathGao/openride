package io.github.pathgao.openride.core.sensor

import io.github.pathgao.openride.core.state.Step

/**
 * 传感器页的界面状态（docs/design/app.md F4）。传感器由码表连接，手机只遥控（PROTOCOL §13.7），
 * 这里管的是「手机这一侧现在在做什么」。同一时刻只配对一个。
 *
 * 配对结果是异步的（码表回 SensorList 或超时），带发起时的代号 [request]，停止搜索、断开码表后到的结果拒绝。
 */
data class Pairing(
    val state: State = State.UNAVAILABLE,
    /** 正在配对或刚配完的那个传感器 */
    val target: String? = null,
    val request: Long = 0,
    /** 配对前是否在搜索：配完回到搜索还是空闲 */
    val resumeScan: Boolean = false,
) {
    enum class State { UNAVAILABLE, IDLE, SCANNING, PAIRING, PAIRED, FAILED }

    sealed interface Event {
        data object LinkUp : Event
        data object LinkDown : Event
        data object StartScan : Event
        data object StopScan : Event
        data class Pair(val sensor: String) : Event
        data class PairResult(val request: Long, val ok: Boolean) : Event
        /** 已配对、配对失败的提示看过了 */
        data object Dismiss : Event
    }

    fun on(e: Event): Step<Pairing> = when (e) {
        Event.LinkDown -> Step.Ok(Pairing(State.UNAVAILABLE, request = request + 1))
        Event.LinkUp -> if (state == State.UNAVAILABLE) Step.Ok(copy(state = State.IDLE)) else no("码表已经连着")
        Event.StartScan -> when (state) {
            State.IDLE, State.PAIRED, State.FAILED -> Step.Ok(copy(state = State.SCANNING, target = null))
            State.UNAVAILABLE -> no("码表没连上")
            State.SCANNING -> no("已经在搜索")
            State.PAIRING -> no("正在配对，等它结束")
        }
        Event.StopScan -> when (state) {
            State.SCANNING -> Step.Ok(copy(state = State.IDLE))
            State.PAIRING -> Step.Ok(copy(state = State.IDLE, target = null, request = request + 1, resumeScan = false))
            else -> no("没有在搜索")
        }
        is Event.Pair -> when (state) {
            State.IDLE, State.SCANNING, State.FAILED, State.PAIRED ->
                Step.Ok(Pairing(State.PAIRING, e.sensor, request + 1, resumeScan = state == State.SCANNING || (resumeScan && state != State.IDLE)))
            State.PAIRING -> no("一次只配对一个")
            State.UNAVAILABLE -> no("码表没连上")
        }
        is Event.PairResult ->
            if (state != State.PAIRING || e.request != request) no("过期的配对结果")
            else Step.Ok(copy(state = if (e.ok) State.PAIRED else State.FAILED))
        Event.Dismiss -> when (state) {
            State.PAIRED, State.FAILED -> Step.Ok(copy(state = if (resumeScan) State.SCANNING else State.IDLE, target = null))
            else -> no("没有要关掉的提示")
        }
    }

    private fun no(why: String) = Step.Rejected(why)
}

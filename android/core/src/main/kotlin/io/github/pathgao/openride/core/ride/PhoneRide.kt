package io.github.pathgao.openride.core.ride

import io.github.pathgao.openride.core.state.Step

/**
 * 手机码表模式的记录状态（docs/design/app.md F9，ANDROID 第 19 节）：没有码表时临时用手机记录骑行。
 *
 * 阶段只有 [state] 一个枚举。定位信号、断开的传感器、低电量、码表出现是和阶段正交的条件，单独记，
 * 每个都有明确的进入和退出事件。保存是异步的，带 [saveJob]；被系统杀掉后由前台服务从日志恢复（[Event.Restored]）。
 * 结束即保存，和码表一样没有「丢弃」（DESIGN「记录与数据」）。[saveJob] 跨骑行只增不减，上一次的保存结果不会落到下一次上。
 */
data class PhoneRide(
    val state: State = State.IDLE,
    val gps: Gps = Gps.NONE,
    /** 断开的传感器名字。连上后移出 */
    val lostSensors: Set<String> = emptySet(),
    val batteryLow: Boolean = false,
    val powerSave: Boolean = false,
    /** 这次骑行是从被杀后的日志里恢复的，界面提示一次 */
    val recovered: Boolean = false,
    val devicePrompt: DevicePrompt = DevicePrompt.NONE,
    val saveJob: Long = 0,
) {
    enum class State { IDLE, ACQUIRING, RECORDING, PAUSED, SAVING, SAVED, SAVE_FAILED }
    enum class Gps { NONE, WEAK, OK }
    /** 码表连上时：提示切回码表；用户点「不再提示」后这次骑行里不再出现 */
    enum class DevicePrompt { NONE, OFFER, DISMISSED }

    sealed interface Event {
        /** 有定位权限才发；没有权限时界面停在 IDLE 并说明 */
        data object Start : Event
        /** 不等定位直接开始（室内、隧道口） */
        data object StartWithoutFix : Event
        data class Gnss(val gps: Gps) : Event
        data object Pause : Event
        data object Resume : Event
        data object Stop : Event
        data class Saved(val job: Long) : Event
        data class SaveFailed(val job: Long) : Event
        data object RetrySave : Event
        /** 看完摘要回到空闲 */
        data object Done : Event
        data class SensorLost(val name: String) : Event
        data class SensorBack(val name: String) : Event
        data class Battery(val percent: Int) : Event
        data class PowerSave(val on: Boolean) : Event
        /** 进程被杀后，前台服务重启读到日志里一次没结束的骑行 */
        data class Restored(val paused: Boolean) : Event
        data object DeviceAvailable : Event
        data object DeviceGone : Event
        data object DismissDevicePrompt : Event
        data object DismissRecovered : Event
    }

    val active get() = state in setOf(State.ACQUIRING, State.RECORDING, State.PAUSED)

    fun on(e: Event): Step<PhoneRide> = when (e) {
        Event.Start -> if (state == State.IDLE) Step.Ok(PhoneRide(State.ACQUIRING, powerSave = powerSave, saveJob = saveJob)) else no("已经在骑行")
        Event.StartWithoutFix -> when (state) {
            State.IDLE -> Step.Ok(PhoneRide(State.RECORDING, powerSave = powerSave, saveJob = saveJob))
            State.ACQUIRING -> Step.Ok(copy(state = State.RECORDING))
            else -> no("已经在记录")
        }
        is Event.Gnss -> when {
            !active -> no("没在骑行，不管定位")
            state == State.ACQUIRING && e.gps != Gps.NONE -> Step.Ok(copy(state = State.RECORDING, gps = e.gps))
            else -> Step.Ok(copy(gps = e.gps))
        }
        Event.Pause -> if (state == State.RECORDING) Step.Ok(copy(state = State.PAUSED)) else no("没在记录")
        Event.Resume -> if (state == State.PAUSED) Step.Ok(copy(state = State.RECORDING)) else no("没有暂停")
        Event.Stop -> when (state) {
            State.ACQUIRING -> Step.Ok(PhoneRide(powerSave = powerSave, saveJob = saveJob))  // 还没记录任何东西，不保存
            State.RECORDING, State.PAUSED -> Step.Ok(copy(state = State.SAVING, saveJob = saveJob + 1, devicePrompt = DevicePrompt.NONE))
            else -> no("没在骑行")
        }
        is Event.Saved -> if (state == State.SAVING && e.job == saveJob) Step.Ok(copy(state = State.SAVED)) else no("过期的保存结果")
        is Event.SaveFailed -> if (state == State.SAVING && e.job == saveJob) Step.Ok(copy(state = State.SAVE_FAILED)) else no("过期的保存结果")
        Event.RetrySave -> if (state == State.SAVE_FAILED) Step.Ok(copy(state = State.SAVING, saveJob = saveJob + 1)) else no("没有保存失败")
        Event.Done -> if (state == State.SAVED) Step.Ok(PhoneRide(powerSave = powerSave, saveJob = saveJob)) else no("还没保存好")
        is Event.SensorLost -> if (active) Step.Ok(copy(lostSensors = lostSensors + e.name)) else no("没在骑行")
        is Event.SensorBack -> if (e.name in lostSensors) Step.Ok(copy(lostSensors = lostSensors - e.name)) else no("这个传感器没有断开")
        is Event.Battery -> Step.Ok(copy(batteryLow = e.percent <= LOW_BATTERY))
        is Event.PowerSave -> Step.Ok(copy(powerSave = e.on))
        is Event.Restored -> if (state == State.IDLE) Step.Ok(copy(state = if (e.paused) State.PAUSED else State.RECORDING, recovered = true, gps = Gps.NONE)) else no("已经有一次骑行")
        Event.DeviceAvailable -> when {
            !active -> no("没在骑行，不用提示")
            devicePrompt == DevicePrompt.DISMISSED -> no("这次骑行里不再提示")
            else -> Step.Ok(copy(devicePrompt = DevicePrompt.OFFER))
        }
        Event.DeviceGone -> if (devicePrompt == DevicePrompt.OFFER) Step.Ok(copy(devicePrompt = DevicePrompt.NONE)) else no("没有在提示")
        Event.DismissDevicePrompt -> if (devicePrompt == DevicePrompt.OFFER) Step.Ok(copy(devicePrompt = DevicePrompt.DISMISSED)) else no("没有在提示")
        Event.DismissRecovered -> if (recovered) Step.Ok(copy(recovered = false)) else no("没有恢复提示")
    }

    private fun no(why: String) = Step.Rejected(why)

    companion object {
        /** 低于这个电量提示并建议省电模式 */
        const val LOW_BATTERY = 20
    }
}

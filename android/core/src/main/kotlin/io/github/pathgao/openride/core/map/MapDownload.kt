package io.github.pathgao.openride.core.map

import io.github.pathgao.openride.core.state.Step

/**
 * 一个地区的离线地图从下载到装进码表的界面状态（docs/design/app.md F5，ANDROID 第 9 节）。
 *
 * 下载、核对、发送都是异步的。每次开始一段异步工作 [job] 加一，回调带着开始时的代号，
 * 对不上就拒绝：暂停后到的进度、取消后到的核对结果都不会把状态拉回去（L3）。
 */
data class MapDownload(
    val state: State = State.NOT_DOWNLOADED,
    val totalBytes: Long,
    val doneBytes: Long = 0,
    /** 手机上有一份核对过的文件 */
    val onPhone: Boolean = false,
    val failure: Failure? = null,
    val job: Long = 0,
) {
    enum class State { NOT_DOWNLOADED, WAITING_WIFI, DOWNLOADING, PAUSED, VERIFYING, ON_PHONE, SENDING, INSTALLING, ON_DEVICE, FAILED, OUTDATED }
    enum class Failure { NO_NETWORK, PHONE_FULL, CORRUPT, FIRMWARE_TOO_OLD, DEVICE_FULL, DEVICE_REJECTED }

    sealed interface Event {
        data class Download(val wifi: Boolean) : Event
        data object WifiAvailable : Event
        /** 用户确认用流量下载 */
        data object AllowCellular : Event
        data object Pause : Event
        data class Resume(val wifi: Boolean) : Event
        data object Cancel : Event
        data class Progress(val job: Long, val doneBytes: Long) : Event
        data class Downloaded(val job: Long) : Event
        data class Verified(val job: Long, val ok: Boolean) : Event
        data class Send(val deviceReady: Boolean) : Event
        data class Sent(val job: Long) : Event
        data class Installed(val job: Long, val ok: Boolean) : Event
        data class Failed(val job: Long, val failure: Failure) : Event
        data object Retry : Event
        data object DeleteFromPhone : Event
        data object DeleteFromDevice : Event
        data object NewVersion : Event
    }

    private val working get() = state in setOf(State.DOWNLOADING, State.VERIFYING, State.SENDING, State.INSTALLING)

    fun on(e: Event): Step<MapDownload> = when (e) {
        is Event.Download -> when (state) {
            State.NOT_DOWNLOADED, State.OUTDATED -> start(e.wifi, 0)
            else -> no("$state 下不能开始下载")
        }
        Event.WifiAvailable, Event.AllowCellular ->
            if (state == State.WAITING_WIFI) next(State.DOWNLOADING) else no("没有在等 Wi-Fi")
        Event.Pause -> if (state == State.DOWNLOADING) Step.Ok(copy(state = State.PAUSED)) else no("没有在下载")
        is Event.Resume -> if (state == State.PAUSED) start(e.wifi, doneBytes) else no("没有暂停")
        Event.Cancel -> when (state) {
            State.WAITING_WIFI, State.DOWNLOADING, State.PAUSED, State.VERIFYING ->
                Step.Ok(copy(state = State.NOT_DOWNLOADED, doneBytes = 0, job = job + 1))
            State.SENDING -> Step.Ok(copy(state = State.ON_PHONE, doneBytes = 0, job = job + 1))
            else -> no("$state 下没有可取消的")
        }
        is Event.Progress ->
            if (!current(e.job, State.DOWNLOADING, State.SENDING)) no("过期的进度")
            else Step.Ok(copy(doneBytes = e.doneBytes.coerceIn(0, totalBytes)))
        is Event.Downloaded -> if (!current(e.job, State.DOWNLOADING)) no("过期的下载结果") else next(State.VERIFYING)
        is Event.Verified -> when {
            !current(e.job, State.VERIFYING) -> no("过期的核对结果")
            e.ok -> Step.Ok(copy(state = State.ON_PHONE, onPhone = true, doneBytes = 0))
            else -> Step.Ok(copy(state = State.FAILED, onPhone = false, failure = Failure.CORRUPT))
        }
        is Event.Send -> when {
            state != State.ON_PHONE -> no("手机上还没有这份地图")
            !e.deviceReady -> no("码表没连上")
            else -> Step.Ok(copy(state = State.SENDING, doneBytes = 0, job = job + 1))
        }
        is Event.Sent -> if (!current(e.job, State.SENDING)) no("过期的发送结果") else next(State.INSTALLING)
        is Event.Installed -> when {
            !current(e.job, State.INSTALLING) -> no("过期的安装结果")
            e.ok -> Step.Ok(copy(state = State.ON_DEVICE, failure = null))
            else -> Step.Ok(copy(state = State.FAILED, failure = Failure.DEVICE_REJECTED))
        }
        is Event.Failed -> if (!working || e.job != job) no("过期的失败回报") else Step.Ok(copy(state = State.FAILED, failure = e.failure))
        Event.Retry -> when {
            state != State.FAILED -> no("没有失败")
            onPhone -> Step.Ok(copy(state = State.ON_PHONE, failure = null))
            else -> Step.Ok(copy(state = State.NOT_DOWNLOADED, failure = null, doneBytes = 0))
        }
        // 码表上装着时也能只删手机上的副本，码表上的不动；手机上没有副本时拒绝
        Event.DeleteFromPhone -> when {
            state == State.ON_PHONE -> Step.Ok(copy(state = State.NOT_DOWNLOADED, onPhone = false))
            state == State.ON_DEVICE && onPhone -> Step.Ok(copy(onPhone = false))
            else -> no("手机上没有可删的文件")
        }
        Event.DeleteFromDevice ->
            if (state == State.ON_DEVICE) Step.Ok(copy(state = if (onPhone) State.ON_PHONE else State.NOT_DOWNLOADED)) else no("码表上没有装")
        Event.NewVersion -> when (state) {
            State.ON_PHONE, State.ON_DEVICE -> Step.Ok(copy(state = State.OUTDATED))
            else -> no("$state 下不提示更新")
        }
    }

    private fun current(j: Long, vararg s: State) = j == job && state in s
    private fun next(s: State) = Step.Ok(copy(state = s, job = job + 1))
    private fun start(wifi: Boolean, from: Long) =
        if (wifi) Step.Ok(copy(state = State.DOWNLOADING, doneBytes = from, failure = null, job = job + 1))
        else Step.Ok(copy(state = State.WAITING_WIFI, doneBytes = from, failure = null))
    private fun no(why: String) = Step.Rejected(why)
}

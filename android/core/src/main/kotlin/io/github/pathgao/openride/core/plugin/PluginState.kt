package io.github.pathgao.openride.core.plugin

import io.github.pathgao.openride.core.state.Step

/**
 * 一个插件在 App 里的生命周期（docs/design/app.md F7，ROADMAP 第 12 项，ARCHITECTURE「可定制的层次」3、4）。
 *
 * 两种插件共用这一套：码表端 WASM 插件（如官方「骑行模型」）的安装、同步要经 BLE 传到码表；手机端插件
 * （第三方 App 经 AIDL，官方「AI 教练」内置）第一次绑定要用户允许。异步的安装、同步、卸载带 [job] 代号，
 * 对不上的回报拒绝：取消安装后到的「装好了」、卸载后到的「同步完成」都不会改状态。
 */
data class PluginState(
    val state: State,
    /** 内置的插件只能停用，不能卸载 */
    val removable: Boolean = true,
    /** 已经装上（用来决定失败后重试是重装还是重新同步） */
    val installed: Boolean = state != State.NOT_INSTALLED,
    val failure: Failure? = null,
    val job: Long = 0,
) {
    enum class State { NOT_INSTALLED, INSTALLING, PENDING_APPROVAL, BLOCKED, ENABLED, DISABLED, SYNCING, INCOMPATIBLE, FAILED, UNINSTALLING }
    enum class Failure { DEVICE_OFFLINE, TRANSFER_FAILED, DEVICE_FULL, REJECTED_BY_DEVICE }

    sealed interface Event {
        data object Install : Event
        data class Installed(val job: Long, val ok: Boolean) : Event
        data object Cancel : Event
        /** 第三方手机插件第一次绑定 */
        data object BindRequested : Event
        data object Approve : Event
        data object Deny : Event
        data object Enable : Event
        data object Disable : Event
        /** 设置改了，要推到码表（WASM 插件）或生效（手机插件） */
        data object Sync : Event
        data class Synced(val job: Long, val ok: Boolean) : Event
        /** 插件要的接口版本码表或 App 不支持（固件升级、插件升级都可能触发） */
        data object Incompatible : Event
        data class Failed(val job: Long, val failure: Failure) : Event
        data object Retry : Event
        data object Uninstall : Event
        data class Uninstalled(val job: Long) : Event
    }

    fun on(e: Event): Step<PluginState> = when (e) {
        Event.Install -> when (state) {
            State.NOT_INSTALLED, State.INCOMPATIBLE -> work(State.INSTALLING)
            else -> no("$state 下不能安装")
        }
        is Event.Installed -> when {
            state != State.INSTALLING || e.job != job -> no("过期的安装结果")
            e.ok -> Step.Ok(copy(state = State.ENABLED, installed = true, failure = null))
            else -> Step.Ok(copy(state = State.FAILED, failure = Failure.TRANSFER_FAILED))
        }
        Event.Cancel -> if (state == State.INSTALLING) Step.Ok(copy(state = if (installed) State.INCOMPATIBLE else State.NOT_INSTALLED, job = job + 1)) else no("没有在安装")
        Event.BindRequested -> if (state == State.NOT_INSTALLED) Step.Ok(copy(state = State.PENDING_APPROVAL, installed = true)) else no("已经接入过")
        Event.Approve -> when (state) {
            State.PENDING_APPROVAL, State.BLOCKED -> Step.Ok(copy(state = State.ENABLED))
            else -> no("不需要授权")
        }
        Event.Deny -> if (state == State.PENDING_APPROVAL) Step.Ok(copy(state = State.BLOCKED)) else no("不需要授权")
        Event.Enable -> if (state == State.DISABLED) Step.Ok(copy(state = State.ENABLED)) else no("$state 下不能启用")
        Event.Disable -> if (state == State.ENABLED) Step.Ok(copy(state = State.DISABLED)) else no("$state 下不能停用")
        Event.Sync -> if (state == State.ENABLED) work(State.SYNCING) else no("$state 下不同步")
        is Event.Synced -> when {
            state != State.SYNCING || e.job != job -> no("过期的同步结果")
            e.ok -> Step.Ok(copy(state = State.ENABLED, failure = null))
            else -> Step.Ok(copy(state = State.FAILED, failure = Failure.TRANSFER_FAILED))
        }
        Event.Incompatible -> when (state) {
            State.ENABLED, State.DISABLED, State.INSTALLING, State.SYNCING -> Step.Ok(copy(state = State.INCOMPATIBLE, job = job + 1))
            else -> no("$state 下不检查版本")
        }
        is Event.Failed -> when {
            e.job != job || state !in setOf(State.INSTALLING, State.SYNCING, State.UNINSTALLING) -> no("过期的失败回报")
            else -> Step.Ok(copy(state = State.FAILED, failure = e.failure))
        }
        Event.Retry -> when {
            state != State.FAILED -> no("没有失败")
            installed -> work(State.SYNCING)
            else -> work(State.INSTALLING)
        }
        Event.Uninstall -> when {
            !removable -> no("内置插件只能停用")
            state in setOf(State.ENABLED, State.DISABLED, State.INCOMPATIBLE, State.BLOCKED) || (state == State.FAILED && installed) -> work(State.UNINSTALLING)
            else -> no("$state 下不能卸载")
        }
        is Event.Uninstalled ->
            if (state != State.UNINSTALLING || e.job != job) no("过期的卸载结果")
            else Step.Ok(copy(state = State.NOT_INSTALLED, installed = false, failure = null))
    }

    private fun work(s: State) = Step.Ok(copy(state = s, failure = null, job = job + 1))
    private fun no(why: String) = Step.Rejected(why)
}

package io.github.pathgao.openride.core.layout

import io.github.pathgao.openride.core.state.Step

/**
 * 布局草稿和码表之间的应用（docs/design/app.md F10）。布局只有 App 一个写入者：在 App 里编辑，应用到码表，码表只读只显示。
 * 所以这里没有「两边都改了」的冲突，只有：草稿有没有应用、应用中、应用失败（草稿不丢，可重试）。
 *
 * - 没连码表时也能编辑；点「应用」进 [Phase.WAITING]，连上后自动应用当时的草稿。
 * - 应用中不能编辑（推出去的那一份是固定的），断开或失败回到可编辑，草稿还在。
 * - 应用是异步的，带 [job] 代号；断开后到的「应用完成」对不上代号，被拒绝（L3）。
 * - [onDevice] 是码表上现在的布局：上次应用成功的那份，或连上后从码表读来的（只作初始值和核对，不作编辑来源）。
 */
data class LayoutSync(
    val editor: LayoutEditor = LayoutEditor(Layout.DEFAULT),
    /** 码表上现在的布局，还没读到时为 null */
    val onDevice: Layout? = null,
    val phase: Phase = Phase.IDLE,
    val connected: Boolean = false,
    /** 应用中的那一份 */
    val pushing: Layout? = null,
    val failure: Failure? = null,
    val job: Long = 0,
    /** 这次应用已经因为 CONFLICT 自动重发过一次 */
    val resent: Boolean = false,
    /** 草稿还是没读到码表、也没编辑过时的占位（内置默认布局），读到码表上的布局就换成它 */
    val placeholder: Boolean = true,
) {
    enum class Phase { IDLE, WAITING, SENDING, FAILED }
    enum class Failure { DISCONNECTED, DEVICE_BUSY, REJECTED, TRANSFER_FAILED, MISMATCH,
        /** 重发后又遇到 CONFLICT：码表上的文件还在被 U 盘改 */
        FILE_CHANGED }

    sealed interface Event {
        data class Edit(val edit: LayoutEditor.Edit) : Event
        data object Undo : Event
        data object Redo : Event
        /** 用户点「应用到码表」（失败后的「重试」也是它） */
        data object Push : Event
        /** 取消「连上后应用」 */
        data object CancelWaiting : Event
        data object LinkUp : Event
        data object LinkDown : Event
        /** 连上后从码表读到的布局文件（GetLayoutInfo + 下载） */
        data class DeviceRead(val layout: Layout) : Event
        /** 应用结束：成功时码表推回的 LayoutInfo.sha256 和推出去的一致；失败带原因 */
        data class Sent(val job: Long, val failure: Failure? = null) : Event
        /**
         * PutLayout 回 CONFLICT：只在应用期间码表上的文件被 U 盘改过时出现（PROTOCOL §13.9）。
         * App 是唯一写入者，读新 revision 后重发自己的草稿，不提示用户；重发一次仍冲突才算失败，防止来回重发
         */
        data class Conflict(val job: Long) : Event
    }

    val draft get() = editor.current
    /** 草稿和码表上的不一样（还不知道码表上是什么时也算） */
    val unsent get() = onDevice != draft

    fun on(e: Event): Step<LayoutSync> = when (e) {
        is Event.Edit -> edit { it.apply(e.edit) }
        Event.Undo -> edit { it.undo() }
        Event.Redo -> edit { it.redo() }
        Event.Push -> when {
            phase == Phase.SENDING -> no("正在应用")
            !unsent -> no("码表上已经是这个布局")
            !connected -> Step.Ok(copy(phase = Phase.WAITING, failure = null))
            else -> send()
        }
        Event.CancelWaiting -> if (phase == Phase.WAITING) Step.Ok(copy(phase = Phase.IDLE)) else no("没有在等连接")
        Event.LinkUp -> when {
            connected -> no("已经连着")
            phase != Phase.WAITING -> Step.Ok(copy(connected = true))
            unsent -> copy(connected = true).send()
            else -> Step.Ok(copy(connected = true, phase = Phase.IDLE))   // 等连接期间改回了和码表一样
        }
        Event.LinkDown -> when {
            !connected -> no("已经断开")
            phase == Phase.SENDING -> Step.Ok(copy(connected = false, phase = Phase.FAILED, failure = Failure.DISCONNECTED, pushing = null, job = job + 1))
            else -> Step.Ok(copy(connected = false))
        }
        is Event.DeviceRead -> when {
            phase == Phase.SENDING -> no("应用中，读到的是旧的")
            // 草稿没改过（和码表上的一样，或还是没读到码表时的占位）就跟着码表；有没应用的修改就保留草稿，App 应用时覆盖码表
            !unsent || placeholder -> Step.Ok(copy(onDevice = e.layout, editor = LayoutEditor(e.layout), placeholder = false))
            else -> Step.Ok(copy(onDevice = e.layout, placeholder = false))
        }
        is Event.Sent -> when {
            phase != Phase.SENDING || e.job != job -> no("过期的应用结果")
            e.failure == null -> Step.Ok(copy(phase = Phase.IDLE, onDevice = pushing, pushing = null, failure = null))
            else -> Step.Ok(copy(phase = Phase.FAILED, failure = e.failure, pushing = null))
        }
        is Event.Conflict -> when {
            phase != Phase.SENDING || e.job != job -> no("过期的应用结果")
            resent -> Step.Ok(copy(phase = Phase.FAILED, failure = Failure.FILE_CHANGED, pushing = null))
            else -> Step.Ok(copy(job = job + 1, resent = true))
        }
    }

    private fun send() = Step.Ok(copy(phase = Phase.SENDING, pushing = draft, failure = null, job = job + 1, resent = false))

    /** 编辑只在没应用时可以。改了以后失败提示就过时了，回到 IDLE；在等连接的保持等待，连上推最新的草稿 */
    private fun edit(f: (LayoutEditor) -> Step<LayoutEditor>): Step<LayoutSync> {
        if (phase == Phase.SENDING) return no("正在应用，应用完再改")
        return when (val r = f(editor)) {
            is Step.Rejected -> r
            is Step.Ok -> Step.Ok(copy(editor = r.next, placeholder = false, phase = if (phase == Phase.FAILED) Phase.IDLE else phase, failure = if (phase == Phase.FAILED) null else failure))
        }
    }

    private fun no(why: String) = Step.Rejected(why)

    /**
     * 要跨进程留下的部分：草稿、码表上的布局、「点过应用、等连上自动应用」。撤销历史不留。
     * 应用中被杀掉算「等连上自动应用」（用户点过应用，还没确认成功）；失败的提示不留，草稿还在，会显示有修改未应用。
     */
    data class Saved(val draft: Layout, val onDevice: Layout?, val pending: Boolean)

    fun saved() = Saved(draft, onDevice, phase == Phase.WAITING || phase == Phase.SENDING)

    companion object {
        /** 进程重启后恢复：一律按未连接开始，链路连上时再走 LinkUp */
        fun restore(s: Saved) = LayoutSync(LayoutEditor(s.draft), s.onDevice, if (s.pending) Phase.WAITING else Phase.IDLE,
            placeholder = s.onDevice == null && s.draft == Layout.DEFAULT)  // 从没同步过、也没改过：连上后照用码表上的布局
    }
}

package io.github.pathgao.openride.core.layout

import io.github.pathgao.openride.core.layout.LayoutEditor.Edit
import io.github.pathgao.openride.core.layout.LayoutSync.Event
import io.github.pathgao.openride.core.layout.LayoutSync.Failure
import io.github.pathgao.openride.core.layout.LayoutSync.Phase
import io.github.pathgao.openride.core.state.Step
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** docs/design/app.md F10：App 是布局的唯一写入者，码表只读 */
class LayoutSyncTest {
    private fun LayoutSync.ok(e: Event): LayoutSync = on(e).let { assertIs<Step.Ok<LayoutSync>>(it, "$e 在 $phase 下被拒绝：$it"); it.next }
    private fun LayoutSync.rejected(e: Event) = assertIs<Step.Rejected>(on(e), "$e 在 $phase 下应被拒绝")

    private val onDevice = Layout(listOf(Layout.Page(2, listOf("speed", "hr"))))
    private val edit = Event.Edit(Edit.Replace(0, 0, "power"))

    /** 连着码表，草稿和码表上一样 */
    private val synced = LayoutSync().ok(Event.LinkUp).ok(Event.DeviceRead(onDevice))

    @Test fun deviceLayoutBecomesTheStartingDraft() {
        assertEquals(onDevice, synced.draft)
        assertFalse(synced.unsent)
        synced.rejected(Event.Push)
    }

    @Test fun pushSendsTheDraftAndSuccessUpdatesTheDeviceCopy() {
        val sending = synced.ok(edit).ok(Event.Push)
        assertEquals(Phase.SENDING, sending.phase)
        assertEquals(sending.draft, sending.pushing)
        val done = sending.ok(Event.Sent(sending.job))
        assertEquals(Phase.IDLE, done.phase)
        assertEquals(sending.draft, done.onDevice)
        assertFalse(done.unsent)
    }

    @Test fun offlineEditsWaitAndPushOnConnect() {
        val offline = synced.ok(Event.LinkDown).ok(edit)
        val waiting = offline.ok(Event.Push)
        assertEquals(Phase.WAITING, waiting.phase)
        // 等待中还能改，连上时推的是最新的草稿
        val more = waiting.ok(Event.Edit(Edit.Swap(0, 0, 1)))
        val sending = more.ok(Event.LinkUp)
        assertEquals(Phase.SENDING, sending.phase)
        assertEquals(more.draft, sending.pushing)
    }

    @Test fun cancelWaitingKeepsTheDraft() {
        val waiting = synced.ok(Event.LinkDown).ok(edit).ok(Event.Push)
        val idle = waiting.ok(Event.CancelWaiting)
        assertEquals(Phase.IDLE, idle.phase)
        assertEquals(waiting.draft, idle.draft)
        assertEquals(Phase.IDLE, idle.ok(Event.LinkUp).phase)
        synced.rejected(Event.CancelWaiting)
    }

    @Test fun waitingWithNothingLeftToSendGoesIdleOnConnect() {
        val waiting = synced.ok(Event.LinkDown).ok(edit).ok(Event.Push).ok(Event.Undo)
        assertEquals(Phase.IDLE, waiting.ok(Event.LinkUp).phase)
    }

    @Test fun noEditingWhileSending() {
        val sending = synced.ok(edit).ok(Event.Push)
        sending.rejected(Event.Edit(Edit.Swap(0, 0, 1)))
        sending.rejected(Event.Undo)
        sending.rejected(Event.Push)
    }

    @Test fun failureKeepsTheDraftAndRetryWorks() {
        val sending = synced.ok(edit).ok(Event.Push)
        val failed = sending.ok(Event.Sent(sending.job, Failure.DEVICE_BUSY))
        assertEquals(Phase.FAILED, failed.phase)
        assertEquals(sending.draft, failed.draft)
        assertTrue(failed.unsent)
        val retry = failed.ok(Event.Push)
        assertEquals(Phase.SENDING, retry.phase)
        assertTrue(retry.job > sending.job)
    }

    @Test fun editingAfterFailureClearsTheStaleFailure() {
        val sending = synced.ok(edit).ok(Event.Push)
        val edited = sending.ok(Event.Sent(sending.job, Failure.TRANSFER_FAILED)).ok(Event.Edit(Edit.Swap(0, 0, 1)))
        assertEquals(Phase.IDLE, edited.phase)
        assertNull(edited.failure)
    }

    @Test fun disconnectWhileSendingFailsAndTheLateResultIsDropped() {
        val sending = synced.ok(edit).ok(Event.Push)
        val dropped = sending.ok(Event.LinkDown)
        assertEquals(Phase.FAILED, dropped.phase)
        assertEquals(Failure.DISCONNECTED, dropped.failure)
        // 旧应用的「成功」后到：代号对不上，不能把码表副本改成没确认的那份
        dropped.rejected(Event.Sent(sending.job))
        val again = dropped.ok(Event.LinkUp).ok(Event.Push)
        again.rejected(Event.Sent(sending.job))
        assertEquals(Phase.IDLE, again.ok(Event.Sent(again.job)).phase)
    }

    @Test fun unsentDraftSurvivesReadingTheDevice() {
        // 离线先改了，后来连上读到码表上的：草稿不被覆盖，应用时 App 的为准
        val offlineDraft = LayoutSync().ok(edit)
        val read = offlineDraft.ok(Event.LinkUp).ok(Event.DeviceRead(onDevice))
        assertEquals(offlineDraft.draft, read.draft)
        assertEquals(onDevice, read.onDevice)
        assertTrue(read.unsent)
    }

    @Test fun deviceReadDuringSendIsIgnored() {
        val sending = synced.ok(edit).ok(Event.Push)
        sending.rejected(Event.DeviceRead(onDevice))
    }

    @Test fun linkEventsAreIdempotentGuards() {
        synced.rejected(Event.LinkUp)
        LayoutSync().rejected(Event.LinkDown)
    }

    @Test fun conflictResendsTheSameDraftOnceThenFails() {
        val sending = synced.ok(edit).ok(Event.Push)
        val resend = sending.ok(Event.Conflict(sending.job))
        assertEquals(Phase.SENDING, resend.phase)
        assertEquals(sending.pushing, resend.pushing)
        assertTrue(resend.job > sending.job)
        // 旧代号的结果作废
        resend.rejected(Event.Sent(sending.job))
        assertEquals(sending.pushing, resend.ok(Event.Sent(resend.job)).onDevice)
        val failed = resend.ok(Event.Conflict(resend.job))
        assertEquals(Phase.FAILED, failed.phase)
        assertEquals(Failure.FILE_CHANGED, failed.failure)
        assertEquals(sending.draft, failed.draft)
        // 用户再点应用，又有一次自动重发
        val again = failed.ok(Event.Push)
        assertEquals(Phase.SENDING, again.ok(Event.Conflict(again.job)).phase)
    }

    @Test fun untouchedDefaultRestoredAfterRestartStillAdoptsTheDeviceLayout() {
        val restored = LayoutSync.restore(LayoutSync.Saved(Layout.DEFAULT, null, false))
        assertEquals(onDevice, restored.ok(Event.LinkUp).ok(Event.DeviceRead(onDevice)).draft)
    }
}

package io.github.pathgao.openride.core.map

import io.github.pathgao.openride.core.map.MapDownload.Event
import io.github.pathgao.openride.core.map.MapDownload.Failure
import io.github.pathgao.openride.core.map.MapDownload.State
import io.github.pathgao.openride.core.state.Step
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs

/** docs/design/app.md F5 */
class MapDownloadTest {
    private val fresh = MapDownload(totalBytes = 177_000_000)

    private fun go(p: MapDownload, vararg es: (MapDownload) -> Event): MapDownload = es.fold(p) { s, f ->
        val e = f(s); val r = s.on(e); assertIs<Step.Ok<MapDownload>>(r, "$e 在 ${s.state} 下被拒绝：$r"); r.next
    }

    private fun sample(s: State): MapDownload {
        val downloading = go(fresh, { Event.Download(wifi = true) })
        val verifying = go(downloading, { Event.Downloaded(it.job) })
        val onPhone = go(verifying, { Event.Verified(it.job, true) })
        val sending = go(onPhone, { Event.Send(deviceReady = true) })
        val installing = go(sending, { Event.Sent(it.job) })
        return when (s) {
            State.NOT_DOWNLOADED -> fresh
            State.WAITING_WIFI -> go(fresh, { Event.Download(wifi = false) })
            State.DOWNLOADING -> downloading
            State.PAUSED -> go(downloading, { Event.Pause })
            State.VERIFYING -> verifying
            State.ON_PHONE -> onPhone
            State.SENDING -> sending
            State.INSTALLING -> installing
            State.ON_DEVICE -> go(installing, { Event.Installed(it.job, true) })
            State.FAILED -> go(downloading, { Event.Failed(it.job, Failure.NO_NETWORK) })
            State.OUTDATED -> go(onPhone, { Event.NewVersion })
        }.also { assertEquals(s, it.state) }
    }

    private fun events(p: MapDownload) = linkedMapOf(
        "Download" to Event.Download(true), "WifiAvailable" to Event.WifiAvailable, "AllowCellular" to Event.AllowCellular,
        "Pause" to Event.Pause, "Resume" to Event.Resume(true), "Cancel" to Event.Cancel,
        "Progress" to Event.Progress(p.job, 1_000), "Downloaded" to Event.Downloaded(p.job), "Verified" to Event.Verified(p.job, true),
        "Send" to Event.Send(true), "Sent" to Event.Sent(p.job), "Installed" to Event.Installed(p.job, true),
        "Failed" to Event.Failed(p.job, Failure.NO_NETWORK), "Retry" to Event.Retry,
        "DeleteFromPhone" to Event.DeleteFromPhone, "DeleteFromDevice" to Event.DeleteFromDevice, "NewVersion" to Event.NewVersion,
    )

    private val accepted = mapOf(
        State.NOT_DOWNLOADED to setOf("Download"),
        State.WAITING_WIFI to setOf("WifiAvailable", "AllowCellular", "Cancel"),
        State.DOWNLOADING to setOf("Pause", "Cancel", "Progress", "Downloaded", "Failed"),
        State.PAUSED to setOf("Resume", "Cancel"),
        State.VERIFYING to setOf("Cancel", "Verified", "Failed"),
        State.ON_PHONE to setOf("Send", "DeleteFromPhone", "NewVersion"),
        State.SENDING to setOf("Cancel", "Progress", "Sent", "Failed"),
        State.INSTALLING to setOf("Installed", "Failed"),
        State.ON_DEVICE to setOf("DeleteFromPhone", "DeleteFromDevice", "NewVersion"),
        State.FAILED to setOf("Retry"),
        State.OUTDATED to setOf("Download"),
    )

    @Test fun everyCell() {
        assertEquals(State.entries.toSet(), accepted.keys)
        for (s in State.entries) {
            val p = sample(s)
            for ((name, e) in events(p)) {
                val r = p.on(e)
                if (name in accepted.getValue(s)) assertIs<Step.Ok<MapDownload>>(r, "$s × $name")
                else assertIs<Step.Rejected>(r, "$s × $name 应该被拒绝")
            }
        }
    }

    @Test fun cannotSendWithoutTheDevice() {
        assertIs<Step.Rejected>(sample(State.ON_PHONE).on(Event.Send(deviceReady = false)))
    }

    @Test fun progressArrivingAfterPauseIsDropped() {
        val downloading = go(sample(State.DOWNLOADING), { Event.Progress(it.job, 50_000_000) })
        val paused = go(downloading, { Event.Pause })
        assertIs<Step.Rejected>(paused.on(Event.Progress(downloading.job, 60_000_000)))
        assertIs<Step.Rejected>(paused.on(Event.Downloaded(downloading.job)))
        val resumed = go(paused, { Event.Resume(wifi = true) })
        assertEquals(50_000_000, resumed.doneBytes, "继续时从暂停的地方接着下")
        assertIs<Step.Rejected>(resumed.on(Event.Progress(downloading.job, 60_000_000)), "暂停前那一段的回调仍然过期")
    }

    @Test fun verifyResultAfterCancelIsDropped() {
        val verifying = sample(State.VERIFYING)
        val cancelled = go(verifying, { Event.Cancel })
        assertEquals(State.NOT_DOWNLOADED, cancelled.state)
        assertIs<Step.Rejected>(cancelled.on(Event.Verified(verifying.job, true)))
        assertFalse(cancelled.onPhone)
    }

    @Test fun cancelledSendKeepsThePhoneCopyAndDropsTheLateAck() {
        val sending = sample(State.SENDING)
        val cancelled = go(sending, { Event.Cancel })
        assertEquals(State.ON_PHONE, cancelled.state)
        assertIs<Step.Rejected>(cancelled.on(Event.Sent(sending.job)))
        assertIs<Step.Rejected>(cancelled.on(Event.Failed(sending.job, Failure.DEVICE_FULL)))
    }

    @Test fun retryGoesBackToTheStepThatFailed() {
        assertEquals(State.NOT_DOWNLOADED, go(sample(State.FAILED), { Event.Retry }).state)
        val sendFailed = go(sample(State.SENDING), { Event.Failed(it.job, Failure.DEVICE_FULL) })
        assertEquals(State.ON_PHONE, go(sendFailed, { Event.Retry }).state, "手机上已有文件，重试只重发")
    }

    @Test fun deletingFromDeviceKeepsThePhoneCopy() {
        assertEquals(State.ON_PHONE, go(sample(State.ON_DEVICE), { Event.DeleteFromDevice }).state)
    }

    @Test fun deletingFromPhoneKeepsTheDeviceCopy() {
        val phoneGone = go(sample(State.ON_DEVICE), { Event.DeleteFromPhone })
        assertEquals(State.ON_DEVICE, phoneGone.state, "码表上的不受影响")
        assertFalse(phoneGone.onPhone)
        assertIs<Step.Rejected>(phoneGone.on(Event.DeleteFromPhone), "手机上已经没有副本")
        assertEquals(State.NOT_DOWNLOADED, go(phoneGone, { Event.DeleteFromDevice }).state, "两边都删了就回到没下载")
    }
}

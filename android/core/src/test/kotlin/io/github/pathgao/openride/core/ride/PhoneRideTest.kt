package io.github.pathgao.openride.core.ride

import io.github.pathgao.openride.core.ride.PhoneRide.DevicePrompt
import io.github.pathgao.openride.core.ride.PhoneRide.Event
import io.github.pathgao.openride.core.ride.PhoneRide.Gps
import io.github.pathgao.openride.core.ride.PhoneRide.State
import io.github.pathgao.openride.core.state.Step
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

/** docs/design/app.md F9：阶段 × 事件逐格，再测正交条件和异步保存的交错 */
class PhoneRideTest {
    private fun go(p: PhoneRide, vararg es: (PhoneRide) -> Event): PhoneRide = es.fold(p) { s, f ->
        val e = f(s); val r = s.on(e); assertIs<Step.Ok<PhoneRide>>(r, "$e 在 ${s.state} 下被拒绝：$r"); r.next
    }

    private fun sample(s: State): PhoneRide {
        val recording = go(PhoneRide(), { Event.Start }, { Event.Gnss(Gps.OK) })
        val saving = go(recording, { Event.Stop })
        return when (s) {
            State.IDLE -> PhoneRide()
            State.ACQUIRING -> go(PhoneRide(), { Event.Start })
            State.RECORDING -> recording
            State.PAUSED -> go(recording, { Event.Pause })
            State.SAVING -> saving
            State.SAVED -> go(saving, { Event.Saved(it.saveJob) })
            State.SAVE_FAILED -> go(saving, { Event.SaveFailed(it.saveJob) })
        }.also { assertEquals(s, it.state) }
    }

    private fun events(p: PhoneRide) = linkedMapOf(
        "Start" to Event.Start, "StartWithoutFix" to Event.StartWithoutFix, "Gnss" to Event.Gnss(Gps.OK), "Pause" to Event.Pause,
        "Resume" to Event.Resume, "Stop" to Event.Stop, "Saved" to Event.Saved(p.saveJob), "SaveFailed" to Event.SaveFailed(p.saveJob),
        "RetrySave" to Event.RetrySave, "Done" to Event.Done, "Restored" to Event.Restored(false), "DeviceAvailable" to Event.DeviceAvailable,
        "SensorLost" to Event.SensorLost("心率带"),
    )

    private val accepted = mapOf(
        State.IDLE to setOf("Start", "StartWithoutFix", "Restored"),
        State.ACQUIRING to setOf("StartWithoutFix", "Gnss", "Stop", "DeviceAvailable", "SensorLost"),
        State.RECORDING to setOf("Gnss", "Pause", "Stop", "DeviceAvailable", "SensorLost"),
        State.PAUSED to setOf("Gnss", "Resume", "Stop", "DeviceAvailable", "SensorLost"),
        State.SAVING to setOf("Saved", "SaveFailed"),
        State.SAVED to setOf("Done"),
        State.SAVE_FAILED to setOf("RetrySave"),
    )

    @Test fun everyCell() {
        assertEquals(State.entries.toSet(), accepted.keys)
        for (s in State.entries) {
            val p = sample(s)
            for ((name, e) in events(p)) {
                val r = p.on(e)
                if (name in accepted.getValue(s)) assertIs<Step.Ok<PhoneRide>>(r, "$s × $name")
                else assertIs<Step.Rejected>(r, "$s × $name 应该被拒绝")
            }
        }
    }

    @Test fun stoppingBeforeTheFirstFixSavesNothing() {
        assertEquals(State.IDLE, go(sample(State.ACQUIRING), { Event.Stop }).state)
    }

    @Test fun fixArrivingAfterStopIsRejected() {
        val idle = go(sample(State.ACQUIRING), { Event.Stop })
        assertIs<Step.Rejected>(idle.on(Event.Gnss(Gps.OK)))
    }

    @Test fun lostFixKeepsRecording() {
        val r = go(sample(State.RECORDING), { Event.Gnss(Gps.NONE) })
        assertEquals(State.RECORDING, r.state, "没信号不停记录，界面提示")
        assertEquals(Gps.NONE, r.gps)
    }

    @Test fun staleSaveResultIsDropped() {
        val first = sample(State.SAVING)
        val failed = go(first, { Event.SaveFailed(it.saveJob) })
        val retry = go(failed, { Event.RetrySave })
        assertIs<Step.Rejected>(retry.on(Event.Saved(first.saveJob)), "第一次保存的结果后到，不算这一次")
        assertEquals(State.SAVED, go(retry, { Event.Saved(it.saveJob) }).state)
    }

    @Test fun saveResultOfThePreviousRideDoesNotTouchTheNextOne() {
        val saved = sample(State.SAVED)
        val next = go(saved, { Event.Done }, { Event.Start }, { Event.Gnss(Gps.OK) }, { Event.Stop })
        assertIs<Step.Rejected>(next.on(Event.Saved(saved.saveJob)))
        assertEquals(State.SAVING, next.state)
    }

    @Test fun sensorsDropAndComeBack() {
        val lost = go(sample(State.RECORDING), { Event.SensorLost("心率带") }, { Event.SensorLost("功率计") })
        assertEquals(setOf("心率带", "功率计"), lost.lostSensors)
        assertEquals(setOf("功率计"), go(lost, { Event.SensorBack("心率带") }).lostSensors)
        assertIs<Step.Rejected>(lost.on(Event.SensorBack("踏频")))
    }

    @Test fun restoreOnlyIntoAnIdleApp() {
        val restored = go(PhoneRide(), { Event.Restored(paused = true) })
        assertEquals(State.PAUSED, restored.state)
        assertTrue(restored.recovered)
        assertIs<Step.Rejected>(sample(State.RECORDING).on(Event.Restored(false)), "已经在记录时不能再恢复一次")
        assertFalse(go(restored, { Event.DismissRecovered }).recovered)
    }

    @Test fun devicePromptCanBeSilencedForThisRide() {
        val offered = go(sample(State.RECORDING), { Event.DeviceAvailable })
        assertEquals(DevicePrompt.OFFER, offered.devicePrompt)
        val silenced = go(offered, { Event.DismissDevicePrompt })
        assertIs<Step.Rejected>(silenced.on(Event.DeviceAvailable))
        assertEquals(DevicePrompt.NONE, go(offered, { Event.DeviceGone }).devicePrompt, "码表又走了，提示收起")
    }

    @Test fun lowBatteryAndPowerSaveSurviveAcrossRides() {
        val low = go(sample(State.RECORDING), { Event.Battery(15) }, { Event.PowerSave(true) })
        assertTrue(low.batteryLow)
        val next = go(low, { Event.Stop }, { Event.Saved(it.saveJob) }, { Event.Done })
        assertTrue(next.powerSave, "省电是用户的选择，跨骑行保留")
    }
}

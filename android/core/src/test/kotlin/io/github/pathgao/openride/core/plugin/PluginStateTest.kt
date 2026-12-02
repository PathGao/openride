package io.github.pathgao.openride.core.plugin

import io.github.pathgao.openride.core.plugin.PluginState.Event
import io.github.pathgao.openride.core.plugin.PluginState.Failure
import io.github.pathgao.openride.core.plugin.PluginState.State
import io.github.pathgao.openride.core.state.Step
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs

/** docs/design/app.md F7 */
class PluginStateTest {
    private val fresh = PluginState(State.NOT_INSTALLED)

    private fun go(p: PluginState, vararg es: (PluginState) -> Event): PluginState = es.fold(p) { s, f ->
        val e = f(s); val r = s.on(e); assertIs<Step.Ok<PluginState>>(r, "$e 在 ${s.state} 下被拒绝：$r"); r.next
    }

    private fun sample(s: State): PluginState {
        val installing = go(fresh, { Event.Install })
        val enabled = go(installing, { Event.Installed(it.job, true) })
        return when (s) {
            State.NOT_INSTALLED -> fresh
            State.INSTALLING -> installing
            State.PENDING_APPROVAL -> go(fresh, { Event.BindRequested })
            State.BLOCKED -> go(fresh, { Event.BindRequested }, { Event.Deny })
            State.ENABLED -> enabled
            State.DISABLED -> go(enabled, { Event.Disable })
            State.SYNCING -> go(enabled, { Event.Sync })
            State.INCOMPATIBLE -> go(enabled, { Event.Incompatible })
            State.FAILED -> go(installing, { Event.Failed(it.job, Failure.DEVICE_OFFLINE) })
            State.UNINSTALLING -> go(enabled, { Event.Uninstall })
        }.also { assertEquals(s, it.state) }
    }

    private fun events(p: PluginState) = linkedMapOf(
        "Install" to Event.Install, "Installed" to Event.Installed(p.job, true), "Cancel" to Event.Cancel, "BindRequested" to Event.BindRequested,
        "Approve" to Event.Approve, "Deny" to Event.Deny, "Enable" to Event.Enable, "Disable" to Event.Disable, "Sync" to Event.Sync,
        "Synced" to Event.Synced(p.job, true), "Incompatible" to Event.Incompatible, "Failed" to Event.Failed(p.job, Failure.TRANSFER_FAILED),
        "Retry" to Event.Retry, "Uninstall" to Event.Uninstall, "Uninstalled" to Event.Uninstalled(p.job),
    )

    private val accepted = mapOf(
        State.NOT_INSTALLED to setOf("Install", "BindRequested"),
        State.INSTALLING to setOf("Installed", "Cancel", "Incompatible", "Failed"),
        State.PENDING_APPROVAL to setOf("Approve", "Deny"),
        State.BLOCKED to setOf("Approve", "Uninstall"),
        State.ENABLED to setOf("Disable", "Sync", "Incompatible", "Uninstall"),
        State.DISABLED to setOf("Enable", "Incompatible", "Uninstall"),
        State.SYNCING to setOf("Synced", "Incompatible", "Failed"),
        State.INCOMPATIBLE to setOf("Install", "Uninstall"),
        State.FAILED to setOf("Retry"),
        State.UNINSTALLING to setOf("Failed", "Uninstalled"),
    )

    @Test fun everyCell() {
        assertEquals(State.entries.toSet(), accepted.keys)
        for (s in State.entries) {
            val p = sample(s)
            for ((name, e) in events(p)) {
                val r = p.on(e)
                if (name in accepted.getValue(s)) assertIs<Step.Ok<PluginState>>(r, "$s × $name")
                else assertIs<Step.Rejected>(r, "$s × $name 应该被拒绝")
            }
        }
    }

    @Test fun builtInPluginCannotBeUninstalled() {
        val coach = PluginState(State.ENABLED, removable = false)
        assertIs<Step.Rejected>(coach.on(Event.Uninstall))
        assertEquals(State.DISABLED, go(coach, { Event.Disable }).state)
    }

    @Test fun installResultAfterCancelIsDropped() {
        val installing = sample(State.INSTALLING)
        val cancelled = go(installing, { Event.Cancel })
        assertEquals(State.NOT_INSTALLED, cancelled.state)
        assertIs<Step.Rejected>(cancelled.on(Event.Installed(installing.job, true)))
    }

    @Test fun syncResultAfterUninstallStartedIsDropped() {
        val syncing = sample(State.SYNCING)
        val incompatible = go(syncing, { Event.Incompatible })
        assertIs<Step.Rejected>(incompatible.on(Event.Synced(syncing.job, true)), "固件升级后插件不兼容，之前的同步结果作废")
        val removing = go(incompatible, { Event.Uninstall })
        assertIs<Step.Rejected>(removing.on(Event.Synced(syncing.job, true)))
        assertEquals(State.NOT_INSTALLED, go(removing, { Event.Uninstalled(it.job) }).state)
    }

    @Test fun retryRepeatsTheStepThatFailed() {
        assertEquals(State.INSTALLING, go(sample(State.FAILED), { Event.Retry }).state)
        val syncFailed = go(sample(State.SYNCING), { Event.Synced(it.job, false) })
        assertEquals(State.SYNCING, go(syncFailed, { Event.Retry }).state, "装好了的只重新同步")
    }
}

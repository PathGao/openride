package io.github.pathgao.openride.ui

import android.content.Intent
import io.github.pathgao.openride.BuildConfig
import io.github.pathgao.openride.core.layout.LayoutEditor
import io.github.pathgao.openride.core.layout.LayoutSync
import io.github.pathgao.openride.core.map.MapDownload
import io.github.pathgao.openride.core.nav.RoutePlan
import io.github.pathgao.openride.core.ride.PhoneRide
import io.github.pathgao.openride.hub.DemoData
import io.github.pathgao.openride.hub.LayoutHub
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.MapsHub
import io.github.pathgao.openride.hub.PairingHub
import io.github.pathgao.openride.hub.PhoneRideHub
import io.github.pathgao.openride.hub.PlanHub
import io.github.pathgao.openride.hub.PluginsHub
import io.github.pathgao.openride.hub.RidesHub
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/**
 * 只在 debug 包里生效：用 intent 参数把界面直接摆到某个页面和状态，给模拟器截图用（ANDROID 第 17 节「App 截图」）。
 * 每个状态都是按顺序发正常的事件走到的，不绕过状态机。例：
 * `adb shell am start -n io.github.pathgao.openride/.MainActivity --es demo 1 --es tab routes --es plan ready`
 */
object DebugStart {
    fun apply(intent: Intent?, nav: Nav) {
        if (!BuildConfig.DEBUG || intent == null) return
        val x = { k: String -> intent.getStringExtra(k) }
        MainScope().launch {
            x("sync")?.let { RidesHub.sync.value = RidesHub.Sync.valueOf(it.uppercase()) }
            x("plugins")?.let { PluginsHub.listState.value = PluginsHub.ListState.valueOf(it.uppercase()) }
            x("tab")?.let { t -> nav.go(Tab.entries.first { it.name.equals(t, true) }) }
            x("page")?.let { p -> page(p)?.let(nav::open) }
            if (x("demo") == "1") { demo?.invoke(); delay(1_200) }
            x("plan")?.let { plan(it) }
            x("pairing")?.let { if (it == "scanning") PairingHub.startScan() else if (it == "pairing") { PairingHub.startScan(); delay(600); LinkHub.state.value.sensors?.sensorsList?.firstOrNull { s -> !s.paired }?.let(PairingHub::pair) } }
            x("maps")?.let { if (it == "busy") { MapsHub.send("广东", MapDownload.Event.Download(true)); delay(1_400); MapsHub.send("湖南", MapDownload.Event.Download(true)); delay(500); MapsHub.send("湖南", MapDownload.Event.Pause) } }
            x("phone")?.let { phone(it) }
            x("layout")?.let { layout(it) }
        }
    }

    /** 由 MainActivity 设置：连演示码表 */
    var demo: (() -> Unit)? = null

    private fun page(p: String): Page? = when {
        p == "settings" -> Page.AppSettings
        p.startsWith("ride:") -> Page.RideDetail(p.removePrefix("ride:"))
        p == "sensors" -> Page.Sensors
        p == "maps" -> Page.OfflineMaps
        p.startsWith("region:") -> Page.MapRegion(p.removePrefix("region:"))
        p == "datapages" -> Page.DataPages
        p == "plugins" -> Page.Plugins
        p.startsWith("plugin:") -> Page.PluginDetail(p.removePrefix("plugin:"))
        p == "coach" -> Page.Coach
        p == "search" -> Page.PlaceSearch
        p == "phone" -> Page.PhoneRide
        else -> SettingsPart.entries.firstOrNull { it.name.equals(p, true) }?.let { Page.DeviceSettings(it) }
    }

    private suspend fun plan(s: String) {
        val lake = DemoData.places.first()
        suspend fun ready() { PlanHub.routerDelayMs = 300; PlanHub.send(RoutePlan.Event.SetDestination(lake)); delay(700) }
        when (s) {
            "routing" -> { PlanHub.routerDelayMs = 600_000; PlanHub.send(RoutePlan.Event.SetDestination(lake)) }
            "ready" -> { ready(); PlanHub.send(RoutePlan.Event.AddWaypoint(DemoData.waypoint)); delay(700) }
            "failed" -> { PlanHub.routerDelayMs = 300; PlanHub.send(RoutePlan.Event.SetProvider(RoutePlan.Provider.OSM)); PlanHub.send(RoutePlan.Event.SetDestination(lake)) }
            "stale" -> { ready(); PlanHub.send(RoutePlan.Event.OriginMoved) }
            "navigating" -> { ready(); PlanHub.send(RoutePlan.Event.Start) }
            "rerouting", "reroute_failed" -> {
                ready(); PlanHub.send(RoutePlan.Event.Start); PlanHub.routerDelayMs = 600_000; PlanHub.send(RoutePlan.Event.OffRoute)
                if (s == "reroute_failed") PlanHub.send(RoutePlan.Event.RouteFailed(PlanHub.plan.value.request, RoutePlan.Failure.NO_NETWORK))
            }
        }
    }

    /** 数据页布局：edited（离线改了没发送）、waiting、sending、failed、picker（打开第 1 格的字段选择）、large（3.5 寸预览） */
    private suspend fun layout(s: String) {
        fun edit(e: LayoutEditor.Edit) = LayoutHub.edit(e)
        if (s == "picker") { LayoutHub.debugPickCell.value = 0; return }
        if (s == "large") { LayoutHub.debugLarge.value = true; return }
        delay(400)
        edit(LayoutEditor.Edit.Replace(0, 0, "power_3s"))
        edit(LayoutEditor.Edit.SetCells(0, 5))
        when (s) {
            "waiting" -> LayoutHub.send(LayoutSync.Event.Push)
            "sending" -> { LayoutHub.pushDelayMs = 600_000; LayoutHub.send(LayoutSync.Event.Push) }
            "failed" -> { LayoutHub.failNext = LayoutSync.Failure.DEVICE_BUSY; LayoutHub.pushDelayMs = 300; LayoutHub.send(LayoutSync.Event.Push) }
        }
    }

    private suspend fun phone(s: String) {
        fun go(e: PhoneRide.Event) = PhoneRideHub.send(e)
        if (s == "recovered") { go(PhoneRide.Event.Restored(false)); go(PhoneRide.Event.Gnss(PhoneRide.Gps.OK)); return }
        if (s == "setup") return
        if (s == "acquiring") PhoneRideHub.fixDelayMs = 600_000
        go(PhoneRide.Event.Start)
        if (s == "acquiring") return
        go(PhoneRide.Event.Gnss(PhoneRide.Gps.OK))
        when (s) {
            "nogps" -> go(PhoneRide.Event.Gnss(PhoneRide.Gps.NONE))
            "sensorlost" -> go(PhoneRide.Event.SensorLost("心率带"))
            "battery" -> go(PhoneRide.Event.Battery(15))
            "paused" -> go(PhoneRide.Event.Pause)
            "device" -> { demo?.invoke() }
            "saved" -> { delay(300); go(PhoneRide.Event.Stop) }
        }
    }

}

package io.github.pathgao.openride.hub

import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.link.Session
import io.github.pathgao.openride.core.map.MapDownload
import io.github.pathgao.openride.core.layout.Layout
import io.github.pathgao.openride.core.layout.LayoutEditor
import io.github.pathgao.openride.core.layout.LayoutStore
import io.github.pathgao.openride.core.layout.LayoutSync
import io.github.pathgao.openride.core.nav.RoutePlan
import io.github.pathgao.openride.core.sensor.Pairing
import io.github.pathgao.openride.core.plugin.PluginState
import io.github.pathgao.openride.core.ride.PhoneRide
import io.github.pathgao.openride.core.state.Step
import io.github.pathgao.openride.link.Sensor
import io.github.pathgao.openride.link.SensorAction
import io.github.pathgao.openride.link.SensorCommand
import android.content.Context
import java.io.File
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch

/*
 * 界面用的三个状态机的持有者（docs/design/app.md 第 3 节）。每个状态只有这里一个写者，都在主线程上改；
 * 异步结果带代号回来，由状态机自己判断是否过期（core 的 RoutePlan、Pairing、MapDownload）。
 * 算路器和下载器是假的（演示数据），接入高德 / BRouter / WorkManager 时只换 launch 里的那段。
 */
private val main = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)

/** 用户操作被拒绝时说一句原因，界面显示在页底。异步结果过期被拒是正常情况，不提示（quiet） */
private val _notice = MutableStateFlow<String?>(null)
val uiNotice: StateFlow<String?> = _notice
fun clearNotice() { _notice.value = null }

private fun <S> MutableStateFlow<S>.apply(step: Step<S>, quiet: Boolean = false): Boolean = when (step) {
    is Step.Ok -> { value = step.next; true }
    is Step.Rejected -> { if (!quiet) _notice.value = step.why; false }
}

object PlanHub {
    private val _plan = MutableStateFlow(RoutePlan())
    val plan: StateFlow<RoutePlan> = _plan
    /** 假算路器的耗时。debug 截图时可调长，好拍到「算路中」「重算中」 */
    var routerDelayMs = 1_200L

    fun send(e: RoutePlan.Event, quiet: Boolean = false) {
        val before = _plan.value.pending
        if (_plan.apply(_plan.value.on(e), quiet)) _plan.value.pending?.takeIf { it != before }?.let(::route)
    }

    private fun route(r: RoutePlan.Request) = main.launch {
        delay(routerDelayMs)
        val osmMissing = r.provider == RoutePlan.Provider.OSM &&
            MapsHub.regions.value.none { it.name == "广东" && it.d.onPhone || it.name == "广东" && it.d.state == MapDownload.State.ON_DEVICE }
        send(quiet = true, e = if (osmMissing) RoutePlan.Event.RouteFailed(r.id, RoutePlan.Failure.NO_OFFLINE_MAP)
        else RoutePlan.Event.Routed(r.id, RoutePlan.Route(28_600 + 3_800 * (r.stops.size - 2), 410, 5_880, DemoData.routePoints(r.stops.size))))
    }
}

object MapsHub {
    /** @param version 这份地图的生成日期（Mapsforge 文件头的 `date`，演示值） */
    data class Region(val name: String, val d: MapDownload, val version: String = "2026-11-20")

    private val _regions = MutableStateFlow(listOf(
        Region("广东", MapDownload(totalBytes = 177_000_000)),
        Region("北京", MapDownload(MapDownload.State.ON_DEVICE, 35_000_000, onPhone = true), "2026-10-02"),
        Region("香港", MapDownload(MapDownload.State.ON_PHONE, 21_000_000, onPhone = true)),
        Region("湖南", MapDownload(totalBytes = 96_000_000)),
        Region("福建", MapDownload(totalBytes = 88_000_000)),
    ))
    val regions: StateFlow<List<Region>> = _regions

    fun send(name: String, e: MapDownload.Event, quiet: Boolean = false) {
        val list = _regions.value
        val i = list.indexOfFirst { it.name == name }.takeIf { it >= 0 } ?: return
        when (val s = list[i].d.on(e)) {
            is Step.Rejected -> if (!quiet) _notice.value = s.why
            is Step.Ok -> {
                _regions.value = list.toMutableList().also { it[i] = list[i].copy(d = s.next) }
                drive(name, s.next)
            }
        }
    }

    /** 假下载器、假发送：进入一段异步工作就起一个协程，回调带上进入时的 job */
    private fun drive(name: String, d: MapDownload) {
        val job = d.job
        when (d.state) {
            MapDownload.State.DOWNLOADING, MapDownload.State.SENDING -> main.launch {
                var done = d.doneBytes
                while (done < d.totalBytes) {
                    delay(120); done += d.totalBytes / 40
                    send(name, MapDownload.Event.Progress(job, done), quiet = true)
                    if (current(name).job != job) return@launch
                }
                send(name, if (d.state == MapDownload.State.DOWNLOADING) MapDownload.Event.Downloaded(job) else MapDownload.Event.Sent(job), quiet = true)
            }
            MapDownload.State.VERIFYING -> main.launch { delay(800); send(name, MapDownload.Event.Verified(job, true), quiet = true) }
            MapDownload.State.INSTALLING -> main.launch { delay(1_500); send(name, MapDownload.Event.Installed(job, true), quiet = true) }
            else -> Unit
        }
    }

    private fun current(name: String) = _regions.value.first { it.name == name }.d
}

object PairingHub {
    private val _pairing = MutableStateFlow(Pairing())
    val pairing: StateFlow<Pairing> = _pairing
    private var timeout: Job? = null

    fun send(e: Pairing.Event, quiet: Boolean = false) { _pairing.apply(_pairing.value.on(e), quiet) }

    /** 链路状态和码表回的 SensorList 是配对结果的来源。界面每次收到新的链路状态调一次 */
    fun onLink(st: LinkClient.State) {
        val up = st.session == Session.State.READY
        val p = _pairing.value
        if (up && p.state == Pairing.State.UNAVAILABLE) send(Pairing.Event.LinkUp, quiet = true)
        if (!up && p.state != Pairing.State.UNAVAILABLE) send(Pairing.Event.LinkDown, quiet = true)
        val now = _pairing.value
        if (now.state == Pairing.State.PAIRING && st.sensors?.sensorsList.orEmpty().any { it.paired && id(it) == now.target })
            send(Pairing.Event.PairResult(now.request, true), quiet = true)
    }

    fun startScan() { if (step(Pairing.Event.StartScan)) LinkHub.sensorCommand(cmd(SensorAction.SENSOR_SCAN_START)) }
    fun stopScan() { if (step(Pairing.Event.StopScan)) { LinkHub.sensorCommand(cmd(SensorAction.SENSOR_SCAN_STOP)); LinkHub.sensorCommand(cmd(SensorAction.SENSOR_LIST)) } }

    fun pair(s: Sensor) {
        if (!step(Pairing.Event.Pair(id(s)))) return
        LinkHub.sensorCommand(cmd(SensorAction.SENSOR_PAIR, s))
        val req = _pairing.value.request
        timeout?.cancel()
        timeout = main.launch { delay(10_000); send(Pairing.Event.PairResult(req, false), quiet = true) }
    }

    fun forget(s: Sensor) = LinkHub.sensorCommand(cmd(SensorAction.SENSOR_FORGET, s))

    private fun step(e: Pairing.Event) = _pairing.apply(_pairing.value.on(e))

    fun id(s: Sensor) = "${s.type}/${s.transport}/${s.antDeviceNumber}/${s.address.toByteArray().joinToString("") { "%02x".format(it) }}"

    private fun cmd(a: SensorAction, s: Sensor? = null) = SensorCommand.newBuilder().setAction(a).apply {
        s?.let { setAddress(it.address).setTransport(it.transport).setAntDeviceNumber(it.antDeviceNumber).setAntTransmissionType(it.antTransmissionType).setType(it.type) }
    }.build()
}

/** 首页「上次骑行」卡的来源状态（RideSync 没做，演示用） */
object RidesHub {
    enum class Sync { NEVER, SYNCING, FAILED, DONE }
    val sync = MutableStateFlow(Sync.DONE)
}

/** 插件列表与每个插件的生命周期（docs/design/app.md F7）。列表、安装、同步都是演示 */
object PluginsHub {
    enum class Kind { DEVICE, PHONE }
    enum class ListState { LOADING, READY, FAILED }

    data class Plugin(
        val id: String, val name: String, val kind: Kind, val official: Boolean, val version: String, val author: String,
        val summary: String, val reads: List<String>, val writes: List<String>, val state: PluginState,
        /** 版本不兼容时说明要什么 */
        val needs: String? = null,
    )

    private fun ps(s: PluginState.State, removable: Boolean = true) =
        PluginState(s, removable = removable)

    private val _list = MutableStateFlow(listOf(
        Plugin("ride_model", "骑行模型", Kind.DEVICE, true, "1.2.0", "openride", "码表上实时计算 W′ 余量、目标功率、按前方坡度配速和换挡建议",
            listOf("功率、心率、速度、踏频", "前方路线坡度", "你的 CP、W′、体重"), listOf("数据格：目标功率、W′ 余量、换挡建议", "光边：目标功率区间", "提醒：W′ 快用完"),
            ps(PluginState.State.ENABLED)),
        Plugin("ai_coach", "AI 教练", Kind.PHONE, true, "0.3.0", "openride", "手机上拟合你的体能，生成骑前计划和骑后解读",
            listOf("码表下载的骑行记录（FIT）", "Health Connect：静息心率、HRV、睡眠（可选）"), listOf("数据格：建议功率", "提醒：补给、配速"),
            ps(PluginState.State.ENABLED, removable = false)),
        Plugin("weather", "天气提醒", Kind.PHONE, false, "2.1", "com.example.weather", "前方路线要下雨时提醒",
            listOf("码表连接状态"), listOf("提醒：降雨"), ps(PluginState.State.PENDING_APPROVAL)),
        Plugin("climb", "爬坡助手", Kind.DEVICE, false, "0.9", "社区 · 来自文件", "爬坡时显示剩余爬升和建议功率",
            listOf("海拔、坡度、功率"), listOf("数据格：剩余爬升、建议功率"), ps(PluginState.State.INCOMPATIBLE),
            needs = "要码表插件接口 v2，码表固件是 v1。升级固件后再装"),
    ))
    val list: StateFlow<List<Plugin>> = _list
    val listState = MutableStateFlow(ListState.READY)

    fun send(id: String, e: PluginState.Event, quiet: Boolean = false) {
        val l = _list.value
        val i = l.indexOfFirst { it.id == id }.takeIf { it >= 0 } ?: return
        when (val s = l[i].state.on(e)) {
            is Step.Rejected -> if (!quiet) _notice.value = s.why
            is Step.Ok -> {
                _list.value = l.toMutableList().also { it[i] = l[i].copy(state = s.next) }
                drive(id, s.next)
            }
        }
    }

    private fun drive(id: String, p: PluginState) {
        val job = p.job
        when (p.state) {
            PluginState.State.INSTALLING -> main.launch { delay(1_500); send(id, PluginState.Event.Installed(job, true), quiet = true) }
            PluginState.State.SYNCING -> main.launch { delay(1_200); send(id, PluginState.Event.Synced(job, true), quiet = true) }
            PluginState.State.UNINSTALLING -> main.launch { delay(800); send(id, PluginState.Event.Uninstalled(job), quiet = true) }
            else -> Unit
        }
    }

    /** 骑行模型的参数（演示）。改了就同步到码表 */
    val rideModel = MutableStateFlow(mapOf("CP" to "248 W", "W′" to "18.5 kJ", "体重" to "68 kg", "车重" to "8.2 kg", "CdA" to "0.32 m²", "Crr" to "0.004"))
}

/** 手机码表模式（docs/design/app.md F9）。定位、传感器、保存都是演示驱动；真实现见 ANDROID 第 19 节 */
object PhoneRideHub {
    private val _ride = MutableStateFlow(PhoneRide())
    val ride: StateFlow<PhoneRide> = _ride
    /** 骑行时间（秒），演示用的计时 */
    val elapsed = MutableStateFlow(0)
    /** 演示的定位耗时。debug 截图时可调长，好拍到「正在定位」 */
    var fixDelayMs = 1_500L
    private var ticker: Job? = null

    fun send(e: PhoneRide.Event, quiet: Boolean = false) {
        val before = _ride.value
        if (!_ride.apply(_ride.value.on(e), quiet)) return
        val now = _ride.value
        if (before.state != now.state) when (now.state) {
            // 演示的「定位到了」只在还在等定位时发，免得盖掉之后真实上报的信号状态
            PhoneRide.State.ACQUIRING -> main.launch { delay(fixDelayMs); if (_ride.value.state == PhoneRide.State.ACQUIRING) send(PhoneRide.Event.Gnss(PhoneRide.Gps.OK), quiet = true) }
            PhoneRide.State.RECORDING -> { ticker?.cancel(); ticker = main.launch { while (true) { delay(1_000); elapsed.value += 1 } } }
            PhoneRide.State.SAVING -> { ticker?.cancel(); val job = now.saveJob; main.launch { delay(1_200); send(PhoneRide.Event.Saved(job), quiet = true) } }
            PhoneRide.State.IDLE -> { ticker?.cancel(); elapsed.value = 0 }
            else -> ticker?.cancel()
        }
    }

    /** 码表连上时提示切回（码表模式下数据以码表为准） */
    fun onLink(st: LinkClient.State) {
        val r = _ride.value
        if (st.session == Session.State.READY && r.active && r.devicePrompt == PhoneRide.DevicePrompt.NONE) send(PhoneRide.Event.DeviceAvailable, quiet = true)
        if (st.session != Session.State.READY && r.devicePrompt == PhoneRide.DevicePrompt.OFFER) send(PhoneRide.Event.DeviceGone, quiet = true)
    }
}

/**
 * 数据页布局（docs/design/app.md F10）：草稿和应用状态只在这里一个写者。App 是布局的唯一写入者，码表只读。
 * 应用按 PROTOCOL §13.9：先 GetLayoutInfo 拿最新 revision，PutLayout{base_revision} 回 OK 后 TRANSFER_LAYOUT，
 * 码表推回的 LayoutInfo.sha256 和推出去的一致才算成功；回 CONFLICT 时读新 revision 重发（LayoutSync.Event.Conflict）。LinkClient 还没接布局消息和传输（ANDROID M3 起），
 * 现在由下面的假码表文件 [deviceFile] 代替，耗时和失败可调，界面状态都是真状态机走出来的。
 */
object LayoutHub {
    private val _sync = MutableStateFlow(LayoutSync())
    val sync: StateFlow<LayoutSync> = _sync
    /** 演示码表上的布局文件 */
    private var deviceFile: Layout = Layout.DEFAULT
    /** 假应用的耗时；debug 截图时可调长，好拍到「应用中」 */
    var pushDelayMs = 1_500L
    /** debug：下一次应用失败的原因 */
    var failNext: LayoutSync.Failure? = null
    /** debug 截图：打开第几格的字段选择；预览按 3.5 寸画。页面收到后清掉 */
    val debugPickCell = MutableStateFlow<Int?>(null)
    val debugLarge = MutableStateFlow(false)
    /** 草稿落盘，[init] 之前为 null（不存） */
    private var store: LayoutStore? = null

    /** App 启动时调一次：读回上次的草稿和「等连上自动应用」 */
    fun init(ctx: Context) {
        if (store != null) return
        store = LayoutStore(File(ctx.filesDir, "layout-draft.json")).also { st -> st.load()?.let { _sync.value = it } }
    }

    fun send(e: LayoutSync.Event, quiet: Boolean = false) {
        val before = _sync.value
        if (_sync.apply(before.on(e), quiet)) {
            val now = _sync.value
            if (now.saved() != before.saved()) store?.save(now.saved())
            if (now.phase == LayoutSync.Phase.SENDING && now.job != before.job) push(now.job, now.pushing!!)
        }
    }

    fun edit(e: LayoutEditor.Edit) = send(LayoutSync.Event.Edit(e))

    /** 链路的上下线；连上后读码表上的布局作为初始值和核对（应用中不读） */
    fun onLink(st: LinkClient.State) {
        val up = st.session == Session.State.READY
        val s = _sync.value
        if (up && !s.connected) {
            send(LayoutSync.Event.LinkUp, quiet = true)
            main.launch { delay(300); send(LayoutSync.Event.DeviceRead(deviceFile), quiet = true) }
        }
        if (!up && s.connected) send(LayoutSync.Event.LinkDown, quiet = true)
    }

    private fun push(job: Long, l: Layout) = main.launch {
        delay(pushDelayMs)
        val fail = failNext.also { failNext = null }
        if (fail == null) deviceFile = l
        send(LayoutSync.Event.Sent(job, fail), quiet = true)
    }
}

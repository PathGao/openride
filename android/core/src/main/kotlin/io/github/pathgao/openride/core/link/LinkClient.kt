package io.github.pathgao.openride.core.link

import io.github.pathgao.openride.core.voice.EncodedClip
import io.github.pathgao.openride.core.voice.VoiceClips
import io.github.pathgao.openride.core.voice.VoiceEncoder
import io.github.pathgao.openride.link.DeviceHello
import io.github.pathgao.openride.link.DeviceMsg
import io.github.pathgao.openride.link.DeviceStatus
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.GetSettings
import io.github.pathgao.openride.link.Hello
import io.github.pathgao.openride.link.LinkVersion
import io.github.pathgao.openride.link.LiveSubscribe
import io.github.pathgao.openride.link.LiveTopic
import io.github.pathgao.openride.link.PhoneMsg
import io.github.pathgao.openride.link.Platform
import io.github.pathgao.openride.link.RadarData
import io.github.pathgao.openride.link.ResultCode
import io.github.pathgao.openride.link.RideEvent
import io.github.pathgao.openride.link.SensorAction
import io.github.pathgao.openride.link.SensorCommand
import io.github.pathgao.openride.link.SensorList
import io.github.pathgao.openride.link.SetSettings
import io.github.pathgao.openride.link.Settings
import io.github.pathgao.openride.link.TimeSync
import io.github.pathgao.openride.link.VoicePurpose
import java.util.TimeZone

/**
 * 码表会话的上层（ANDROID 第 3 节）：就绪后的固定序列、设置与传感器的缓存、语音片段、配件联动事件。
 * 链路状态只在这里和 [PhoneLink] 里各存一份自己的部分；界面只读 [State]，改动一律发请求，以码表回的为准（§13.9）。
 * 单线程使用，同 [PhoneLink]。传输层由 [Transport] 提供（BLE、测试和演示用的假码表）。
 */
class LinkClient(
    appVersion: String,
    private val transport: Transport,
    private val clock: () -> Long,
    private val utcMs: () -> Long = System::currentTimeMillis,
    private val zone: () -> TimeZone = TimeZone::getDefault,
    /** 手机能用的语音编码器，按手机的偏好排 */
    private val encoders: List<VoiceEncoder> = listOf(VoiceClips.adpcm),
    extraFeatures: List<Feature> = emptyList(),
    private val onChange: (State) -> Unit = {},
) {
    interface Transport {
        fun attach(link: PhoneLink)
        fun kick()
        fun connect(delayMs: Long)
        fun disconnect()
    }

    /** 设置写入的结果，界面显示一次 */
    enum class SettingsResult { SAVED, CONFLICT, FAILED }

    data class State(
        val session: Session.State = Session.State.DISCONNECTED,
        val notice: Session.Notice? = null,
        val device: DeviceHello? = null,
        val status: DeviceStatus? = null,
        val settings: Settings? = null,
        /** 有一个 SetSettings 在等回复 */
        val saving: Boolean = false,
        val settingsResult: SettingsResult? = null,
        val sensors: SensorList? = null,
        val radar: RadarData? = null,
    ) {
        fun has(f: Feature) = session == Session.State.READY && device?.featuresList?.contains(f) == true
    }

    var state = State()
        private set
    /** 配件联动事件（§13.14），转给插件监听器 */
    var onRideEvent: (RideEvent) -> Unit = {}

    private var clipId = 0

    val link: PhoneLink = PhoneLink(
        Hello.newBuilder().setLinkVersion(LinkVersion.LINK_VERSION_1_VALUE).setPlatform(Platform.PLATFORM_ANDROID)
            .setAppVersion(appVersion).addAllFeatures(FEATURES + extraFeatures).setMaxMessage(MAX_MESSAGE).build(),
        object : PhoneLink.Io {
            override fun kick() = transport.kick()
            override fun connect(delayMs: Long) = transport.connect(delayMs)
            override fun disconnect() = transport.disconnect()
            override fun onState(state: Session.State, notice: Session.Notice?) = onSession(state, notice)
            override fun onPush(msg: DeviceMsg) = onDeviceMsg(msg)
        },
        clock,
    ).also { transport.attach(it) }

    /**
     * 只带要改的字段（§13.9）。码表回的 Settings 为准；冲突时码表紧接着推最新的一份，界面刷新后由用户重做。
     * 上一次写入还没回复时拒绝，避免两个写入基于同一个 revision 必有一个冲突。
     */
    fun setSettings(changes: Settings): Boolean {
        val base = state.settings ?: return false
        if (state.saving || !state.has(Feature.FEATURE_SETTINGS)) return false
        update { copy(saving = true, settingsResult = null) }
        link.request(PhoneMsg.newBuilder().setSetSettings(SetSettings.newBuilder().setBaseRevision(base.revision).setChanges(changes)).build()) { r ->
            val result = when {
                r == null -> SettingsResult.FAILED
                r.hasSettings() -> SettingsResult.SAVED
                r.hasResult() && r.result.code == ResultCode.RESULT_CONFLICT -> SettingsResult.CONFLICT
                else -> SettingsResult.FAILED
            }
            update { copy(saving = false, settingsResult = result, settings = if (r?.hasSettings() == true) r.settings else settings) }
        }
        return true
    }

    fun sensorCommand(cmd: SensorCommand) {
        if (!state.has(Feature.FEATURE_SENSORS)) return
        link.request(PhoneMsg.newBuilder().setSensorCommand(cmd).build()) { r -> if (r?.hasSensorList() == true) update { copy(sensors = r.sensorList) } }
    }

    /** 码表此刻能收的语音编码器（§13.13），收不了为 null */
    fun voiceEncoder(): VoiceEncoder? {
        if (!state.has(Feature.FEATURE_VOICE_CLIP)) return null
        return VoiceClips.choose(state.device!!.audioCodecsList, encoders)
    }

    /** Settings.voice_prompts，没连过码表或码表没给时为 true */
    fun voiceEnabled() = state.settings?.takeIf { it.hasVoicePrompts() }?.voicePrompts ?: true

    /** 发一个导航语音片段。还在队列里的旧片段撤回：码表收到新 clip_id 的 seq 0 会丢掉收了一半的旧片段（§13.13）。 */
    fun sendVoice(clip: EncodedClip) {
        if (voiceEncoder() == null) return
        clipId = if (clipId == Int.MAX_VALUE) 1 else clipId + 1
        link.replaceVoice(VoiceClips.split(clipId, VoicePurpose.VOICE_NAV, clip, link.mtu))
    }

    private fun onSession(s: Session.State, notice: Session.Notice?) {
        // §10.4：断开后每连接的东西都作废，设置保留给界面显示（标明未连接），重连就绪后重新拉
        val up = s == Session.State.READY
        update {
            copy(session = s, notice = notice, device = link.device, saving = saving && up,
                status = status.takeIf { up }, sensors = sensors.takeIf { up }, radar = radar.takeIf { up })
        }
        if (s == Session.State.READY) onReady()
    }

    /** §10.1 就绪后的顺序：TimeSync → LiveSubscribe → GetSettings → 传感器列表 */
    private fun onReady() {
        clipId = 0
        if (state.has(Feature.FEATURE_TIME_SYNC)) {
            val now = utcMs(); val tz = zone()
            link.request(PhoneMsg.newBuilder().setTimeSync(TimeSync.newBuilder().setUtcMs(now)
                .setTzOffsetMin(tz.getOffset(now) / 60_000).setTzName(tz.id.take(39))).build()) {}
        }
        val topics = buildList {
            if (state.has(Feature.FEATURE_RADAR)) add(LiveTopic.LIVE_TOPIC_RADAR)
            if (state.has(Feature.FEATURE_RIDE_EVENTS)) add(LiveTopic.LIVE_TOPIC_RIDE_EVENTS)
        }
        if (topics.isNotEmpty()) {
            link.request(PhoneMsg.newBuilder().setLiveSubscribe(LiveSubscribe.newBuilder().addAllTopics(topics).setIntervalMs(1_000)).build()) {}
        }
        if (state.has(Feature.FEATURE_SETTINGS)) {
            link.request(PhoneMsg.newBuilder().setGetSettings(GetSettings.getDefaultInstance()).build()) { r ->
                if (r?.hasSettings() == true) update { copy(settings = r.settings) }
            }
        }
        sensorCommand(SensorCommand.newBuilder().setAction(SensorAction.SENSOR_LIST).build())
    }

    private fun onDeviceMsg(m: DeviceMsg) {
        when {
            m.hasDeviceStatus() -> update { copy(status = m.deviceStatus) }
            m.hasSettings() -> update { copy(settings = m.settings) }
            m.hasSensorList() -> update { copy(sensors = m.sensorList) }
            m.hasRadarData() -> update { copy(radar = m.radarData) }
            m.hasRideEvent() -> onRideEvent(m.rideEvent)
        }
    }

    private fun update(f: State.() -> State) {
        state = state.f()
        onChange(state)
    }

    companion object {
        /** Hello 里声明的码表侧功能：手机这边实现了的（PROTOCOL §9）。手机专用的 64、65 由调用方按能力加 */
        val FEATURES = listOf(
            Feature.FEATURE_TIME_SYNC, Feature.FEATURE_SETTINGS, Feature.FEATURE_SENSORS, Feature.FEATURE_VOICE_CLIP,
            Feature.FEATURE_RADAR, Feature.FEATURE_RIDE_EVENTS, Feature.FEATURE_SHIFT_ADVICE, Feature.FEATURE_LIGHT_EDGE,
        )
        /** ANDROID 第 3 节：不小于 DeviceMsg_size 2236（§5） */
        const val MAX_MESSAGE = 8192
    }
}

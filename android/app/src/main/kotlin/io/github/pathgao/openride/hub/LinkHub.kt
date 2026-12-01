package io.github.pathgao.openride.hub

import android.content.Context
import android.os.SystemClock
import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.voice.EncodedClip
import io.github.pathgao.openride.core.voice.VoiceClips
import io.github.pathgao.openride.core.voice.VoiceRelay
import io.github.pathgao.openride.link.SensorCommand
import io.github.pathgao.openride.link.Settings
import io.github.pathgao.openride.voice.AndroidTts
import io.github.pathgao.openride.voice.OpusEncoder
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

/**
 * 进程内唯一的链路持有者（ANDROID K3）。[LinkClient]、[VoiceRelay] 和传输层都只在 [dispatcher] 这一条串行队列上跑，
 * 界面只读 [state]，命令经 [scope] 投进来。M3 起由前台服务 LinkService 持有，连真码表用 BleTransport；现在只有演示码表。
 */
object LinkHub {
    val dispatcher = Dispatchers.Default.limitedParallelism(1)
    private val scope = CoroutineScope(SupervisorJob() + dispatcher)

    private val _state = MutableStateFlow(LinkClient.State())
    val state: StateFlow<LinkClient.State> = _state
    /** 语音试听的结果文字（演示码表收到了什么），界面显示 */
    private val _voiceNote = MutableStateFlow<String?>(null)
    val voiceNote: StateFlow<String?> = _voiceNote

    private var client: LinkClient? = null
    private var relay: VoiceRelay? = null
    private var pump: Job? = null

    val demoAvailable by lazy { createDemo { 0 } != null }

    /** App 启动时调一次：建 TTS。没连码表时导航语音由手机自己念 */
    fun init(ctx: Context) = scope.launch {
        if (relay != null) return@launch
        val app = ctx.applicationContext
        relay = VoiceRelay(AndroidTts(app) { f -> scope.launch { f() } }, object : VoiceRelay.Out {
            override fun enabled() = client?.voiceEnabled() ?: true
            override fun encoder() = client?.voiceEncoder()
            override fun send(clip: EncodedClip) { client?.sendVoice(clip) }
        })
    }

    /** 连演示码表。已连着就不重复建 */
    fun startDemo(ctx: Context) = scope.launch {
        if (client != null) return@launch
        val demo = createDemo(SystemClock::elapsedRealtime) ?: return@launch
        val c = LinkClient(appVersion(ctx), demo.transport, SystemClock::elapsedRealtime,
            encoders = listOfNotNull(OpusEncoder.createIfAvailable(), VoiceClips.adpcm), onChange = { _state.value = it })
        client = c
        demo.transport.connect(0)
        pump = scope.launch {
            while (isActive) {
                demo.pump()
                demo.lastVoice()?.let { _voiceNote.value = it }
                delay(PUMP_MS)
            }
        }
    }

    /** 断开演示码表，回到没连码表的状态 */
    fun stopDemo() = scope.launch {
        pump?.cancel(); pump = null
        client = null
        _state.value = LinkClient.State()
        _voiceNote.value = null
    }

    fun setSettings(changes: Settings) = scope.launch { client?.setSettings(changes) }

    fun sensorCommand(cmd: SensorCommand) = scope.launch { client?.sensorCommand(cmd) }

    /** 导航播报文字的唯一入口：高德的播报回调（full 变体，AmapVoice）和设置页的试听都走这里 */
    fun navText(text: String) = scope.launch { relay?.onNavText(text) }

    private fun appVersion(ctx: Context) =
        runCatching { ctx.packageManager.getPackageInfo(ctx.packageName, 0).versionName }.getOrNull() ?: "?"

    private const val PUMP_MS = 20L
}

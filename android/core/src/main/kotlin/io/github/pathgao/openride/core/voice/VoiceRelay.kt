package io.github.pathgao.openride.core.voice

/**
 * ANDROID 6.7 导航语音：播报文字 → 合成 → 编码 → 发码表；码表收不了语音时手机自己念。
 * 单线程使用：[onNavText] 和合成回调都在链路线程上调。
 *
 * 只有一个状态：最新播报的代号 [gen]。合成是异步的，结果回来时代号不是最新的就丢（L3）：
 * 新播报取代旧播报，旧的晚到不能盖过新的。已经发出去一半的旧片段由 [Out.send] 撤回（LinkClient.sendVoice）。
 */
class VoiceRelay(private val synth: Synth, private val out: Out) {
    interface Synth {
        /** 合成成 16 kHz 单声道 PCM，失败给 null。[done] 可以在任意时刻回调，但只回调一次 */
        fun synthesize(text: String, done: (ShortArray?) -> Unit)
        /** 手机自己念出来 */
        fun speak(text: String)
    }

    interface Out {
        /** Settings.voice_prompts；没连过码表时为 true */
        fun enabled(): Boolean
        /** 码表此刻能收语音时给出编码器（已按 audio_codecs 选好），否则 null */
        fun encoder(): VoiceEncoder?
        fun send(clip: EncodedClip)
    }

    private var gen = 0

    fun onNavText(text: String) {
        if (text.isBlank() || !out.enabled()) return
        val g = ++gen
        if (out.encoder() == null) return synth.speak(text)
        synth.synthesize(text) { pcm ->
            if (g != gen) return@synthesize
            // 合成期间码表可能断开或关了语音，按回来时的状态再判一次
            if (!out.enabled()) return@synthesize
            // 合成或编码出空的（引擎没出声、编码器没出包）也算失败，否则码表收到一段静音
            val clip = out.encoder()?.let { e -> pcm?.takeIf { it.isNotEmpty() }?.let { e.encode(it) } }?.takeIf { it.data.isNotEmpty() }
            if (clip == null) synth.speak(text) else out.send(clip)
        }
    }
}

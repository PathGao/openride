package io.github.pathgao.openride.voice

import android.content.Context
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import io.github.pathgao.openride.core.voice.VoiceRelay
import io.github.pathgao.openride.core.voice.Wav
import java.io.File
import java.util.Locale
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicInteger

/**
 * ANDROID 6.7 第 2 步：系统 TTS 合成成 WAV 文件，读回成 16 kHz PCM。
 * TTS 的回调在它自己的线程上，结果经 [post] 交回链路线程（VoiceRelay 单线程）。
 * 国产系统默认引擎能否说中文、能否离线没核（A27）；引擎没就绪或不支持中文时合成失败，VoiceRelay 退到手机自己念。
 */
class AndroidTts(ctx: Context, private val post: (() -> Unit) -> Unit) : VoiceRelay.Synth {
    private val dir = File(ctx.cacheDir, "tts").apply { mkdirs() }
    private val pending = ConcurrentHashMap<String, (ShortArray?) -> Unit>()
    private val ids = AtomicInteger()
    @Volatile private var ready = false

    private lateinit var tts: TextToSpeech

    init {
        tts = TextToSpeech(ctx.applicationContext) { status ->
            ready = status == TextToSpeech.SUCCESS && tts.setLanguage(Locale.SIMPLIFIED_CHINESE) >= TextToSpeech.LANG_AVAILABLE
        }
        tts.setOnUtteranceProgressListener(object : UtteranceProgressListener() {
            override fun onStart(id: String) {}
            override fun onDone(id: String) = finish(id, ok = true)
            @Deprecated("API 21 起有带错误码的重载") override fun onError(id: String) = finish(id, ok = false)
            override fun onError(id: String, code: Int) = finish(id, ok = false)
        })
    }

    override fun synthesize(text: String, done: (ShortArray?) -> Unit) {
        if (!ready) return done(null)
        val id = "clip-${ids.incrementAndGet()}"
        pending[id] = done
        if (tts.synthesizeToFile(text, null, File(dir, "$id.wav"), id) != TextToSpeech.SUCCESS) finish(id, ok = false)
    }

    override fun speak(text: String) {
        if (ready) tts.speak(text, TextToSpeech.QUEUE_FLUSH, null, "speak")
    }

    private fun finish(id: String, ok: Boolean) {
        val done = pending.remove(id) ?: return
        val f = File(dir, "$id.wav")
        val pcm = if (ok) runCatching { Wav.toPcm16k(f.readBytes()) }.getOrNull() else null
        f.delete()
        post { done(pcm) }
    }
}

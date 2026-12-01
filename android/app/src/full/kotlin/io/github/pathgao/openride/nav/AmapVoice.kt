package io.github.pathgao.openride.nav

import com.amap.api.navi.AMapNavi
import com.amap.api.navi.AMapNaviListener
import com.amap.api.navi.SimpleNaviListener

/**
 * ANDROID 6.7 第 1 步：高德导航只给播报文字，自己不出声，文字交给 VoiceRelay（经 LinkHub.navText）。
 * 接口名已在 11.3.100 的 jar 里核对（javap，2026-12-01）：AMapNaviListener.onGetNavigationText(int 类型, String)、
 * AMapNavi.setUseInnerVoice(boolean, boolean)。jar 里没有参数名，这次没查到 Javadoc；两个参数推测是「用内置语音」
 * 「仍回调文字」，要在模拟导航上实测：不出声且照样收到文字（A26）。M4 的 NavEngine 建好 AMapNavi 后调它。
 */
fun attachVoice(navi: AMapNavi, onText: (String) -> Unit): AMapNaviListener {
    navi.setUseInnerVoice(false, true)
    val l = object : SimpleNaviListener() {
        override fun onGetNavigationText(type: Int, text: String?) { if (!text.isNullOrBlank()) onText(text) }
    }
    navi.addAMapNaviListener(l)
    return l
}

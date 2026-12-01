package io.github.pathgao.openride.hub

import io.github.pathgao.openride.core.link.LinkClient

/**
 * 演示码表：debug 包里是内存中的假码表（core 的 FakeDevice），没有开发板时也能在模拟器上走通设置页和语音；
 * release 包里没有（[createDemo] 返回 null）。
 */
interface Demo {
    val transport: LinkClient.Transport
    /** 定时调用：搬分片、跑定时器 */
    fun pump()
    /** 码表最近收齐的一段语音，给界面显示 */
    fun lastVoice(): String?
}

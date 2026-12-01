package io.github.pathgao.openride.core.link

/**
 * 内存里的「GATT」：把手机的写入交给 [FakeDevice]，把它的通知交回手机，连接、加密、订阅一步完成。
 * 测试和 debug 包的演示码表共用。单线程，调用方定时调 [pump]。
 */
class FakeTransport(val dev: FakeDevice, private val clock: () -> Long) : LinkClient.Transport {
    lateinit var link: PhoneLink
        private set
    var connected = false
        private set
    private var connectAt: Long? = null

    override fun attach(link: PhoneLink) { this.link = link }
    override fun kick() {}
    override fun connect(delayMs: Long) { connectAt = clock() + delayMs }
    override fun disconnect() { if (connected) drop() }

    /** 链路断开，如码表走远、关机 */
    fun drop() {
        connected = false
        dev.disconnect()
        link.onTransport(Session.Event.DISCONNECTED)
    }

    /** 到点就连上；两端来回搬分片直到都没东西可发；再跑一次两端的定时器。 */
    fun pump() {
        connectAt?.let {
            if (!connected && clock() >= it) {
                connectAt = null; connected = true
                link.onTransport(Session.Event.CONNECTED); link.onMtu(dev.mtu)
                link.onTransport(Session.Event.SECURED); link.onTransport(Session.Event.SUBSCRIBED)
            }
        }
        var moved = true
        while (moved && connected) {
            moved = false
            link.nextWrite()?.let { dev.onWrite(it.bytes); moved = true }
            if (connected) dev.nextNotify()?.let { link.onNotify(it); moved = true }
        }
        link.tick(); dev.tick()
    }
}

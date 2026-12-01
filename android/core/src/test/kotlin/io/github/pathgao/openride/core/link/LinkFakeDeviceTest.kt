package io.github.pathgao.openride.core.link

import com.google.protobuf.ByteString
import io.github.pathgao.openride.core.xfer.Receiver
import io.github.pathgao.openride.core.xfer.Sender
import io.github.pathgao.openride.core.xfer.Sink
import io.github.pathgao.openride.link.DeviceMsg
import io.github.pathgao.openride.link.DeviceStatus
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.Hello
import io.github.pathgao.openride.link.LinkVersion
import io.github.pathgao.openride.link.MapFrameMeta
import io.github.pathgao.openride.link.PhoneMsg
import io.github.pathgao.openride.link.Platform
import io.github.pathgao.openride.link.ResultCode
import io.github.pathgao.openride.link.TimeSync
import io.github.pathgao.openride.link.TransferBegin
import io.github.pathgao.openride.link.TransferKind
import java.security.MessageDigest
import java.util.zip.CRC32
import kotlin.random.Random
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** 手机消息层对假码表跑完整流程，不经 BLE（ANDROID 第 16 节「假码表」行）。 */
class LinkFakeDeviceTest {
    private var now = 0L
    private val dev = FakeDevice { now }
    private var connected = false
    /** 断开请求后传输层不报断开（BLE 里 close() 掉的 gatt 不再回调） */
    private var silentDisconnect = false
    private var connectAt: Long? = null
    private val states = ArrayList<Pair<Session.State, Session.Notice?>>()
    private val pushes = ArrayList<DeviceMsg>()

    private val hello = Hello.newBuilder().setLinkVersion(LinkVersion.LINK_VERSION_1_VALUE).setPlatform(Platform.PLATFORM_ANDROID)
        .setAppVersion("test").addFeatures(Feature.FEATURE_PHONE_MAP_PROVIDER).setMaxMessage(8192).build()

    private val io = object : PhoneLink.Io {
        override fun kick() {}
        override fun connect(delayMs: Long) { connectAt = now + delayMs }
        override fun disconnect() { if (connected && !silentDisconnect) drop() }
        override fun onState(state: Session.State, notice: Session.Notice?) { states += state to notice }
        override fun onPush(msg: DeviceMsg) { pushes += msg }
        override fun onUnreachable(state: Session.State, event: Session.Event) = error("不可达：$state × $event")
    }
    private var phone = PhoneLink(hello, io) { now }

    private fun link() {
        connected = true; connectAt = null
        phone.onTransport(Session.Event.CONNECTED); phone.onMtu(dev.mtu)
        phone.onTransport(Session.Event.SECURED); phone.onTransport(Session.Event.SUBSCRIBED)
    }

    private fun drop() {
        connected = false
        dev.disconnect(); phone.onTransport(Session.Event.DISCONNECTED)
    }

    /** 两端来回搬分片，直到都没东西可发；再推进 [ms] 毫秒的时钟，每 50 ms 跑一次定时器。 */
    private fun run(ms: Long = 0) {
        val end = now + ms
        while (true) {
            var moved = true
            while (moved && connected) {
                moved = false
                phone.nextWrite()?.let { dev.onWrite(it.bytes); moved = true }
                if (connected) dev.nextNotify()?.let { phone.onNotify(it); moved = true }
            }
            if (now >= end) break
            now += 50
            connectAt?.let { if (now >= it && !connected) link() }
            phone.tick(); dev.tick()
        }
    }

    private fun ready() { link(); run(); assertEquals(Session.State.READY, phone.session.state) }

    private fun sha(b: ByteArray) = ByteString.copyFrom(MessageDigest.getInstance("SHA-256").digest(b))

    @Test fun connectsAndGetsInitialPushes() {
        ready()
        assertEquals(1, dev.inbox.first().req)
        assertTrue(dev.inbox.first().hasHello())
        assertEquals(240, phone.device!!.displayWidth)
        assertTrue(pushes.any { it.hasDeviceStatus() } && pushes.any { it.hasRouteRequest() })
    }

    @Test fun requestGetsReply() {
        ready()
        var got: DeviceMsg? = null
        phone.request(PhoneMsg.newBuilder().setTimeSync(TimeSync.newBuilder().setUtcMs(1)).build()) { got = it }
        run()
        assertEquals(ResultCode.RESULT_OK, got!!.result.code)
    }

    @Test fun helloUnansweredDisconnectsAfterThreeTriesAndBacksOff() {
        dev.answerHello = false
        link(); run(9_000)
        assertEquals(3, dev.inbox.count { it.hasHello() })
        assertEquals(Session.State.DISCONNECTED, phone.session.state)
        assertEquals(1_000L, phone.session.backoffMs)
    }

    @Test fun busyDeviceTellsUserAndRetriesAfter30s() {
        dev.helloCode = ResultCode.RESULT_BUSY
        link(); run()
        assertEquals(Session.State.DISCONNECTED to Session.Notice.DEVICE_BUSY, states.last())
        assertEquals(30_000L, connectAt)
    }

    @Test fun otaOnlySendsOnlyUpgradeMessages() {
        dev.helloCode = ResultCode.RESULT_INCOMPATIBLE
        link(); run()
        assertEquals(Session.State.OTA_ONLY to Session.Notice.INCOMPATIBLE, states.last())
        var got: DeviceMsg? = DeviceMsg.getDefaultInstance()
        phone.request(PhoneMsg.newBuilder().setTimeSync(TimeSync.newBuilder().setUtcMs(1)).build()) { got = it }
        phone.send(PhoneMsg.newBuilder().setTimeSync(TimeSync.newBuilder().setUtcMs(1)).build())
        val data = Random(9).nextBytes(1_000)
        fun begin(kind: TransferKind) = TransferBegin.newBuilder().setKind(kind).setSha256(sha(data)).build()
        assertEquals(0, phone.upload(begin(TransferKind.TRANSFER_VECTOR_PACK), data) {})
        val before = dev.inbox.size
        run()
        assertNull(got)
        assertEquals(before, dev.inbox.size)
        var end: Sender? = null
        assertTrue(phone.upload(begin(TransferKind.TRANSFER_FIRMWARE), data) { end = it } != 0)
        run(1_000)
        assertEquals(Sender.State.DONE, end!!.state)
    }

    @Test fun uploadVectorPackWithSmallMtu() {
        dev.mtu = 23
        ready()
        val data = Random(1).nextBytes(20_000)
        var end: Sender? = null
        phone.upload(TransferBegin.newBuilder().setKind(TransferKind.TRANSFER_VECTOR_PACK).setName("cn-test").setSha256(sha(data)).build(), data) { end = it }
        run(10_000)
        assertEquals(Sender.State.DONE, end!!.state, "${end!!.reason} ${dev.inbox.takeLast(5)}")
        assertContentEquals(data, dev.completed.single().second)
        assertEquals(0, phone.fragmentErrors + dev.rx.errors)
    }

    @Test fun disconnectMidUploadResumesFromDeviceOffset() {
        ready()
        val data = Random(2).nextBytes(50_000)
        val begin = TransferBegin.newBuilder().setKind(TransferKind.TRANSFER_FIRMWARE).setSha256(sha(data)).build()
        var first: Sender? = null
        phone.upload(begin, data) { first = it }
        repeat(30) { phone.nextWrite()?.let { dev.onWrite(it.bytes) }; dev.nextNotify()?.let(phone::onNotify) }
        drop()
        assertEquals(Sender.State.FAILED, first!!.state)
        run(2_000)   // 1 s 后自动重连
        assertEquals(Session.State.READY, phone.session.state)
        var second: Sender? = null
        phone.upload(begin, data) { second = it }
        run(10_000)
        assertEquals(Sender.State.DONE, second!!.state)
        val chunkOffsets = dev.inbox.filter { it.hasTransferChunk() }.map { it.transferChunk.offset }
        assertEquals(1, chunkOffsets.count { it == 0 }, "续传又从 0 开始了")
        assertContentEquals(data, dev.completed.single().second)
    }

    @Test fun usbModeCancelsUploadThenResumes() {
        ready()
        val data = Random(3).nextBytes(30_000)
        val begin = TransferBegin.newBuilder().setKind(TransferKind.TRANSFER_VECTOR_PACK).setName("p").setSha256(sha(data)).build()
        var first: Sender? = null
        phone.upload(begin, data) { first = it }
        repeat(20) { phone.nextWrite()?.let { dev.onWrite(it.bytes) }; dev.nextNotify()?.let(phone::onNotify) }
        dev.enterUsbMode(); run()
        assertEquals(Sender.State.CANCELLED, first!!.state)
        assertEquals(ResultCode.RESULT_STORAGE_BUSY, first!!.reason)
        var second: Sender? = null
        phone.upload(begin, data) { second = it }
        run(10_000)
        assertEquals(Sender.State.DONE, second!!.state)
        assertContentEquals(data, dev.completed.single().second)
    }

    @Test fun newMapFrameReplacesOldOneAndControlOvertakesChunks() {
        ready()
        fun frame(seed: Int): Pair<TransferBegin, ByteArray> {
            val d = Random(seed).nextBytes(40_000)
            return TransferBegin.newBuilder().setKind(TransferKind.TRANSFER_MAP_FRAME)
                .setCrc32(CRC32().apply { update(d) }.value.toInt())
                .setMapFrame(MapFrameMeta.newBuilder().setFrameId(seed)).build() to d
        }
        val (b1, d1) = frame(1)
        val (b2, d2) = frame(2)
        var e1: Sender? = null; var e2: Sender? = null
        val id1 = phone.upload(b1, d1) { e1 = it }
        repeat(10) { phone.nextWrite()?.let { dev.onWrite(it.bytes) }; dev.nextNotify()?.let(phone::onNotify) }
        phone.cancel(id1)
        phone.send(PhoneMsg.newBuilder().setTimeSync(TimeSync.getDefaultInstance()).build())
        phone.upload(b2, d2) { e2 = it }
        // 取消后队列里不再有旧帧的块，控制消息排在新帧块前面
        val writes = List(3) { phone.nextWrite()!!.bytes }
        val next = writes.map { PhoneMsg.parseFrom(it.copyOfRange(1, it.size)) }
        assertTrue(next[0].hasTransferCancel() && next[1].hasTimeSync() && next[2].hasTransferBegin())
        writes.forEach(dev::onWrite)
        run(10_000)
        assertEquals(Sender.State.CANCELLED, e1!!.state)
        assertEquals(Sender.State.DONE, e2!!.state)
        assertContentEquals(d2, dev.completed.single().second)
    }

    @Test fun downloadRideFit() {
        ready()
        val fit = Random(4).nextBytes(30_000)
        dev.files["2026-11-30-081502"] = fit
        val got = ByteArray(fit.size)
        var end: Receiver? = null
        phone.download(TransferKind.TRANSFER_RIDE_FIT, "2026-11-30-081502", { b ->
            assertEquals(fit.size, b.totalSize)
            object : Sink {
                override fun write(offset: Int, data: ByteArray) { data.copyInto(got, offset) }
                override fun verify() = if (sha(got) == b.sha256) ResultCode.RESULT_OK else ResultCode.RESULT_CHECKSUM
            } to 0
        }) { end = it }
        run(10_000)
        assertEquals(Receiver.State.DONE, end!!.state)
        assertContentEquals(fit, got)
    }

    @Test fun downloadOfMissingRideFails() {
        ready()
        var called = false
        var end: Receiver? = Receiver(0, 0, 0, object : Sink {
            override fun write(offset: Int, data: ByteArray) {}
            override fun verify() = ResultCode.RESULT_OK
        }, 0)
        phone.download(TransferKind.TRANSFER_RIDE_FIT, "nope", { null }) { called = true; end = it }
        run()
        assertTrue(called); assertNull(end)
    }

    @Test fun appRestartOnLiveLinkSendsHelloAgain() {
        ready()
        dev.push(DeviceMsg.newBuilder().setDeviceStatus(DeviceStatus.getDefaultInstance()).build())
        run()
        // 新进程：新的 PhoneLink 从 DISCONNECTED 开始，链路仍在，码表的分片序号不归零
        phone = PhoneLink(hello, io) { now }
        link(); run()
        assertEquals(Session.State.READY, phone.session.state)
        assertEquals(0, phone.fragmentErrors)
        assertNotNull(phone.device)
    }

    @Test fun sessionDropClearsConnectionStateWithoutTransportCallback() {
        dev.answerHello = false
        silentDisconnect = true
        link(); run(9_000)
        assertEquals(Session.State.DISCONNECTED, phone.session.state)
        connected = false; dev.disconnect()
        link()
        // §10.4：新连接的分片序号从 0 开始，旧连接的 Hello 不留在队列里
        val first = phone.nextWrite()!!.bytes
        assertEquals(0, first[0].toInt() and Fragments.SEQ_MASK)
        assertEquals(1, PhoneMsg.parseFrom(first.copyOfRange(1, first.size)).req)
        assertNull(phone.nextWrite())
    }

    @Test fun repeatedDownloadBeginGetsReadyAgain() {
        for (echoReq in listOf(true, false)) {
            dev.inbox.clear()
            ready()
            val fit = Random(5).nextBytes(20_000)
            dev.files["r"] = fit
            val got = ByteArray(fit.size)
            var end: Receiver? = null
            phone.download(TransferKind.TRANSFER_RIDE_FIT, "r", { object : Sink {
                override fun write(offset: Int, data: ByteArray) { data.copyInto(got, offset) }
                override fun verify() = ResultCode.RESULT_OK
            } to 0 }) { end = it }
            while (dev.inbox.none { it.hasTransferReady() }) {
                phone.nextWrite()?.let { dev.onWrite(it.bytes) }; dev.nextNotify()?.let(phone::onNotify)
            }
            val id = dev.inbox.first { it.hasTransferReady() }.transferReady.xferId
            val req = if (echoReq) dev.inbox.first { it.hasDownloadRequest() }.req else 0
            dev.push(DeviceMsg.newBuilder().setReq(req).setTransferBegin(TransferBegin.newBuilder().setXferId(id)
                .setKind(TransferKind.TRANSFER_RIDE_FIT).setTotalSize(fit.size)).build())
            run(10_000)
            assertEquals(2, dev.inbox.count { it.hasTransferReady() }, "echoReq=$echoReq")
            assertTrue(dev.inbox.none { it.hasTransferCancel() }, "echoReq=$echoReq")
            assertEquals(Receiver.State.DONE, end!!.state)
            assertContentEquals(fit, got)
            drop()
        }
    }

    @Test fun requestsFailOnDisconnect() {
        ready()
        var got: DeviceMsg? = DeviceMsg.getDefaultInstance()
        phone.request(PhoneMsg.newBuilder().setTimeSync(TimeSync.getDefaultInstance()).build()) { got = it }
        drop()
        assertNull(got)
    }
}

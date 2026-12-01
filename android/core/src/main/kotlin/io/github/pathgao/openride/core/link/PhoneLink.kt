package io.github.pathgao.openride.core.link

import io.github.pathgao.openride.core.xfer.Receiver
import io.github.pathgao.openride.core.xfer.Sender
import io.github.pathgao.openride.core.xfer.Sink
import io.github.pathgao.openride.link.DeviceHello
import io.github.pathgao.openride.link.DeviceMsg
import io.github.pathgao.openride.link.DownloadRequest
import io.github.pathgao.openride.link.Hello
import io.github.pathgao.openride.link.PhoneMsg
import io.github.pathgao.openride.link.ResultCode
import io.github.pathgao.openride.link.TransferAck
import io.github.pathgao.openride.link.TransferBegin
import io.github.pathgao.openride.link.TransferCancel
import io.github.pathgao.openride.link.TransferChunk
import io.github.pathgao.openride.link.TransferDone
import io.github.pathgao.openride.link.TransferEnd
import io.github.pathgao.openride.link.TransferKind
import io.github.pathgao.openride.link.TransferReady
import com.google.protobuf.ByteString

/**
 * 手机侧消息层（PROTOCOL §5–§11），不碰 Android API（ANDROID K4）。
 * 传输层（BLE 或测试里的假码表）报事件、喂收到的分片、在 GATT 空闲时取 [nextWrite]。
 * 所有方法必须在同一个线程（或同一个串行协程）里调用；时间只来自 [clock]。
 */
class PhoneLink(
    private val hello: Hello,
    private val io: Io,
    private val clock: () -> Long,
) {
    interface Io {
        /** 有分片可写了，传输层空闲时调 [nextWrite] */
        fun kick()
        fun connect(delayMs: Long)
        fun disconnect()
        fun onState(state: Session.State, notice: Session.Notice?) {}
        /** 码表主动推送，以及不对应任何请求、传输的消息 */
        fun onPush(msg: DeviceMsg) {}
        fun onUnreachable(state: Session.State, event: Session.Event) {}
    }

    class Write(val bytes: ByteArray, val withResponse: Boolean)

    private class Upload(val begin: PhoneMsg, val data: ByteArray, val lane: Lane, val sender: Sender, val onEnd: (Sender) -> Unit)
    private class Download(val receiver: Receiver, val onEnd: (Receiver) -> Unit)

    var session = Session()
        private set
    var device: DeviceHello? = null
        private set
    var mtu = 23
        private set
    var bluetoothOn = true
        set(v) { field = v; if (v && session.state == Session.State.DISCONNECTED) io.connect(0) }
    val fragmentErrors get() = rx.errors

    private val rx = Reassembler(hello.maxMessage)
    private val txq = TxQueue<PhoneMsg>()
    private val frags = ArrayDeque<Write>()
    private var seq = 0
    private val requests = RequestTable<(DeviceMsg?) -> Unit>()
    private var helloSentAt = 0L
    private val uploads = LinkedHashMap<Int, Upload>()
    private val downloads = LinkedHashMap<Int, Download>()
    private var nextXfer = 1

    // ---- 传输层事件 ----

    fun onTransport(e: Session.Event) = apply(e)

    fun onMtu(mtu: Int) { this.mtu = mtu }

    fun onNotify(fragment: ByteArray) {
        val bytes = rx.accept(fragment) ?: return
        val msg = runCatching { DeviceMsg.parseFrom(bytes) }.getOrNull() ?: return
        dispatch(msg)
    }

    fun nextWrite(): Write? {
        if (frags.isEmpty()) {
            val m = txq.poll() ?: return null
            val (list, next) = Fragments.split(m.toByteArray(), mtu, seq)
            seq = next
            list.forEach { frags.addLast(Write(it, m.hasHello())) }
        }
        return frags.removeFirst()
    }

    fun tick() {
        val now = clock()
        if (session.state == Session.State.HELLO_SENT && now - helloSentAt >= Session.HELLO_TIMEOUT_MS) {
            apply(Session.Event.HELLO_TIMEOUT)
        }
        handle(requests.tick(now))
        uploads.values.toList().forEach { u -> emit(u, u.sender.tick(now)) }
        downloads.entries.toList().forEach { (id, d) -> emit(id, d, d.receiver.tick(now)) }
    }

    /** 用户在 NEED_PAIRING 下点了「重新配对」 */
    fun repair() = apply(Session.Event.USER_REPAIR)

    // ---- 给上层的接口 ----

    /** 需要回复的请求（§8）。没连上、OTA_ONLY 下不是升级消息、或失败时 [onReply] 收到 null。 */
    fun request(msg: PhoneMsg, onReply: (DeviceMsg?) -> Unit) {
        if (!canSend(msg)) return onReply(null)
        handle(requests.submit(msg, onReply, clock()))
    }

    /** 不需要回复的消息（req = 0）。 */
    fun send(msg: PhoneMsg, lane: Lane = Lane.CONTROL) {
        if (!canSend(msg)) return
        enqueue(lane, msg.toBuilder().setReq(0).build())
    }

    /**
     * 发一个语音片段的全部 [clips]（§13.13，CONTROL 队列），先撤回还没发出的旧片段。
     * 每条 VoiceClip 只占一个分片，所以不会有发了一半的消息。
     */
    fun replaceVoice(clips: List<PhoneMsg>) {
        if (clips.isEmpty() || !canSend(clips[0])) return
        txq.remove(Lane.CONTROL) { it.hasVoiceClip() }
        clips.forEach { enqueue(Lane.CONTROL, it.toBuilder().setReq(0).build()) }
    }

    /**
     * 发起上传（§11.2）。[begin] 的 xfer_id、req 由这里填。返回 xfer_id；没连上、OTA_ONLY 下不是固件时返回 0。
     * [onEnd] 在终态（DONE、FAILED、CANCELLED）时调一次。
     */
    fun upload(begin: TransferBegin, data: ByteArray, onEnd: (Sender) -> Unit): Int {
        if (!canSend(PhoneMsg.newBuilder().setTransferBegin(begin).build())) return 0
        val id = allocXfer()
        val lane = if (begin.kind == TransferKind.TRANSFER_MAP_FRAME) Lane.MAP_FRAME else Lane.FILE
        val msg = PhoneMsg.newBuilder().setReq(requests.allocate())
            .setTransferBegin(begin.toBuilder().setXferId(id).setTotalSize(data.size)).build()
        val u = Upload(msg, data, lane, Sender(data.size, chunkDataSize(mtu), clock()), onEnd)
        uploads[id] = u
        enqueue(Lane.CONTROL, msg)
        return id
    }

    /** 本地取消一个上传或下载，如新底图帧取代旧帧（§13.4）。 */
    fun cancel(xferId: Int, reason: ResultCode = ResultCode.RESULT_CANCELLED) {
        uploads[xferId]?.let { u ->
            txq.remove(u.lane) { it.hasTransferChunk() && it.transferChunk.xferId == xferId }
            emit(u, u.sender.cancelLocal(reason))
        }
        downloads[xferId]?.let { emit(xferId, it, it.receiver.cancelLocal(reason)) }
    }

    /**
     * 请求下载（§11.2 末段）。码表回 TransferBegin 时用 [sinkFor] 取落盘位置和续传起点（按 sha256，§11.6），
     * 返回 null 表示不接受（回 Cancel）。[onEnd] 在终态时调一次；请求被拒或超时时收到 null。
     */
    fun download(kind: TransferKind, name: String, sinkFor: (TransferBegin) -> Pair<Sink, Int>?, onEnd: (Receiver?) -> Unit) {
        val msg = PhoneMsg.newBuilder().setDownloadRequest(DownloadRequest.newBuilder().setKind(kind).setName(name)).build()
        request(msg) { reply ->
            if (reply == null || !reply.hasTransferBegin()) return@request onEnd(null)
            val b = reply.transferBegin
            val (sink, start) = sinkFor(b) ?: run {
                enqueue(Lane.CONTROL, cancelMsg(b.xferId, ResultCode.RESULT_CANCELLED)); return@request onEnd(null)
            }
            val r = Receiver(b.totalSize, start, RX_WINDOW, sink, clock())
            val d = Download(r, onEnd)
            downloads[b.xferId] = d
            emit(b.xferId, d, r.ready())
        }
    }

    // ---- 内部 ----

    /** 上层发的消息：READY 下都能发；OTA_ONLY 下码表只处理升级要的消息（§9「OTA 通道冻结」、ANDROID 第 3 节），其余不发 */
    private fun canSend(msg: PhoneMsg) = when (session.state) {
        Session.State.READY -> true
        Session.State.OTA_ONLY -> msg.bodyCase in OTA_CHANNEL && (!msg.hasTransferBegin() || msg.transferBegin.kind == TransferKind.TRANSFER_FIRMWARE)
        else -> false
    }

    private fun allocXfer(): Int {
        // §11.1：手机用 1–127 的奇数按顺序循环，跳过还在用的号
        repeat(64) {
            val id = nextXfer
            nextXfer = if (nextXfer >= 127) 1 else nextXfer + 2
            if (id !in uploads && id !in downloads) return id
        }
        error("没有空闲的 xfer_id")
    }

    private fun apply(e: Session.Event) {
        val (next, actions) = Session.step(session, e)
        val changed = next.state != session.state
        session = next
        // 按状态清，不按传输层的断开回调清：Hello 超时、BUSY 时会话先断，回调可能因 close() 不再来（§10.4）
        if (changed && (next.state == Session.State.DISCONNECTED || next.state == Session.State.NEED_PAIRING)) clearConnection()
        var notice: Session.Notice? = null
        actions.forEach { a ->
            when (a) {
                Session.Action.SendHello -> {
                    helloSentAt = clock()
                    enqueue(Lane.CONTROL, PhoneMsg.newBuilder().setReq(requests.allocate()).setHello(hello).build())
                }
                Session.Action.Disconnect -> io.disconnect()
                is Session.Action.Reconnect -> if (bluetoothOn) io.connect(a.delayMs)
                is Session.Action.Tell -> notice = a.notice
                is Session.Action.Unreachable -> io.onUnreachable(a.state, a.event)
            }
        }
        if (changed || notice != null) io.onState(session.state, notice)
    }

    private fun dispatch(m: DeviceMsg) {
        when {
            m.hasDeviceHello() -> {
                if (session.state != Session.State.HELLO_SENT) return io.onPush(m)
                device = m.deviceHello
                when (m.deviceHello.code) {
                    ResultCode.RESULT_OK -> apply(Session.Event.HELLO_OK)
                    ResultCode.RESULT_INCOMPATIBLE -> apply(Session.Event.HELLO_INCOMPATIBLE)
                    ResultCode.RESULT_BUSY -> apply(Session.Event.HELLO_BUSY)
                    else -> {} // 未知结果码：等 Hello 超时重来
                }
            }
            m.hasTransferReady() -> uploads[m.transferReady.xferId]?.let { u ->
                emit(u, u.sender.onReady(m.transferReady.startOffset, m.transferReady.window, clock()))
            }
            m.hasTransferAck() -> {
                val a = m.transferAck
                uploads[a.xferId]?.let { emit(it, it.sender.onAck(a.offset, a.window, a.gap, clock())) }
            }
            m.hasTransferDone() -> uploads[m.transferDone.xferId]?.let { emit(it, it.sender.onDone(m.transferDone.code)) }
            m.hasTransferCancel() -> {
                val c = m.transferCancel
                uploads[c.xferId]?.let { emit(it, it.sender.onPeerCancel(c.reason)) }
                downloads[c.xferId]?.let { it.receiver.onPeerCancel(); emit(c.xferId, it, emptyList()) }
            }
            m.hasTransferChunk() -> {
                val c = m.transferChunk
                downloads[c.xferId]?.let { emit(c.xferId, it, it.receiver.onChunk(c.offset, c.data.toByteArray(), clock())) }
            }
            m.hasTransferEnd() -> downloads[m.transferEnd.xferId]?.let { emit(m.transferEnd.xferId, it, it.receiver.onEnd()) }
            // 码表重发同一个下载的 Begin：重回 Ready（§11.5），不当成新请求的回复或码表自己发起的下载
            m.hasTransferBegin() && m.transferBegin.xferId in downloads ->
                downloads.getValue(m.transferBegin.xferId).let { emit(m.transferBegin.xferId, it, it.receiver.ready()) }
            m.hasResult() && m.req != 0 && uploads.values.any { it.begin.req == m.req } -> {
                val u = uploads.values.first { it.begin.req == m.req }
                emit(u, u.sender.onResultError(m.result.code))
            }
            // 码表自己发起的下载（不是回 DownloadRequest）：v1 不接受（§8）
            m.hasTransferBegin() && m.req == 0 -> enqueue(Lane.CONTROL, cancelMsg(m.transferBegin.xferId, ResultCode.RESULT_UNSUPPORTED))
            m.req != 0 -> handle(requests.onReply(m, clock()))
            else -> io.onPush(m)
        }
    }

    private fun emit(u: Upload, outs: List<Sender.Out>) {
        val id = u.begin.transferBegin.xferId
        outs.forEach { o ->
            when (o) {
                Sender.Out.Begin -> enqueue(Lane.CONTROL, u.begin)
                is Sender.Out.Chunk -> enqueue(u.lane, PhoneMsg.newBuilder().setTransferChunk(
                    TransferChunk.newBuilder().setXferId(id).setOffset(o.offset)
                        .setData(ByteString.copyFrom(u.data, o.offset, o.length))).build())
                // End 和块走同一队列，否则会越过还在排队的块（PROTOCOL §6）
                Sender.Out.End -> enqueue(u.lane, PhoneMsg.newBuilder().setTransferEnd(TransferEnd.newBuilder().setXferId(id)).build())
                is Sender.Out.Cancel -> enqueue(Lane.CONTROL, cancelMsg(id, o.reason))
            }
        }
        if (u.sender.terminal && uploads.remove(id) != null) {
            txq.remove(u.lane) { it.hasTransferChunk() && it.transferChunk.xferId == id }
            u.onEnd(u.sender)
        }
    }

    private fun emit(id: Int, d: Download, outs: List<Receiver.Out>) {
        outs.forEach { o ->
            val b = PhoneMsg.newBuilder()
            when (o) {
                is Receiver.Out.Ready -> b.setTransferReady(TransferReady.newBuilder().setXferId(id).setStartOffset(o.startOffset).setWindow(o.window))
                is Receiver.Out.Ack -> b.setTransferAck(TransferAck.newBuilder().setXferId(id).setOffset(o.offset).setWindow(o.window).setGap(o.gap))
                is Receiver.Out.Done -> b.setTransferDone(TransferDone.newBuilder().setXferId(id).setCode(o.code))
                is Receiver.Out.Cancel -> b.setTransferCancel(TransferCancel.newBuilder().setXferId(id).setReason(o.reason))
            }
            enqueue(Lane.CONTROL, b.build())
        }
        if (d.receiver.terminal && downloads.remove(id) != null) d.onEnd(d.receiver)
    }

    private fun handle(step: RequestTable.Step<(DeviceMsg?) -> Unit>) {
        step.send.forEach { enqueue(Lane.CONTROL, it) }
        step.done.forEach {
            when (it) {
                is RequestTable.Outcome.Reply -> it.tag(it.msg)
                is RequestTable.Outcome.Failed -> it.tag(null)
            }
        }
    }

    private fun enqueue(lane: Lane, msg: PhoneMsg) {
        txq.offer(lane, msg)
        io.kick()
    }

    private fun cancelMsg(id: Int, reason: ResultCode) =
        PhoneMsg.newBuilder().setTransferCancel(TransferCancel.newBuilder().setXferId(id).setReason(reason)).build()

    /** §10.4：断开清掉分片序号、req 计数、队列；传输进终态，可续传的由上层按 sha256 重发。 */
    private fun clearConnection() {
        rx.reset(); seq = 0; txq.clear(); frags.clear(); device = null; mtu = 23
        uploads.values.toList().forEach { u -> u.sender.onDisconnected(); emit(u, emptyList()) }
        downloads.entries.toList().forEach { (id, d) -> d.receiver.onDisconnected(); emit(id, d, emptyList()) }
        handle(RequestTable.Step(done = requests.reset()))
    }

    companion object {
        /** 手机当接收方时给的窗口（§11.3 建议不小于 8 KB） */
        const val RX_WINDOW = 8192

        private val OTA_CHANNEL = setOf(
            PhoneMsg.BodyCase.TRANSFER_BEGIN, PhoneMsg.BodyCase.TRANSFER_CHUNK, PhoneMsg.BodyCase.TRANSFER_END,
            PhoneMsg.BodyCase.TRANSFER_CANCEL, PhoneMsg.BodyCase.OTA_APPLY,
        )
    }
}

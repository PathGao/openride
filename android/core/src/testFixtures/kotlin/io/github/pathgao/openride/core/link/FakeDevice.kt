package io.github.pathgao.openride.core.link

import com.google.protobuf.ByteString
import io.github.pathgao.openride.core.xfer.Receiver
import io.github.pathgao.openride.core.xfer.Sender
import io.github.pathgao.openride.core.xfer.Sink
import io.github.pathgao.openride.link.DeviceHello
import io.github.pathgao.openride.link.DeviceMsg
import io.github.pathgao.openride.link.AudioCodec
import io.github.pathgao.openride.link.DeviceStatus
import io.github.pathgao.openride.link.Feature
import io.github.pathgao.openride.link.LinkVersion
import io.github.pathgao.openride.link.PhoneMsg
import io.github.pathgao.openride.link.Result
import io.github.pathgao.openride.link.ResultCode
import io.github.pathgao.openride.link.RouteRequest
import io.github.pathgao.openride.link.Sensor
import io.github.pathgao.openride.link.SensorAction
import io.github.pathgao.openride.link.SensorList
import io.github.pathgao.openride.link.Settings
import io.github.pathgao.openride.link.TransferAck
import io.github.pathgao.openride.link.TransferBegin
import io.github.pathgao.openride.link.TransferCancel
import io.github.pathgao.openride.link.TransferChunk
import io.github.pathgao.openride.link.TransferDone
import io.github.pathgao.openride.link.TransferEnd
import io.github.pathgao.openride.link.TransferKind
import io.github.pathgao.openride.link.TransferReady
import io.github.pathgao.openride.link.VoiceClip
import java.security.MessageDigest
import java.util.zip.CRC32

/**
 * 假码表（ANDROID 第 16 节）：在消息层实现码表侧会话回复、传输收发，不经 BLE。
 * 用的是和手机同一套分片、Sender、Receiver，所以也顺带测了两端对称的部分。
 */
class FakeDevice(private val clock: () -> Long) {
    var mtu = 247
    var helloCode = ResultCode.RESULT_OK
    var answerHello = true
    var features = listOf(Feature.FEATURE_TIME_SYNC, Feature.FEATURE_NAV, Feature.FEATURE_MAP_RASTER,
        Feature.FEATURE_COMPRESSION_LZ4, Feature.FEATURE_RIDES, Feature.FEATURE_SETTINGS, Feature.FEATURE_OTA,
        Feature.FEATURE_SENSORS, Feature.FEATURE_VOICE_CLIP, Feature.FEATURE_RADAR, Feature.FEATURE_RIDE_EVENTS,
        Feature.FEATURE_SHIFT_ADVICE, Feature.FEATURE_LIGHT_EDGE)
    var audioCodecs = listOf(AudioCodec.AUDIO_OPUS, AudioCodec.AUDIO_IMA_ADPCM)
    /** 码表持有的设置（§13.9），[editOnDevice] 模拟码表菜单改设置 */
    var settings: Settings = Settings.newBuilder().setRevision(1).setVoicePrompts(true).setSound(true).setVolumePercent(70).build()
        private set
    /** 扫描时「搜到」的传感器，配对后进 [paired] */
    val nearby = ArrayList<Sensor>()
    val paired = ArrayList<Sensor>()
    /** 收齐的语音片段（§13.13 码表侧接收表）：seq 0 那条（不含 data）和拼好的数据 */
    val voiceClips = ArrayList<Pair<VoiceClip, ByteArray>>()
    /** 可下载的文件，键为 TransferBegin.name（RIDE_FIT 是 ride_id） */
    val files = HashMap<String, ByteArray>()
    /** 收完并校验通过的上传，按到达顺序 */
    val completed = ArrayList<Pair<TransferBegin, ByteArray>>()
    /** 收到的全部消息 */
    val inbox = ArrayList<PhoneMsg>()
    val rx = Reassembler(8192)
    /** 每个 sha256 已收的部分，断开后保留（§11.6） */
    private val parts = HashMap<ByteString, Part>()
    private val receivers = HashMap<Int, Pair<TransferBegin, Receiver>>()
    private val senders = HashMap<Int, Pair<TransferBegin, Sender>>()
    private val txq = TxQueue<DeviceMsg>()
    private val notes = ArrayDeque<ByteArray>()
    private var seq = 0
    private var nextXfer = 2
    private var voiceHead: VoiceClip? = null
    private var voiceNext = 0
    private val voiceBuf = java.io.ByteArrayOutputStream()

    private class Part(size: Int) {
        val data = ByteArray(size)
        var received = 0
    }

    /** 断开：§10.4 清每连接状态，传输进终态，已收部分保留。 */
    fun disconnect() {
        rx.reset(); seq = 0; txq.clear(); notes.clear(); voiceHead = null
        receivers.values.forEach { it.second.onDisconnected() }; receivers.clear()
        senders.values.forEach { it.second.onDisconnected() }; senders.clear()
    }

    fun onWrite(fragment: ByteArray) {
        val bytes = rx.accept(fragment) ?: return
        handle(PhoneMsg.parseFrom(bytes))
    }

    fun nextNotify(): ByteArray? {
        if (notes.isEmpty()) {
            val m = txq.poll() ?: return null
            val (list, next) = Fragments.split(m.toByteArray(), mtu, seq)
            seq = next; notes.addAll(list)
        }
        return notes.removeFirst()
    }

    /** 码表菜单改设置：revision 加 1 并主动推送 */
    fun editOnDevice(f: Settings.Builder.() -> Unit) {
        settings = settings.toBuilder().apply(f).setRevision(settings.revision + 1).build()
        push(msg { setSettings(this@FakeDevice.settings) })
    }

    fun push(msg: DeviceMsg) = txq.offer(if (msg.hasTransferChunk() || msg.hasTransferEnd()) Lane.FILE else Lane.CONTROL, msg)

    /** U 盘模式：取消进行中的落盘传输（§11.6） */
    fun enterUsbMode() {
        receivers.entries.filter { it.value.first.kind != TransferKind.TRANSFER_MAP_FRAME }.forEach { (id, p) ->
            p.second.cancelLocal(ResultCode.RESULT_STORAGE_BUSY)
            push(msg { setTransferCancel(TransferCancel.newBuilder().setXferId(id).setReason(ResultCode.RESULT_STORAGE_BUSY)) })
            receivers.remove(id)
        }
    }

    fun tick() {
        val now = clock()
        receivers.entries.toList().forEach { (id, p) -> out(id, p.second, p.second.tick(now)) }
        senders.entries.toList().forEach { (id, p) -> out(id, p, p.second.tick(now)) }
    }

    private fun handle(m: PhoneMsg) {
        inbox += m
        when {
            m.hasHello() -> if (answerHello) {
                push(msg(m.req) {
                    setDeviceHello(DeviceHello.newBuilder().setLinkVersion(LinkVersion.LINK_VERSION_1_VALUE)
                        .setMinLinkVersion(1).setFwVersion("fw-v0.0.0-fake").addAllFeatures(features)
                        .setMaxMessage(8192).setDisplayWidth(240).setDisplayHeight(320)
                        .setMapFrameMaxBytes(524_288).addAllAudioCodecs(audioCodecs).setCode(helloCode))
                })
                if (helloCode == ResultCode.RESULT_OK) {
                    push(msg { setDeviceStatus(DeviceStatus.newBuilder().setBatteryPercent(80)) })
                    push(msg { setRouteRequest(RouteRequest.getDefaultInstance()) })
                }
            }
            m.hasTransferBegin() -> begin(m)
            m.hasTransferChunk() -> receivers[m.transferChunk.xferId]?.let { (b, r) ->
                val c = m.transferChunk
                out(c.xferId, r, r.onChunk(c.offset, c.data.toByteArray(), clock()))
            }
            m.hasTransferEnd() -> receivers[m.transferEnd.xferId]?.let { (b, r) ->
                val outs = r.onEnd()
                if (r.state == Receiver.State.DONE) {
                    completed += b to (frames.remove(m.transferEnd.xferId) ?: parts.remove(b.sha256)!!.data)
                }
                out(m.transferEnd.xferId, r, outs)
            }
            m.hasTransferCancel() -> {
                receivers.remove(m.transferCancel.xferId)?.second?.onPeerCancel()
                senders.remove(m.transferCancel.xferId)?.second?.onPeerCancel(m.transferCancel.reason)
            }
            m.hasDownloadRequest() -> {
                val name = m.downloadRequest.name
                val data = files[name] ?: return push(result(m.req, ResultCode.RESULT_NOT_FOUND))
                val id = nextXfer; nextXfer = if (nextXfer >= 126) 2 else nextXfer + 2
                val b = TransferBegin.newBuilder().setXferId(id).setKind(m.downloadRequest.kind).setName(name)
                    .setTotalSize(data.size).setSha256(ByteString.copyFrom(sha256(data))).build()
                senders[id] = b to Sender(data.size, chunkDataSize(mtu), clock())
                push(msg(m.req) { setTransferBegin(b) })
            }
            m.hasTransferReady() -> senders[m.transferReady.xferId]?.let { p ->
                out(m.transferReady.xferId, p, p.second.onReady(m.transferReady.startOffset, m.transferReady.window, clock()))
            }
            m.hasTransferAck() -> senders[m.transferAck.xferId]?.let { p ->
                val a = m.transferAck
                out(a.xferId, p, p.second.onAck(a.offset, a.window, a.gap, clock()))
            }
            m.hasTransferDone() -> senders[m.transferDone.xferId]?.let { p ->
                out(m.transferDone.xferId, p, p.second.onDone(m.transferDone.code))
            }
            m.hasGetSettings() -> push(msg(m.req) { setSettings(this@FakeDevice.settings) })
            m.hasSetSettings() -> {
                if (m.setSettings.baseRevision != settings.revision) {
                    push(result(m.req, ResultCode.RESULT_CONFLICT)); push(msg { setSettings(this@FakeDevice.settings) })
                } else {
                    val c = m.setSettings.changes
                    // 消息字段有值即整体替换（device.proto），mergeFrom 会把 repeated 拼起来
                    val b = settings.toBuilder().mergeFrom(c.toBuilder().clearDrivetrain().clearLightZoneColors().build())
                    if (c.hasDrivetrain()) b.setDrivetrain(c.drivetrain)
                    if (c.hasLightZoneColors()) b.setLightZoneColors(c.lightZoneColors)
                    settings = b.setRevision(settings.revision + 1).build()
                    push(msg(m.req) { setSettings(this@FakeDevice.settings) })
                }
            }
            m.hasSensorCommand() -> {
                val c = m.sensorCommand
                fun same(s: Sensor) = s.transport == c.transport && s.address == c.address && s.antDeviceNumber == c.antDeviceNumber
                when (c.action) {
                    // §8：扫描的开始、停止回 Result，其余回 SensorList
                    SensorAction.SENSOR_SCAN_START -> {
                        push(result(m.req, ResultCode.RESULT_OK))
                        return push(msg { setSensorList(SensorList.newBuilder().setScanning(true).addAllSensors(nearby)) })
                    }
                    SensorAction.SENSOR_SCAN_STOP -> return push(result(m.req, ResultCode.RESULT_OK))
                    SensorAction.SENSOR_PAIR -> nearby.firstOrNull(::same)?.let { s -> paired.removeAll(::same); paired += s.toBuilder().setPaired(true).build() }
                    SensorAction.SENSOR_FORGET -> paired.removeAll(::same)
                    else -> {}
                }
                push(msg(m.req) { setSensorList(SensorList.newBuilder().addAllSensors(paired)) })
            }
            m.hasVoiceClip() -> voice(m.voiceClip)
            m.req != 0 -> push(result(m.req, ResultCode.RESULT_OK))
        }
    }

    private val frames = HashMap<Int, ByteArray>()

    private fun voice(v: VoiceClip) {
        val head = voiceHead
        when {
            v.seq == 0 -> { voiceHead = v.toBuilder().clearData().build(); voiceBuf.reset() }
            head == null -> return
            v.clipId != head.clipId || v.seq != voiceNext -> { voiceHead = null; return }
        }
        voiceNext = v.seq + 1
        voiceBuf.write(v.data.toByteArray())
        val h = voiceHead!!
        if (voiceBuf.size() > 24 * 1024 || h.durationMs > 10_000) { voiceHead = null; return }
        if (v.last) { voiceClips += h to voiceBuf.toByteArray(); voiceHead = null }
    }

    private fun begin(m: PhoneMsg) {
        val b = m.transferBegin
        receivers[b.xferId]?.let { (_, r) -> return out(b.xferId, r, r.ready()) }  // Begin 重发
        if (b.kind == TransferKind.TRANSFER_MAP_FRAME) {
            // 新帧隐式取消旧帧（§11.1）
            receivers.entries.filter { it.value.first.kind == TransferKind.TRANSFER_MAP_FRAME }.map { it.key }
                .forEach { receivers.remove(it)?.second?.onPeerCancel(); frames.remove(it) }
            val buf = ByteArray(b.totalSize)
            frames[b.xferId] = buf
            val sink = object : Sink {
                override fun write(offset: Int, data: ByteArray) { data.copyInto(buf, offset) }
                override fun verify() = if (CRC32().apply { update(buf) }.value.toInt() == b.crc32) ResultCode.RESULT_OK else ResultCode.RESULT_CHECKSUM
            }
            return accept(b, Receiver(b.totalSize, 0, 4096, sink, clock()))
        }
        if (receivers.values.any { it.first.kind != TransferKind.TRANSFER_MAP_FRAME }) return push(result(m.req, ResultCode.RESULT_BUSY))
        val part = parts.getOrPut(b.sha256) { Part(b.totalSize) }
        val sink = object : Sink {
            override fun write(offset: Int, data: ByteArray) { data.copyInto(part.data, offset); part.received = offset + data.size }
            override fun verify() = if (sha256(part.data).contentEquals(b.sha256.toByteArray())) ResultCode.RESULT_OK
                else ResultCode.RESULT_CHECKSUM.also { parts.remove(b.sha256) }
        }
        accept(b, Receiver(b.totalSize, part.received, 4096, sink, clock()))
    }

    private fun accept(b: TransferBegin, r: Receiver) {
        receivers[b.xferId] = b to r
        out(b.xferId, r, r.ready())
    }

    private fun out(id: Int, r: Receiver, outs: List<Receiver.Out>) {
        outs.forEach { o ->
            push(msg {
                when (o) {
                    is Receiver.Out.Ready -> setTransferReady(TransferReady.newBuilder().setXferId(id).setStartOffset(o.startOffset).setWindow(o.window))
                    is Receiver.Out.Ack -> setTransferAck(TransferAck.newBuilder().setXferId(id).setOffset(o.offset).setWindow(o.window).setGap(o.gap))
                    is Receiver.Out.Done -> setTransferDone(TransferDone.newBuilder().setXferId(id).setCode(o.code))
                    is Receiver.Out.Cancel -> setTransferCancel(TransferCancel.newBuilder().setXferId(id).setReason(o.reason))
                }
            })
        }
        if (r.terminal) receivers.remove(id)
    }

    private fun out(id: Int, p: Pair<TransferBegin, Sender>, outs: List<Sender.Out>) {
        val data = files.getValue(p.first.name)
        outs.forEach { o ->
            when (o) {
                Sender.Out.Begin -> push(msg { setTransferBegin(p.first) })
                is Sender.Out.Chunk -> push(msg {
                    setTransferChunk(TransferChunk.newBuilder().setXferId(id).setOffset(o.offset).setData(ByteString.copyFrom(data, o.offset, o.length)))
                })
                Sender.Out.End -> push(msg { setTransferEnd(TransferEnd.newBuilder().setXferId(id)) })
                is Sender.Out.Cancel -> push(msg { setTransferCancel(TransferCancel.newBuilder().setXferId(id).setReason(o.reason)) })
            }
        }
        if (p.second.terminal) senders.remove(id)
    }

    private fun result(req: Int, code: ResultCode) = msg(req) { setResult(Result.newBuilder().setCode(code)) }

    private fun msg(req: Int = 0, f: DeviceMsg.Builder.() -> Unit): DeviceMsg = DeviceMsg.newBuilder().setReq(req).apply(f).build()

    private fun sha256(b: ByteArray) = MessageDigest.getInstance("SHA-256").digest(b)
}

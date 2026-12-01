package io.github.pathgao.openride.link.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothProfile
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import io.github.pathgao.openride.core.link.LinkClient
import io.github.pathgao.openride.core.link.PhoneLink
import io.github.pathgao.openride.core.link.Session
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import java.util.UUID

/**
 * 码表链路的 BLE 实现（ANDROID 4.1–4.3）。M3 由 LinkService 持有，现在只是骨架：没有界面入口，没在开发板上跑过。
 * [PhoneLink] 和本类的状态只在 [dispatcher]（必须是单并发的，和 LinkClient 用同一个）里读写，GATT 回调只把事件投进去。
 * 已绑定时「加密完成」和「订阅完成」都来自写 CCCD 成功（4.3 推测，A23 待核）。
 */
@SuppressLint("MissingPermission")  // 调用方（LinkService）保证 BLUETOOTH_CONNECT 已授权
class BleTransport(private val ctx: Context, private val device: BluetoothDevice, dispatcher: CoroutineDispatcher) : LinkClient.Transport {
    private val scope = CoroutineScope(SupervisorJob() + dispatcher)
    private val queue = GattQueue()
    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var pump: Job? = null
    private var connectJob: Job? = null
    /** 当前 [gatt] 连上过：断开时区分「链路断了」和「连接请求失败」（Session.Event.CONNECT_FAILED） */
    private var linkUp = false

    private lateinit var link: PhoneLink

    override fun attach(link: PhoneLink) { this.link = link }
    override fun kick() = startPump()
    override fun connect(delayMs: Long) = scheduleConnect(delayMs)
    override fun disconnect() { gatt?.disconnect() }

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(c: Context, i: Intent) {
            when (i.action) {
                BluetoothDevice.ACTION_BOND_STATE_CHANGED -> {
                    @Suppress("DEPRECATION") val d = i.getParcelableExtra<BluetoothDevice>(BluetoothDevice.EXTRA_DEVICE)
                    if (d?.address != device.address) return
                    val now = i.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, -1)
                    val before = i.getIntExtra(BluetoothDevice.EXTRA_PREVIOUS_BOND_STATE, -1)
                    scope.launch {
                        // 只认本次连接上发起的配对；别的时候的绑定变化（如用户在系统设置里删配对）等下次连接自然体现
                        if (link.session.state != Session.State.SECURING) return@launch
                        when {
                            now == BluetoothDevice.BOND_BONDED -> { link.onTransport(Session.Event.SECURED); setup() }
                            now == BluetoothDevice.BOND_NONE && before == BluetoothDevice.BOND_BONDING ->
                                link.onTransport(Session.Event.SECURE_FAILED)
                        }
                    }
                }
                BluetoothAdapter.ACTION_STATE_CHANGED -> scope.launch {
                    when (i.getIntExtra(BluetoothAdapter.EXTRA_STATE, -1)) {
                        BluetoothAdapter.STATE_OFF -> {
                            link.bluetoothOn = false; connectJob?.cancel()
                            val up = linkUp
                            closeGatt()
                            if (up) link.onTransport(Session.Event.DISCONNECTED)
                        }
                        BluetoothAdapter.STATE_ON -> link.bluetoothOn = true
                    }
                }
            }
        }
    }

    fun start() {
        ctx.registerReceiver(receiver, IntentFilter().apply {
            addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED); addAction(BluetoothAdapter.ACTION_STATE_CHANGED)
        })
        scope.launch { scheduleConnect(0) }
        scope.launch { while (isActive) { link.tick(); delay(100) } }
    }

    fun stop() {
        ctx.unregisterReceiver(receiver)
        scope.launch { closeGatt() }.invokeOnCompletion { scope.cancel() }
    }

    /** 4.3：断开后挂一个 autoConnect 请求，由系统在码表出现时连上 */
    private fun scheduleConnect(delayMs: Long) {
        connectJob?.cancel()
        connectJob = scope.launch {
            delay(delayMs)
            closeGatt()
            gatt = device.connectGatt(ctx, true, callback, BluetoothDevice.TRANSPORT_LE)
        }
    }

    private fun closeGatt() {
        pump?.cancel(); gatt?.close(); gatt = null; rx = null; linkUp = false
    }

    /** 4.1 的顺序：（首次绑定）→ MTU → 2M PHY → 发现服务 → 写 TX 的 CCCD */
    private suspend fun setup() {
        val g = gatt ?: return
        // 超时的操作的回调可能晚到，会被当成下一个操作的结果，所以超时一律断开（4.2）。MTU 协商被拒不算错，留在 23
        if (queue.run { if (g.requestMtu(517)) GattQueue.STARTED else FAILED } == GattQueue.TIMEOUT) return fail()
        g.setPreferredPhy(BluetoothDevice.PHY_LE_2M_MASK, BluetoothDevice.PHY_LE_2M_MASK, BluetoothDevice.PHY_OPTION_NO_PREFERRED)
        if (queue.run { if (g.discoverServices()) GattQueue.STARTED else FAILED } != 0) return fail()
        val svc = g.getService(SERVICE) ?: return fail()
        rx = svc.getCharacteristic(RX)
        val tx = svc.getCharacteristic(TX) ?: return fail()
        g.setCharacteristicNotification(tx, true)
        val cccd = tx.getDescriptor(CCCD) ?: return fail()
        val status = queue.run { writeDescriptor(g, cccd, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) }
        when (status) {
            // 超时也照样发 Hello（PROTOCOL §10.1「2 s 内没有订阅确认」）：收到 DeviceHello 就证明订阅成功
            BluetoothGatt.GATT_SUCCESS, GattQueue.TIMEOUT -> {
                if (link.session.state == Session.State.SECURING) link.onTransport(Session.Event.SECURED)
                link.onTransport(Session.Event.SUBSCRIBED)
            }
            BluetoothGatt.GATT_INSUFFICIENT_AUTHENTICATION, BluetoothGatt.GATT_INSUFFICIENT_ENCRYPTION ->
                link.onTransport(Session.Event.SECURE_FAILED)
            else -> fail()
        }
    }

    private fun fail() { gatt?.disconnect() }

    private fun startPump() {
        if (pump?.isActive == true) return
        pump = scope.launch {
            while (true) {
                val w = link.nextWrite() ?: break
                val g = gatt; val c = rx
                if (g == null || c == null) break
                val type = if (w.withResponse) BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT else BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
                if (queue.run { write(g, c, w.bytes, type) } != BluetoothGatt.GATT_SUCCESS) { fail(); break }
            }
        }
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            scope.launch {
                if (g != gatt) return@launch
                if (newState == BluetoothProfile.STATE_CONNECTED) {
                    linkUp = true
                    link.onTransport(Session.Event.CONNECTED)
                    // NEED_PAIRING 下会话已要求断开，不再配对或订阅
                    if (link.session.state != Session.State.SECURING) return@launch
                    if (device.bondState == BluetoothDevice.BOND_BONDED) setup() else device.createBond()
                } else {
                    // status 133 等错误：close 掉，由会话按退避重挂（4.3）。没连上过的是连接请求失败
                    val up = linkUp
                    closeGatt()
                    link.onTransport(if (up) Session.Event.DISCONNECTED else Session.Event.CONNECT_FAILED)
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, status: Int) {
            scope.launch { link.onMtu(mtu) }
            queue.complete(status)
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) = queue.complete(status)
        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) = queue.complete(status)
        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) = queue.complete(status)

        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            if (c.uuid == TX) scope.launch { link.onNotify(value) }
        }

        @Deprecated("API 32 及以下")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            if (Build.VERSION.SDK_INT < 33 && c.uuid == TX) {
                @Suppress("DEPRECATION") val v = c.value.copyOf()
                scope.launch { link.onNotify(v) }
            }
        }
    }

    companion object {
        val SERVICE: UUID = UUID.fromString("4f520001-c367-439f-af2a-d3a7fb4d538b")
        val RX: UUID = UUID.fromString("4f520002-c367-439f-af2a-d3a7fb4d538b")
        val TX: UUID = UUID.fromString("4f520003-c367-439f-af2a-d3a7fb4d538b")
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
        const val FAILED = -2

        /** API 33 起的新签名，以下包一层旧的（4.2）。返回 GattQueue 的发出状态 */
        @SuppressLint("MissingPermission")
        fun write(g: BluetoothGatt, c: BluetoothGattCharacteristic, v: ByteArray, type: Int): Int =
            if (Build.VERSION.SDK_INT >= 33) g.writeCharacteristic(c, v, type)
            else @Suppress("DEPRECATION") run { c.writeType = type; c.value = v; if (g.writeCharacteristic(c)) GattQueue.STARTED else FAILED }

        @SuppressLint("MissingPermission")
        fun writeDescriptor(g: BluetoothGatt, d: BluetoothGattDescriptor, v: ByteArray): Int =
            if (Build.VERSION.SDK_INT >= 33) g.writeDescriptor(d, v)
            else @Suppress("DEPRECATION") run { d.value = v; if (g.writeDescriptor(d)) GattQueue.STARTED else FAILED }
    }
}

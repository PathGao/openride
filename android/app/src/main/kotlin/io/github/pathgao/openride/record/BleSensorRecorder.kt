package io.github.pathgao.openride.record

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothProfile
import android.content.Context
import android.os.Build
import io.github.pathgao.openride.link.ble.BleTransport
import io.github.pathgao.openride.link.ble.GattQueue
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.launch
import java.util.UUID

/** 录数据时手机直接连的一个蓝牙传感器（ANDROID 13.1）：订阅已知特征，把通知原始字节交给 [onValue]。 */
@SuppressLint("MissingPermission")  // RecorderService 只在 BLUETOOTH_CONNECT 已授权时创建
class BleSensorRecorder(
    private val ctx: Context,
    private val device: BluetoothDevice,
    private val scope: CoroutineScope,
    private val onFound: (service: String, char: String) -> Unit,
    private val onValue: (service: String, char: String, value: ByteArray) -> Unit,
) {
    private val queue = GattQueue()
    private var gatt: BluetoothGatt? = null
    private var subscribed = false

    fun start() { gatt = device.connectGatt(ctx, true, callback, BluetoothDevice.TRANSPORT_LE) }

    fun stop() { gatt?.close(); gatt = null }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED) scope.launch { subscribe(g) }
            else g.connect()  // autoConnect 请求在断开后要重挂
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) = queue.complete(status)
        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) = queue.complete(status)

        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) =
            report(c, value)

        @Deprecated("API 32 及以下")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION") if (Build.VERSION.SDK_INT < 33) report(c, c.value.copyOf())
        }
    }

    private fun report(c: BluetoothGattCharacteristic, value: ByteArray) =
        onValue(short(c.service.uuid), short(c.uuid), value)

    private suspend fun subscribe(g: BluetoothGatt) {
        if (queue.run { if (g.discoverServices()) GattQueue.STARTED else BleTransport.FAILED } != BluetoothGatt.GATT_SUCCESS) return
        for ((svc, chr) in KNOWN) {
            val c = g.getService(svc)?.getCharacteristic(chr) ?: continue
            val d = c.getDescriptor(BleTransport.CCCD) ?: continue
            g.setCharacteristicNotification(c, true)
            queue.run { BleTransport.writeDescriptor(g, d, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) }
            if (!subscribed) onFound(short(svc), short(chr))
        }
        subscribed = true
    }

    companion object {
        private fun sig(x: Int): UUID = UUID.fromString("0000%04x-0000-1000-8000-00805f9b34fb".format(x))

        /** 心率测量、速度踏频测量、骑行功率测量 */
        val KNOWN = listOf(sig(0x180d) to sig(0x2a37), sig(0x1816) to sig(0x2a5b), sig(0x1818) to sig(0x2a63))
        val SERVICES = KNOWN.map { it.first }

        /** SIG 16 位 UUID 写成 4 位十六进制（如 180d），其他写完整 UUID */
        fun short(u: UUID): String {
            val s = u.toString()
            return if (s.startsWith("0000") && s.endsWith("-0000-1000-8000-00805f9b34fb")) s.substring(4, 8) else s
        }
    }
}

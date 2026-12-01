package io.github.pathgao.openride

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.os.ParcelUuid
import android.os.SystemClock
import android.view.KeyEvent
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Checkbox
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.core.content.FileProvider
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.compose.material3.Tab
import androidx.compose.material3.TabRow
import io.github.pathgao.openride.core.light.LightConfig
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.ui.OpenrideTheme
import io.github.pathgao.openride.ui.accentButtonColors
import io.github.pathgao.openride.ui.Section
import io.github.pathgao.openride.ui.SettingsScreen
import io.github.pathgao.openride.record.BleSensorRecorder
import io.github.pathgao.openride.record.RecState
import io.github.pathgao.openride.record.Recorder
import io.github.pathgao.openride.record.RecorderService
import kotlinx.coroutines.delay
import java.io.File

/** 最简界面（U9 之前）：码表设置，录骑行数据并导出（ANDROID 第 13 节）。 */
class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        LinkHub.init(this)
        // 光边定义的唯一来源是 docs/design/light-animations.json，构建时拷进 assets
        val light = runCatching { LightConfig.parse(assets.open("light-animations.json").bufferedReader().use { it.readText() }) }.getOrNull()
        setContent {
            OpenrideTheme {
                Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
                    var tab by remember { mutableStateOf(0) }
                    Column(Modifier.statusBarsPadding()) {
                        Text("openride", Modifier.padding(start = 20.dp, top = 16.dp, bottom = 4.dp),
                            style = MaterialTheme.typography.headlineSmall.copy(fontWeight = FontWeight.Bold))
                        TabRow(tab, containerColor = MaterialTheme.colorScheme.background) {
                            val on = MaterialTheme.colorScheme.onBackground
                            val off = MaterialTheme.colorScheme.onSurfaceVariant
                            Tab(tab == 0, { tab = 0 }, text = { Text("码表设置") }, selectedContentColor = on, unselectedContentColor = off)
                            Tab(tab == 1, { tab = 1 }, text = { Text("录骑行数据") }, selectedContentColor = on, unselectedContentColor = off)
                        }
                        if (tab == 0) SettingsScreen(light) else RecordScreen()
                    }
                }
            }
        }
    }

    override fun onStart() {
        super.onStart()
        RecorderService.send(this, RecorderService.ACTION_RECOVER)
    }

    /** 13.2：录制中按音量键打标记，不调音量。只在本 App 在前台时有效：锁屏后安卓不把音量键交给不放音频的 App */
    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        val volume = keyCode == KeyEvent.KEYCODE_VOLUME_DOWN || keyCode == KeyEvent.KEYCODE_VOLUME_UP
        if (!volume || Recorder.state.value !is RecState.Recording) return super.onKeyDown(keyCode, event)
        if (event.repeatCount == 0) RecorderService.send(this, RecorderService.ACTION_MARK)
        return true
    }

    override fun onKeyUp(keyCode: Int, event: KeyEvent): Boolean =
        if ((keyCode == KeyEvent.KEYCODE_VOLUME_DOWN || keyCode == KeyEvent.KEYCODE_VOLUME_UP) && Recorder.state.value is RecState.Recording) true
        else super.onKeyUp(keyCode, event)

    private data class Found(val address: String, val name: String)

    @Composable
    private fun RecordScreen() {
        val state by Recorder.state.collectAsStateWithLifecycle()
        var mount by remember { mutableStateOf("handlebar") }
        val found = remember { mutableStateListOf<Found>() }
        val chosen = remember { mutableStateListOf<String>() }
        var scanning by remember { mutableStateOf(false) }
        var notice by remember { mutableStateOf<String?>(null) }
        var exports by remember { mutableStateOf(listExports()) }

        val askForRecording = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { r ->
            notice = if (r[Manifest.permission.ACCESS_FINE_LOCATION] != true) "需要精确定位权限才能录制"
            else RecorderService.gpsProblem(this@MainActivity) ?: run { startRecording(mount, chosen.toList()); null }
        }
        val askForScan = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { r ->
            if (r.values.all { it }) scanning = true else notice = "需要蓝牙权限才能扫描传感器"
        }

        LaunchedEffect(scanning) {
            if (!scanning) return@LaunchedEffect
            val stopScan = scan { f -> if (found.none { it.address == f.address }) found += f }
            delay(10_000)
            stopScan()
            scanning = false
        }
        LaunchedEffect(state) { if (state is RecState.Idle) exports = listExports() }

        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 16.dp, vertical = 12.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            notice?.let { Text(it, color = MaterialTheme.colorScheme.error) }
            when (val s = state) {
                is RecState.Recording -> Section("正在录制") { Recording(s) }
                RecState.Exporting -> Section("录骑行数据") { Text("正在导出…") }
                is RecState.Idle -> {
                    if (s.error != null || s.last != null) Section("上次录制") {
                        s.error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
                        s.last?.let { e ->
                            Text(if (e.interrupted) "已导出被中断的录制 ${e.file.name}（到中断时为止）" else "已导出 ${e.file.name}")
                            Text(if (e.problems.isEmpty()) "时基检查通过" else "时基检查：" + e.problems.joinToString("；"),
                                color = if (e.problems.isEmpty()) MaterialTheme.colorScheme.onSurfaceVariant else MaterialTheme.colorScheme.error)
                        }
                    }
                    Section("手机放在哪") {
                        listOf("handlebar" to "车把", "pocket" to "口袋", "unknown" to "不指定").forEach { (v, label) ->
                            Row(Modifier.fillMaxWidth().clickable { mount = v }, verticalAlignment = Alignment.CenterVertically) {
                                RadioButton(selected = mount == v, onClick = { mount = v }); Text(label)
                            }
                        }
                    }
                    Section("蓝牙传感器（心率、速度踏频、功率）") {
                        OutlinedButton(enabled = !scanning, onClick = { notice = null; askForScan.launch(scanPermissions()) }) {
                            Text(if (scanning) "正在扫描…" else "扫描传感器")
                        }
                        found.forEach { f ->
                            Row(Modifier.fillMaxWidth().clickable { if (!chosen.remove(f.address)) chosen += f.address }, verticalAlignment = Alignment.CenterVertically) {
                                Checkbox(checked = f.address in chosen, onCheckedChange = null); Text(f.name.ifEmpty { "未命名传感器" })
                            }
                        }
                    }
                    Button(modifier = Modifier.fillMaxWidth().height(56.dp), colors = accentButtonColors(), onClick = { notice = null; askForRecording.launch(recordPermissions(chosen.isNotEmpty())) }) {
                        Text("开始录制", style = MaterialTheme.typography.titleMedium)
                    }
                    if (exports.isNotEmpty()) Section("已导出的文件") {
                        exports.forEach { f ->
                            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                                Text("${f.name}（${f.length() / 1024} KB）", Modifier.weight(1f))
                                OutlinedButton(onClick = { share(f) }) { Text("分享") }
                            }
                        }
                    }
                }
            }
        }
    }

    @Composable
    private fun Recording(s: RecState.Recording) {
        var now by remember { mutableStateOf(SystemClock.elapsedRealtimeNanos()) }
        LaunchedEffect(Unit) { while (true) { delay(1_000); now = SystemClock.elapsedRealtimeNanos() } }
        val sec = (now - s.startElapsedNs) / 1_000_000_000
        Text("已录 %d:%02d:%02d".format(sec / 3600, sec / 60 % 60, sec % 60), style = MaterialTheme.typography.headlineMedium)
        with(s.counts) { Text("定位 $location 条，NMEA $nmea 句，惯性 $imu 条，气压 $baro 条，蓝牙 $ble 条，标记 $marks 个") }
        Button(modifier = Modifier.fillMaxWidth().height(120.dp), colors = accentButtonColors(), onClick = { RecorderService.send(this, RecorderService.ACTION_MARK) }) {
            Text("标记", style = MaterialTheme.typography.headlineMedium)
        }
        Text("本页面打开时按音量键也能打标记")
        OutlinedButton(modifier = Modifier.fillMaxWidth(), onClick = { RecorderService.send(this, RecorderService.ACTION_STOP) }) { Text("停止并导出") }
    }

    private fun startRecording(mount: String, sensors: List<String>) = RecorderService.send(this, RecorderService.ACTION_START) {
        putExtra(RecorderService.EXTRA_MOUNT, mount)
        putStringArrayListExtra(RecorderService.EXTRA_SENSORS, ArrayList(sensors))
    }

    private fun recordPermissions(ble: Boolean) = buildList {
        add(Manifest.permission.ACCESS_FINE_LOCATION)
        if (Build.VERSION.SDK_INT >= 33) add(Manifest.permission.POST_NOTIFICATIONS)
        if (ble && Build.VERSION.SDK_INT >= 31) add(Manifest.permission.BLUETOOTH_CONNECT)
    }.toTypedArray()

    private fun scanPermissions() =
        if (Build.VERSION.SDK_INT >= 31) arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)

    /** 按心率、速度踏频、功率服务扫描。返回停止扫描的函数 */
    @SuppressLint("MissingPermission")  // 扫描前已申请
    private fun scan(onFound: (Found) -> Unit): () -> Unit {
        val scanner = getSystemService(BluetoothManager::class.java)?.adapter?.bluetoothLeScanner
        if (scanner == null) return {}
        val cb = object : ScanCallback() {
            override fun onScanResult(type: Int, r: ScanResult) = onFound(Found(r.device.address, r.scanRecord?.deviceName ?: ""))
        }
        val filters = BleSensorRecorder.SERVICES.map { ScanFilter.Builder().setServiceUuid(ParcelUuid(it)).build() }
        scanner.startScan(filters, ScanSettings.Builder().build(), cb)
        return { if (checkSelfPermission(scanPermissions()[0]) == PackageManager.PERMISSION_GRANTED) scanner.stopScan(cb) }
    }

    private fun listExports(): List<File> =
        RecorderService.exportsDir(this)?.listFiles { f -> f.name.endsWith(".orrec.zip") }?.sortedByDescending { it.name }.orEmpty()

    private fun share(f: File) {
        val uri = FileProvider.getUriForFile(this, "$packageName.files", f)
        startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).setType("application/zip")
            .putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION), "分享回放文件"))
    }
}

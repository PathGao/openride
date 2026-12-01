package io.github.pathgao.openride.record

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import java.io.File

/** 录制的状态，只有 [RecorderService] 写，界面只读（工作区 L1）。 */
sealed interface RecState {
    /** [last] 是上一次导出的结果 */
    data class Idle(val last: Export? = null, val error: String? = null) : RecState
    data class Recording(val startElapsedNs: Long, val counts: Counts) : RecState
    data object Exporting : RecState
}

data class Counts(val location: Long = 0, val nmea: Long = 0, val imu: Long = 0, val baro: Long = 0, val ble: Long = 0, val marks: Long = 0)

/** [problems] 是时基检查的结果（RECORDING.md 第 3 节），空表示通过。[interrupted]：录制被中断后导出的 */
data class Export(val file: File, val problems: List<String>, val interrupted: Boolean = false)

object Recorder {
    internal val mutable = MutableStateFlow<RecState>(RecState.Idle())
    val state: StateFlow<RecState> = mutable
}

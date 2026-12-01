package io.github.pathgao.openride.core.link

/** PROTOCOL §6 的三个发送队列，按声明顺序严格优先。 */
enum class Lane { CONTROL, MAP_FRAME, FILE }

/** 每端唯一的发送队列。一条消息整条出队，分片在出队后连续发出，所以控制消息最多等一个分片。 */
class TxQueue<T> {
    private val lanes = Lane.entries.associateWith { ArrayDeque<T>() }

    fun offer(lane: Lane, msg: T) = lanes.getValue(lane).addLast(msg)

    fun poll(): T? = Lane.entries.firstNotNullOfOrNull { lanes.getValue(it).removeFirstOrNull() }

    /** 撤回还没发出的消息，如被新帧取代的旧底图块（§13.4）。 */
    fun remove(lane: Lane, pred: (T) -> Boolean) = lanes.getValue(lane).removeAll(pred)

    fun clear() = lanes.values.forEach { it.clear() }
}

/** §6：块数据长度 = MTU - 3（ATT 头）- 1（分片头）- 14（信封和块字段开销，xfer_id < 128 时成立）。 */
fun chunkDataSize(mtu: Int) = mtu - 18

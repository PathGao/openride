package io.github.pathgao.openride.core.map

import io.github.pathgao.openride.link.BoundingBox
import io.github.pathgao.openride.link.LatLng
import io.github.pathgao.openride.link.VectorPackMeta
import java.io.DataInputStream
import java.io.InputStream

/**
 * MAPFORMAT §2、§9：从 Mapsforge .map 的文件头取 `VectorPackMeta`，App 下发前用它和 `DeviceHello.map_format_major` 比对。
 * 只读文件头，不解析瓦片；文件不是 Mapsforge 或版本不在 3..5 时抛 [IllegalArgumentException]。
 */
object MapsforgeMeta {
    const val VERSION_MIN = 3
    const val VERSION_MAX = 5
    private const val MAGIC = "mapsforge binary OSM"

    /** [packId] 是码表上的文件名主干（`/maps/<packId>.map`）。 */
    fun read(input: InputStream, packId: String): VectorPackMeta {
        val d = DataInputStream(input.buffered())
        val magic = ByteArray(MAGIC.length).also { d.readFully(it) }
        require(String(magic, Charsets.US_ASCII) == MAGIC) { "不是 Mapsforge 地图文件" }
        val headerSize = d.readInt()
        require(headerSize in 50..10_000_000) { "文件头长度不对" }
        val version = d.readInt()
        require(version in VERSION_MIN..VERSION_MAX) { "地图格式版本 $version，支持 $VERSION_MIN 到 $VERSION_MAX" }
        d.readLong()                                   // file size
        val created = d.readLong()
        val minLat = d.readInt(); val minLon = d.readInt(); val maxLat = d.readInt(); val maxLon = d.readInt()
        d.readShort()                                  // tile size
        d.string()                                     // projection
        val flags = d.readUnsignedByte()
        if (flags and 0x40 != 0) { d.readInt(); d.readInt() }
        if (flags and 0x20 != 0) d.readUnsignedByte()
        if (flags and 0x10 != 0) d.string()
        if (flags and 0x08 != 0) d.string()
        if (flags and 0x04 != 0) d.string()
        repeat(2) { repeat(d.readUnsignedShort()) { d.string() } }   // POI tags, way tags
        val n = d.readUnsignedByte()
        require(n > 0) { "没有缩放区间" }
        var zmin = Int.MAX_VALUE
        var zmax = 0
        repeat(n) {
            d.readUnsignedByte()                       // base zoom
            zmin = minOf(zmin, d.readUnsignedByte())
            zmax = maxOf(zmax, d.readUnsignedByte())
            d.readLong(); d.readLong()
        }
        fun ll(lat: Int, lon: Int) = LatLng.newBuilder().setLatE7(lat * 10).setLonE7(lon * 10)
        return VectorPackMeta.newBuilder()
            .setPackId(packId)
            .setFormatVersion(version)
            .setBounds(BoundingBox.newBuilder().setSouthWest(ll(minLat, minLon)).setNorthEast(ll(maxLat, maxLon)))
            .setMinZoom(zmin)
            .setMaxZoom(zmax)
            .setOsmTimestampS(created / 1000)
            .build()
    }

    private fun DataInputStream.string(): String {
        var len = 0
        var shift = 0
        while (true) {
            val b = readUnsignedByte()
            len = len or ((b and 0x7f) shl shift)
            if (b and 0x80 == 0) break
            shift += 7
            require(shift < 35) { "字符串长度不对" }
        }
        return String(ByteArray(len).also { readFully(it) }, Charsets.UTF_8)
    }
}

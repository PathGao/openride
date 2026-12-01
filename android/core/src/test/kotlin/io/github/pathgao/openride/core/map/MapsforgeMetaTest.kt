package io.github.pathgao.openride.core.map

import java.io.ByteArrayOutputStream
import java.io.DataOutputStream
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

/** MAPFORMAT §9：文件头按 Mapsforge 规范逐字节写出，再读回 VectorPackMeta */
class MapsforgeMetaTest {
    private fun header(version: Int, magic: String = "mapsforge binary OSM"): ByteArray {
        val body = ByteArrayOutputStream()
        DataOutputStream(body).apply {
            fun str(s: String) { val b = s.toByteArray(); writeByte(b.size); write(b) }
            writeInt(version)
            writeLong(123_456)
            writeLong(1_700_000_000_000)
            writeInt(30_100_000); writeInt(120_000_000); writeInt(30_400_000); writeInt(120_300_000)
            writeShort(256)
            str("Mercator")
            writeByte(0x40 or 0x10 or 0x04)
            writeInt(30_200_000); writeInt(120_100_000)
            str("zh,en")
            str("writer")
            writeShort(1); str("amenity=cafe")
            writeShort(2); str("highway=primary"); str("height=%f")
            writeByte(2)
            writeByte(10); writeByte(8); writeByte(11); writeLong(500); writeLong(100)
            writeByte(14); writeByte(12); writeByte(21); writeLong(600); writeLong(100)
        }
        val out = ByteArrayOutputStream()
        DataOutputStream(out).apply { write(magic.toByteArray()); writeInt(body.size()); write(body.toByteArray()) }
        return out.toByteArray()
    }

    @Test fun readsTheHeader() {
        val m = MapsforgeMeta.read(header(5).inputStream(), "cn-zhejiang")
        assertEquals("cn-zhejiang", m.packId)
        assertEquals(5, m.formatVersion)
        assertEquals(8, m.minZoom)
        assertEquals(21, m.maxZoom)
        assertEquals(1_700_000_000L, m.osmTimestampS)
        assertEquals(301_000_000, m.bounds.southWest.latE7)
        assertEquals(1_203_000_000, m.bounds.northEast.lonE7)
    }

    @Test fun rejectsOtherFiles() {
        assertFailsWith<IllegalArgumentException> { MapsforgeMeta.read(header(2).inputStream(), "p") }
        assertFailsWith<IllegalArgumentException> { MapsforgeMeta.read(header(6).inputStream(), "p") }
        assertFailsWith<IllegalArgumentException> { MapsforgeMeta.read(header(5, "mapsforge binary XYZ").inputStream(), "p") }
    }
}

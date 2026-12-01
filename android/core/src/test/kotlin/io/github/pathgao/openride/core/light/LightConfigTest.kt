package io.github.pathgao.openride.core.light

import io.github.pathgao.openride.core.generated.Limits
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals

/** 读仓库里的 docs/design/light-animations.json，和 design/light.md 第 3 节的区间表对照 */
class LightConfigTest {
    private val cfg = LightConfig.parse(File(System.getProperty("openride.lightJson")).readText())

    @Test fun zoneDefaultsMatchTheDesignTable() {
        assertEquals(listOf("white", "blue", "green", "yellow", "red"), cfg.hrZones.map { cfg.name(it) })
        assertEquals(listOf("white", "blue", "green", "yellow", "red", "magenta", "purple"), cfg.powerZones.map { cfg.name(it) })
        assertEquals(0xFF5A00, cfg.palette["orange"])
    }

    /** 设置页按 json 的区间数发 light_zone_colors，多于 device.options 的上限码表就解不开 */
    @Test fun zoneCountsFitTheProtocolLimits() {
        assertEquals(Limits.LIGHT_ZONE_COLORS_HR_RGB_COUNT, cfg.hrZones.size)
        assertEquals(Limits.LIGHT_ZONE_COLORS_POWER_RGB_COUNT, cfg.powerZones.size)
    }

    @Test fun customColorsOverrideOnlyTheZonesGiven() {
        val z = cfg.zones(cfg.hrZones, listOf(0x123456))
        assertEquals(0x123456, z[0])
        assertEquals(cfg.hrZones.drop(1), z.drop(1))
    }
}

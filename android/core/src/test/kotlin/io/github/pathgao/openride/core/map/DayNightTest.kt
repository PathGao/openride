package io.github.pathgao.openride.core.map

import io.github.pathgao.openride.link.ColorScheme.COLOR_SCHEME_AUTO as AUTO
import io.github.pathgao.openride.link.ColorScheme.COLOR_SCHEME_DAY as DAY
import io.github.pathgao.openride.link.ColorScheme.COLOR_SCHEME_NIGHT as NIGHT
import kotlin.test.Test
import kotlin.test.assertEquals

/** ANDROID 7.1：码表此刻的配色 × 设置的配色，逐格 */
class DayNightTest {
    @Test fun everyCell() {
        val table = mapOf(
            (NIGHT to AUTO) to true, (NIGHT to DAY) to true, (NIGHT to null) to true,
            (DAY to AUTO) to false, (DAY to NIGHT) to false, (DAY to null) to false,
            (AUTO to NIGHT) to true, (AUTO to DAY) to false, (AUTO to AUTO) to false, (AUTO to null) to false,
            (null to NIGHT) to true, (null to null) to false,
        )
        table.forEach { (k, want) -> assertEquals(want, mapNight(k.first, k.second), "$k") }
    }
}

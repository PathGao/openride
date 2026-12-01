package io.github.pathgao.openride.core.settings

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs

class DrivetrainsTest {
    @Test fun anyOrderAnySeparatorIsStoredInProtoOrder() {
        val d = assertIs<Drivetrains.Parsed.Ok>(Drivetrains.parse("50/34", "11，12 13、14,15,17,19,21,24,28,32")).drivetrain
        assertEquals(listOf(34, 50), d.chainringsList)
        assertEquals(listOf(32, 28, 24, 21, 19, 17, 15, 14, 13, 12, 11), d.cogsList)
    }

    @Test fun badInputIsRejectedWithAReason() {
        listOf(
            ("" to "11") to "牙盘填 1 到 3 个齿数",
            ("50 34 24 22" to "11") to "牙盘填 1 到 3 个齿数",
            ("50" to (10..23).joinToString(",")) to "飞轮填 1 到 13 个齿数",
            ("50a" to "11") to "牙盘齿数只能填数字",
            ("50" to "8") to "齿数应在 9 到 80 之间",
            ("50,50" to "11") to "同一组里的齿数不能重复",
        ).forEach { (input, msg) ->
            assertEquals(msg, assertIs<Drivetrains.Parsed.Error>(Drivetrains.parse(input.first, input.second)).message, "$input")
        }
    }
}

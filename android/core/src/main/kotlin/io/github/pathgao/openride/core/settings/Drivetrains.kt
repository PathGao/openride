package io.github.pathgao.openride.core.settings

import io.github.pathgao.openride.core.generated.Limits
import io.github.pathgao.openride.link.Drivetrain

/**
 * 齿比输入（PROTOCOL §13.15，机械变速推算档位用）。用户输入齿数，用逗号、空格、斜杠或顿号隔开，顺序不限；
 * 存进 Drivetrain 时牙盘从小到大、飞轮从大到小（device.proto）。
 */
object Drivetrains {
    private val TEETH = 9..80

    sealed interface Parsed {
        data class Ok(val drivetrain: Drivetrain) : Parsed
        data class Error(val message: String) : Parsed
    }

    fun parse(chainrings: String, cogs: String): Parsed {
        val front = numbers(chainrings) ?: return Parsed.Error("牙盘齿数只能填数字")
        val rear = numbers(cogs) ?: return Parsed.Error("飞轮齿数只能填数字")
        if (front.isEmpty() || front.size > Limits.DRIVETRAIN_CHAINRINGS_COUNT) return Parsed.Error("牙盘填 1 到 ${Limits.DRIVETRAIN_CHAINRINGS_COUNT} 个齿数")
        if (rear.isEmpty() || rear.size > Limits.DRIVETRAIN_COGS_COUNT) return Parsed.Error("飞轮填 1 到 ${Limits.DRIVETRAIN_COGS_COUNT} 个齿数")
        if ((front + rear).any { it !in TEETH }) return Parsed.Error("齿数应在 ${TEETH.first} 到 ${TEETH.last} 之间")
        if (front.toSet().size != front.size || rear.toSet().size != rear.size) return Parsed.Error("同一组里的齿数不能重复")
        return Parsed.Ok(Drivetrain.newBuilder().addAllChainrings(front.sorted()).addAllCogs(rear.sortedDescending()).build())
    }

    fun format(teeth: List<Int>) = teeth.joinToString(", ")

    private fun numbers(s: String): List<Int>? =
        s.split(',', '，', ' ', '/', '、').filter { it.isNotBlank() }.map { it.trim().toIntOrNull() ?: return null }
}

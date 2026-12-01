package io.github.pathgao.openride.core.light

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive

/**
 * 设置页要的那部分光边定义，从唯一来源 docs/design/light-animations.json 读（构建时拷进 App 的 assets）：
 * 调色板（颜色名 → 0xRRGGBB，按文件顺序）和心率、功率各区间的默认色。
 */
class LightConfig(val palette: Map<String, Int>, val hrZones: List<Int>, val powerZones: List<Int>) {
    /** 用户设的区间色（Settings.light_zone_colors），缺的区间用默认色 */
    fun zones(defaults: List<Int>, custom: List<Int>) = defaults.mapIndexed { i, d -> custom.getOrElse(i) { d } }

    fun name(rgb: Int) = palette.entries.firstOrNull { it.value == rgb }?.key

    companion object {
        fun parse(text: String): LightConfig {
            val root = Json.parseToJsonElement(text).jsonObject
            val palette = root.getValue("palette").jsonObject.mapValues { rgb(it.value.jsonPrimitive.content) }
            fun zones(id: String): List<Int> {
                val anim = root.getValue("animations").jsonArray.map { it.jsonObject }.first { it["id"]?.jsonPrimitive?.content == id }
                val presets = anim.getValue("presets").jsonObject
                return generateSequence(1) { it + 1 }.map { "Z$it" }.takeWhile { it in presets }
                    .map { z -> color(palette, (presets.getValue(z) as JsonObject).getValue("color").jsonPrimitive.content) }.toList()
            }
            return LightConfig(palette, zones("hr_zone"), zones("power_zone"))
        }

        private fun color(palette: Map<String, Int>, c: String) = palette[c] ?: rgb(c)

        private fun rgb(hex: String): Int {
            require(hex.startsWith("#") && hex.length == 7) { "不是 #RRGGBB：$hex" }
            return hex.substring(1).toInt(16)
        }
    }
}

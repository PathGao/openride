package io.github.pathgao.openride.core.layout

import io.github.pathgao.openride.core.generated.LayoutFields
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.int
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.security.MessageDigest

/** 一个内置字段：键是公开契约（ui.md 6.2「布局键」），名称、单位、格式和码表屏上画的一样（firmware/ui/fields.def） */
data class LayoutField(val key: String, val name: String, val unit: String, val group: String, val format: Format) {
    enum class Format { D0, D1, D2, DIST, CLOCK, DUR, ZONE, BAL, TURN }

    companion object {
        private val byKey = LayoutFields.ALL.associateBy { it.key }
        fun of(key: String): LayoutField? = byKey[key]
        const val PLUGIN_PREFIX = "plugin:"
    }
}

/**
 * 数据页布局，即码表 `/config/layout.json`（FIRMWARE Q12）：`{"version":1,"pages":[{"cells":6,"fields":[...]}]}`。
 * 布局只在 App 里改，码表只读只显示（docs/design/app.md F10）。
 */
data class Layout(val pages: List<Page>) {
    data class Page(val cells: Int, val fields: List<String>)

    /** 不合法时说明原因，合法时为 null。规则和固件 ui_layout_parse 一致，固件画不了的布局不发出去 */
    fun problem(): String? {
        if (pages.isEmpty()) return "至少要有 1 页"
        if (pages.size > MAX_PAGES) return "最多 $MAX_PAGES 页"
        pages.forEachIndexed { i, p ->
            if (p.cells !in CELLS) return "第 ${i + 1} 页：码表不支持 ${p.cells} 格"
            if (p.fields.size != p.cells) return "第 ${i + 1} 页：字段数和格数不一致"
        }
        val plugins = pages.flatMap { it.fields }.filter { it.startsWith(LayoutField.PLUGIN_PREFIX) }
        plugins.firstOrNull { it.toByteArray().size >= PLUGIN_REF_MAX }?.let { return "插件数据格名字太长：$it" }
        if (plugins.distinct().size > MAX_PLUGINS) return "最多用 $MAX_PLUGINS 个不同的插件数据格"
        return null
    }

    fun toJson(): String = buildString {
        append("{\"version\":1,\"pages\":[")
        pages.forEachIndexed { i, p ->
            if (i > 0) append(',')
            append("{\"cells\":").append(p.cells).append(",\"fields\":[")
            append(p.fields.joinToString(",") { JsonPrimitive(it).toString() })
            append("]}")
        }
        append("]}")
    }

    fun sha256(): ByteArray = MessageDigest.getInstance("SHA-256").digest(toJson().toByteArray())

    companion object {
        /** ui.md 6.1 的格数，固件 ui_cells_valid */
        val CELLS = listOf(1, 2, 3, 4, 5, 6, 8, 10)
        /** 固件 UI_LAYOUT_PAGES、UI_MAX_PLUGIN、UI_PLUGIN_REF_MAX */
        const val MAX_PAGES = 8
        const val MAX_PLUGINS = 4
        const val PLUGIN_REF_MAX = 64

        /**
         * 固件内置的默认布局（firmware/ui/ui_fields.c ui_layout_default）。「恢复默认」用它。
         * 固件没有把默认值写成文件，这里是第二份，改一边要改另一边。
         */
        val DEFAULT = Layout(listOf(
            Page(4, listOf("speed", "distance", "timer_time", "hr")),
            Page(8, listOf("speed", "cadence", "power_3s", "hr", "grade", "ascent", "avg_speed", "lr_balance")),
            Page(6, listOf("clock", "elapsed_time", "altitude", "temperature", "avg_hr", "avg_power")),
        ))

        /** 解析码表上读来的布局文件（用作初始值）。格式不对时返回 null */
        fun fromJson(text: String): Layout? = runCatching {
            val root = Json.parseToJsonElement(text).jsonObject
            if (root["version"]?.jsonPrimitive?.intOrNull != 1) return null
            Layout(root.getValue("pages").jsonArray.map { p ->
                val o = p as JsonObject
                Page(o.getValue("cells").jsonPrimitive.int, (o.getValue("fields") as JsonArray).map { it.jsonPrimitive.content })
            }).takeIf { it.problem() == null }
        }.getOrNull()
    }
}

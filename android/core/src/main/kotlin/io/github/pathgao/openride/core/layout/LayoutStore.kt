package io.github.pathgao.openride.core.layout

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.boolean
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.io.File

/**
 * 布局草稿落盘（docs/design/app.md F10）：App 被杀掉后草稿和「等连上自动应用」还在。
 * 一个小 JSON 文件，先写临时文件再改名，写到一半被杀不会留下半个文件。读不出来（没有、坏了、版本不认识）就当没有。
 */
class LayoutStore(private val file: File) {
    fun load(): LayoutSync? = runCatching {
        val o = Json.parseToJsonElement(file.readText()).jsonObject
        if (o["version"]?.jsonPrimitive?.intOrNull != VERSION) return null
        val draft = Layout.fromJson(o.getValue("draft").toString()) ?: return null
        val onDevice = o["onDevice"]?.takeIf { it != JsonNull }?.let { Layout.fromJson(it.toString()) }
        LayoutSync.restore(LayoutSync.Saved(draft, onDevice, o.getValue("pending").jsonPrimitive.boolean))
    }.getOrNull()

    fun save(s: LayoutSync.Saved) {
        val o = JsonObject(mapOf(
            "version" to JsonPrimitive(VERSION),
            "draft" to Json.parseToJsonElement(s.draft.toJson()),
            "onDevice" to (s.onDevice?.let { Json.parseToJsonElement(it.toJson()) } ?: JsonNull),
            "pending" to JsonPrimitive(s.pending),
        ))
        val tmp = File(file.path + ".tmp")
        tmp.writeText(o.toString())
        if (!tmp.renameTo(file)) { file.delete(); tmp.renameTo(file) }
    }

    private companion object { const val VERSION = 1 }
}

import org.jetbrains.kotlin.gradle.dsl.JvmTarget

plugins {
    alias(libs.plugins.kotlin.jvm)
    alias(libs.plugins.kotlin.serialization)
    alias(libs.plugins.protobuf)
    `java-test-fixtures`
}

val protoRoot = rootProject.file("../proto")

java { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
kotlin { compilerOptions { jvmTarget.set(JvmTarget.JVM_17) } }

sourceSets.main {
    proto { srcDir(protoRoot) }
}

protobuf {
    protoc { artifact = libs.protobuf.protoc.get().toString() }
    generateProtoTasks {
        all().configureEach {
            builtins {
                named("java") { option("lite") }
                create("kotlin") { option("lite") }
            }
        }
    }
}

// PROTOCOL §7：长度上限只写在 .options 里，这里每次构建从它生成 Kotlin 常量，不手抄。
val genLimits by tasks.registering {
    val options = fileTree(protoRoot) { include("**/*.options") }
    val protos = fileTree(protoRoot) { include("**/*.proto") }
    val out = layout.buildDirectory.dir("generated/limits")
    inputs.files(options, protos)
    outputs.dir(out)
    doLast {
        // 字段类型：string 上限含结尾 0，可用字节数 = max_size - 1；bytes 就是 max_size
        val types = HashMap<String, String>()
        val msgRe = Regex("""^\s*message\s+(\w+)""")
        val fieldRe = Regex("""^\s*(?:optional\s+|repeated\s+)?(\w+)\s+(\w+)\s*=\s*\d+""")
        protos.files.sorted().forEach { f ->
            var msg = ""
            f.readLines().forEach { line ->
                msgRe.find(line)?.let { msg = it.groupValues[1] }
                fieldRe.find(line)?.let { types["$msg.${it.groupValues[2]}"] = it.groupValues[1] }
            }
        }
        val optRe = Regex("""^openride\.link\.(\w+)\.(\w+)\s+(.*)$""")
        val consts = options.files.sorted().flatMap { f ->
            f.readLines().mapNotNull { optRe.find(it.trim()) }.flatMap { m ->
                val (msg, field, rest) = m.destructured
                val key = "$msg.$field"
                val type = types[key] ?: throw GradleException("$key 在 .proto 里找不到")
                val name = (msg.replace(Regex("([a-z0-9])([A-Z])"), "$1_$2") + "_" + field).uppercase()
                Regex("""(max_size|max_count):(\d+)""").findAll(rest).map { o ->
                    val v = o.groupValues[2].toInt()
                    if (o.groupValues[1] == "max_count") "    /** $key 最多条数 */\n    const val ${name}_COUNT = $v"
                    else if (type == "string") "    /** $key 最多 UTF-8 字节数（nanopb 上限 $v 含结尾 0） */\n    const val ${name}_BYTES = ${v - 1}"
                    else "    /** $key 最多字节数 */\n    const val ${name}_BYTES = $v"
                }.toList()
            }
        }
        val dir = out.get().dir("io/github/pathgao/openride/core/generated").asFile
        dir.mkdirs()
        dir.resolve("Limits.kt").writeText(
            "// 由 core/build.gradle.kts 的 genLimits 从 proto/**/*.options 生成，不要手改。\n" +
                "package io.github.pathgao.openride.core.generated\n\nobject Limits {\n" +
                consts.joinToString("\n") + "\n}\n"
        )
    }
}
// 数据页字段表（布局编辑器用）。布局键的契约是 ui.md 6.2「布局键」列；固件把同一张表写成 firmware/ui/fields.def
// （键、名称、单位、格式，码表屏上画的就是它）。这里从 fields.def 生成，分组取 ui.md 的「分组」列，
// 两边的键集合不一致就构建失败，不让 App、固件、文档各说各的。
val genFields by tasks.registering {
    val def = rootProject.file("../firmware/ui/fields.def")
    val uiMd = rootProject.file("../docs/design/ui.md")
    val out = layout.buildDirectory.dir("generated/fields")
    inputs.files(def, uiMd)
    outputs.dir(out)
    doLast {
        val rowRe = Regex("""^F\(\s*\w+,\s*"([^"]+)",\s*"([^"]*)",\s*"([^"]*)",\s*(\w+)\)""")
        val defRows = def.readLines().mapNotNull { rowRe.find(it.trim())?.destructured }
        val md = uiMd.readLines()
        val from = md.indexOfFirst { it.startsWith("### 6.2") }
        val to = md.indexOfFirst { it.startsWith("### 6.3") }
        if (from < 0 || to < from) throw GradleException("ui.md 找不到 6.2 节")
        val groupOf = LinkedHashMap<String, String>()
        var group = ""
        md.subList(from, to).filter { it.startsWith("|") }.drop(2).forEach { line ->
            val cols = line.split("|").map { it.trim() }
            if (cols[1].isNotEmpty()) group = cols[1]
            Regex("`([a-z0-9_]+)`").findAll(cols[3]).forEach { groupOf[it.groupValues[1]] = group }
        }
        val defKeys = defRows.map { it.component1() }
        val missing = groupOf.keys - defKeys.toSet()
        val extra = defKeys.toSet() - groupOf.keys
        if (missing.isNotEmpty() || extra.isNotEmpty())
            throw GradleException("布局键不一致：ui.md 6.2 有、fields.def 没有 $missing；fields.def 有、ui.md 6.2 没有 $extra")
        fun q(s: String) = "\"" + s.replace("\\", "\\\\").replace("\"", "\\\"") + "\""
        val rows = defRows.joinToString(",\n") { (key, name, unit, fmt) ->
            "        LayoutField(${q(key)}, ${q(name)}, ${q(unit)}, ${q(groupOf.getValue(key))}, LayoutField.Format.$fmt)"
        }
        val dir = out.get().dir("io/github/pathgao/openride/core/generated").asFile
        dir.mkdirs()
        dir.resolve("LayoutFields.kt").writeText(
            "// 由 core/build.gradle.kts 的 genFields 从 firmware/ui/fields.def 和 docs/design/ui.md 6.2 生成，不要手改。\n" +
                "package io.github.pathgao.openride.core.generated\n\nimport io.github.pathgao.openride.core.layout.LayoutField\n\n" +
                "object LayoutFields {\n    /** 码表认识的全部内置字段，按 ui.md 6.2 的顺序 */\n    val ALL: List<LayoutField> = listOf(\n$rows,\n    )\n}\n"
        )
    }
}
kotlin.sourceSets.main { kotlin.srcDir(genLimits); kotlin.srcDir(genFields) }

dependencies {
    api(libs.protobuf.javalite)
    api(libs.protobuf.kotlin.lite)
    implementation(libs.serialization.json)
    testFixturesImplementation(libs.protobuf.javalite)
    testImplementation(libs.junit)
    testImplementation(kotlin("test-junit"))
}

tasks.test {
    // 共享测试向量（PROTOCOL §16），测试读写仓库根的 proto/testdata
    systemProperty("openride.testdata", rootProject.file("../proto/testdata").absolutePath)
    systemProperty("openride.updateVectors", System.getProperty("openride.updateVectors") ?: "false")
    systemProperty("openride.lightJson", rootProject.file("../docs/design/light-animations.json").absolutePath)
}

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
kotlin.sourceSets.main { kotlin.srcDir(genLimits) }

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

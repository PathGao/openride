plugins {
    alias(libs.plugins.android.application) apply false
    alias(libs.plugins.android.library) apply false
    alias(libs.plugins.kotlin.android) apply false
    alias(libs.plugins.kotlin.jvm) apply false
    alias(libs.plugins.kotlin.compose) apply false
    alias(libs.plugins.kotlin.serialization) apply false
    alias(libs.plugins.protobuf) apply false
}

// ANDROID 第 16 节的静态检查，和行为测试分开。按公开契约（类名、配置键、公式常量）匹配，不按内部变量名。
// .options 生成的常量每次构建现生成（core 的 genLimits），不会过期，所以这里不查。
tasks.register("checkConventions") {
    group = "verification"
    dependsOn(":app:checkFossDependencies")
    val repo = rootProject.file("..")
    val sources = fileTree(repo) {
        include("android/**/*.kt", "android/**/*.kts", "android/**/*.xml", "android/**/*.properties", "android/**/*.toml", "proto/**", ".github/**")
        exclude("**/build/**", "**/.gradle/**", "android/local.properties")
    }
    inputs.files(sources)
    doLast {
        // 高德 Key 是 32 位十六进制；Key 只能来自 local.properties
        val keyLike = Regex("""(?i)(key|token|secret)\W{0,4}[0-9a-f]{32}\b""")
        // K8：GCJ-02 偏移公式的常量和高德的 CoordinateConverter 只能在 core/geo
        val geoOnly = Regex("""6378245|0\.00669342162296594323|CoordinateConverter""")
        val geoDir = "android/core/src/main/kotlin/io/github/pathgao/openride/core/geo/"
        val problems = sources.files.flatMap { f ->
            val rel = f.relativeTo(repo).invariantSeparatorsPath
            f.readLines().withIndex().mapNotNull { (i, line) ->
                when {
                    keyLike.containsMatchIn(line) -> "$rel:${i + 1} 像是写进了 Key 或令牌"
                    geoOnly.containsMatchIn(line) && !rel.startsWith(geoDir) && rel != "android/build.gradle.kts" -> "$rel:${i + 1} 坐标转换只能在 core/geo（ANDROID K8）"
                    else -> null
                }
            }
        }
        if (problems.isNotEmpty()) throw GradleException(problems.joinToString("\n"))
    }
}

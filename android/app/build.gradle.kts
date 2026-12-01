import org.jetbrains.kotlin.gradle.dsl.JvmTarget
import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    alias(libs.plugins.kotlin.compose)
}

// 高德 Key 只放 local.properties（不进仓库）：amap.key = 安卓 SDK Key，amap.webKey = Web 服务 Key（ANDROID 6.6）。
// 没有时照样能构建，高德功能运行时报 Key 无效。
val local = Properties().apply {
    rootProject.file("local.properties").takeIf { it.exists() }?.inputStream()?.use { load(it) }
}

android {
    namespace = "io.github.pathgao.openride"
    compileSdk = 35

    defaultConfig {
        applicationId = "io.github.pathgao.openride"
        minSdk = 26
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0"
    }

    flavorDimensions += "maps"
    productFlavors {
        // K2：full 含高德（闭源），foss 只有 OSM
        create("full") {
            dimension = "maps"
            manifestPlaceholders["amapKey"] = local.getProperty("amap.key", "")
            buildConfigField("String", "AMAP_WEB_KEY", "\"${local.getProperty("amap.webKey", "")}\"")
            // 高德只带 ARM 的 .so；不过滤时 x86_64 模拟器会选 x86_64 目录而加载不到高德的库（r4-probe）
            ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
        }
        create("foss") { dimension = "maps" }
    }

    // 高德 Key 绑签名 SHA1，所以调试签名要固定：有 android/debug.keystore 就用它（.gitignore 已排除 *.keystore）
    rootProject.file("debug.keystore").takeIf { it.exists() }?.let { ks ->
        signingConfigs.getByName("debug") {
            storeFile = ks; storePassword = "android"; keyAlias = "androiddebugkey"; keyPassword = "android"
        }
    }

    buildFeatures { compose = true; buildConfig = true }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    testOptions { unitTests.isReturnDefaultValues = true }
}

kotlin { compilerOptions { jvmTarget.set(JvmTarget.JVM_17) } }

dependencies {
    implementation(project(":core"))
    implementation(libs.core.ktx)
    implementation(libs.activity.compose)
    implementation(libs.lifecycle.runtime.compose)
    implementation(platform(libs.compose.bom))
    implementation(libs.compose.ui)
    implementation(libs.compose.material3)
    implementation(libs.coroutines.android)
    "fullImplementation"(libs.amap.navi)
    // 演示码表（core 的 FakeDevice）只进 debug 包
    debugImplementation(testFixtures(project(":core")))

    testImplementation(libs.junit)
    testImplementation(kotlin("test-junit"))
    testImplementation(libs.coroutines.test)
}

// 光边定义的唯一来源是 docs/design/light-animations.json（固件、插件、网站、App 共用），构建时拷进 assets，不另存一份
val lightAssets = layout.buildDirectory.dir("generated/lightAssets")
val copyLightJson by tasks.registering(Copy::class) {
    from(rootProject.file("../docs/design/light-animations.json"))
    into(lightAssets)
}
android.sourceSets["main"].assets.srcDir(lightAssets)
tasks.named("preBuild") { dependsOn(copyLightJson) }

// 约定的验收命令 `./gradlew assembleDebug testDebugUnitTest` 要覆盖两个变体和纯 JVM 的 :core
tasks.register("testDebugUnitTest") {
    dependsOn("testFullDebugUnitTest", "testFossDebugUnitTest", ":core:test")
}

// ANDROID 第 17 节：foss 变体的依赖里不能有 com.amap
tasks.register("checkFossDependencies") {
    val classpath = configurations.named("fossReleaseRuntimeClasspath")
    doLast {
        val amap = classpath.get().incoming.resolutionResult.allComponents.map { it.id.displayName }.filter { it.startsWith("com.amap") }
        if (amap.isNotEmpty()) throw GradleException("foss 依赖里出现了高德：$amap")
    }
}

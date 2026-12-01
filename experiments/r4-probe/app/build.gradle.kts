import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// 高德 Key 只放在 local.properties（不进 git）：amap.key=安卓 Key，amap.webKey=Web 服务 Key
val local = Properties().apply {
    rootProject.file("local.properties").takeIf { it.exists() }?.inputStream()?.use { load(it) }
}

android {
    namespace = "com.openride.probe"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.openride.probe"
        minSdk = 26
        targetSdk = 35
        versionCode = 1
        versionName = "0.1"
        manifestPlaceholders["amapKey"] = local.getProperty("amap.key", "")
        // 高德只带 ARM 的 .so；MapLibre 还带 x86/x86_64，不过滤的话 x86_64 模拟器会选 x86_64 目录，高德的库就加载不到
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
        buildConfigField("String", "AMAP_WEB_KEY", "\"${local.getProperty("amap.webKey", "")}\"")
    }

    // 固定签名，SHA1 才稳定，高德 Key 绑定的就是它
    signingConfigs {
        getByName("debug") {
            storeFile = rootProject.file("debug.keystore")
            storePassword = "android"
            keyAlias = "androiddebugkey"
            keyPassword = "android"
        }
    }

    buildFeatures { buildConfig = true }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
}

dependencies {
    implementation("com.amap.api:3dmap:latest.release")
    implementation("org.maplibre.gl:android-sdk:13.8.0")
}

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// مخرجات البناء في <الجذر>/app/build/... (المسار الذي ترفعه أداة KlencodIDE/GitHub Actions)
layout.buildDirectory.set(rootProject.layout.projectDirectory.dir("app/build"))

android {
    namespace = "com.hindgame.engine"
    compileSdk = 34

    defaultConfig {
        applicationId = "com.hindgame.engine"
        minSdk = 24
        targetSdk = 34
        versionCode = 15
        versionName = "0.15.0-phase15"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
        externalNativeBuild {
            cmake { cppFlags += "-std=c++17"; arguments += listOf("-DANDROID_STL=c++_shared") }
        }
    }

    buildTypes {
        release { isMinifyEnabled = false }
    }

    externalNativeBuild {
        cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
}

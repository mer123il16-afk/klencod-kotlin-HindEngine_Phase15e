// الجذر هو مشروع Gradle (مطلوب لأدوات البناء التي تشغّل gradlew من جذر المستودع، مثل KlencodIDE/GitHub Actions).
// تطبيق Android موجود فعلياً في android/app.
pluginManagement {
    repositories { google(); mavenCentral(); gradlePluginPortal() }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories { google(); mavenCentral() }
}
rootProject.name = "HindEngine"
include(":app")
project(":app").projectDir = file("android/app")

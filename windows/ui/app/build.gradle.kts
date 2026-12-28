plugins {
    id("org.jetbrains.kotlin.jvm") version "2.0.20"
    id("org.jetbrains.compose") version "1.7.0"
}

group = "com.notk50bml.sonorous"
version = "0.1.0"

repositories {
    mavenCentral()
}

dependencies {
    implementation(project(":shared-dsp"))
    implementation(org.jetbrains.compose.desktop:currentOs:1.7.0)
    implementation(org.jetbrains.compose.material:material:1.7.0)
    implementation(org.jetbrains.compose.material:material-icons-extended:1.7.0)
    implementation(org.jetbrains.kotlinx:kotlinx-coroutines-core:1.8.0)
    implementation(org.jetbrains.kotlinx:kotlinx-coroutines-swing:1.8.0)
}

compose {
    kotlinCompilerExtensionVersion = "1.7.0"
}

tasks.withType<org.jetbrains.kotlin.gradle.tasks.KotlinCompile>().configureEach {
    kotlinOptions {
        jvmTarget = "1.8"
    }
}

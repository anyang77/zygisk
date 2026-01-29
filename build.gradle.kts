plugins {
    id("com.android.library")
}

android {
    // 修改为你的包名
    namespace = "com.example.hook"
    compileSdk = 30
    ndkVersion = "25.1.8937393"
    buildToolsVersion = "30.0.3"

    defaultConfig {
        minSdk = 16
        compileSdk = 30

        externalNativeBuild {
            cmake {
                arguments += "-DANDROID_STL=none"
                arguments += "-DCMAKE_BUILD_TYPE=MinSizeRel"
                cFlags += "-Wno-error"
                cppFlags += "-std=c++2b"
                cppFlags += "-Wno-error"
                cppFlags += "-fno-exceptions"
                cppFlags += "-fno-rtti"
                cppFlags += "-fvisibility=hidden"
                cppFlags += "-fvisibility-inlines-hidden"
            }
        }
    }
    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
    buildFeatures {
        prefab = true
    }
}
dependencies {
    implementation("dev.rikka.ndk.thirdparty:cxx:1.2.0")
}

tasks.register("updateModuleProp") {
    doLast {
        // 从 module.prop 中读取版本信息，或使用默认值
        val modulePropFile = project.rootDir.resolve("module/module.prop")
        val existingContent = if (modulePropFile.exists()) modulePropFile.readText() else ""

        val versionName = existingContent.lines()
            .find { it.startsWith("version=") }
            ?.substringAfter("=") ?: "v1.0"
        val versionCode = existingContent.lines()
            .find { it.startsWith("versionCode=") }
            ?.substringAfter("=") ?: "100"

        var content = modulePropFile.readText()

        content = content.replace(Regex("version=.*"), "version=$versionName")
        content = content.replace(Regex("versionCode=.*"), "versionCode=$versionCode")

        modulePropFile.writeText(content)
    }
}


// 创建 DEX 文件的任务
tasks.register("createDex") {
    dependsOn("compileDebugJavaWithJavac")

    doLast {
        val classesDir = project.layout.buildDirectory.get().asFile.resolve("intermediates/javac/debug/classes")
        val dexOutputDir = project.layout.buildDirectory.get().asFile.resolve("intermediates/dex/debug")
        dexOutputDir.mkdirs()

        val dexFile = dexOutputDir.resolve("classes.dex")

        if (classesDir.exists()) {
            // 使用 dx.jar 工具将 .class 文件转换为 DEX
            val androidSdkPath = android.sdkDirectory
            val buildToolsVersion = android.buildToolsVersion
            val dxJar = androidSdkPath.resolve("build-tools/$buildToolsVersion/lib/dx.jar")

            if (dxJar.exists()) {
                exec {
                    // 使用 Java 直接运行 dx.jar
                    commandLine(
                        "java",
                        "-jar", dxJar.absolutePath,
                        "--dex",
                        "--output", dexFile.absolutePath,
                        classesDir.absolutePath
                    )
                }
                if (dexFile.exists()) {
                    println("✓ 已生成 DEX 文件: ${dexFile.absolutePath} (${dexFile.length()} bytes)")
                } else {
                    println("✗ DEX 文件未生成")
                }
            } else {
                println("✗ 找不到 dx.jar: ${dxJar.absolutePath}")
            }
        } else {
            println("✗ classes 目录不存在: ${classesDir.absolutePath}")
        }
    }
}

tasks.register("copyFiles") {
    dependsOn("updateModuleProp", "createDex")

    doLast {
        val moduleFolder = project.rootDir.resolve("module")
        val soDir =
            project.layout.buildDirectory.get().asFile.resolve("intermediates/stripped_native_libs/debug/out/lib")

        soDir.walk().filter { it.isFile && it.extension == "so" }.forEach { soFile ->
            val abiFolder = soFile.parentFile.name
            val destination = moduleFolder.resolve("zygisk/$abiFolder.so")
            soFile.copyTo(destination, overwrite = true)
        }

        // 复制 DEX 文件（包含 HookHelper 类）
        val dexFile = project.layout.buildDirectory.get().asFile.resolve("intermediates/dex/debug/classes.dex")
        if (dexFile.exists()) {
            val dexDestination = moduleFolder.resolve("classes.dex")
            dexFile.copyTo(dexDestination, overwrite = true)
            println("✓ 已复制 DEX 文件到模块")
        } else {
            println("✗ 找不到 DEX 文件: ${dexFile.absolutePath}")
        }
    }
}

tasks.register<Zip>("zip") {
    dependsOn("copyFiles")

    archiveFileName.set("zygisk_module.zip")
    destinationDirectory.set(project.rootDir.resolve("out"))

    from(project.rootDir.resolve("module"))
}

afterEvaluate {
    tasks["assembleDebug"].finalizedBy("updateModuleProp", "copyFiles", "zip")
}
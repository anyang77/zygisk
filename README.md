# Zygisk Module Template

一个完整的 Zygisk 模块开发框架模板，使用 Zygisk 在应用进程创建时进行 Java 方法 Hook，相比 LSPosed 更加隐蔽，难以被反检测系统检测。

## 特性

- ✅ **Zygisk 框架** - 在应用进程创建时注入，比 LSPosed 更隐蔽
- ✅ **Java 方法 Hook** - 使用 LSPlant 进行 Java 方法 Hook
- ✅ **内存加载 DEX** - 使用 InMemoryDexClassLoader 避免写入磁盘
- ✅ **模块自卸载** - Hook 完成后自动卸载模块，避免被检测
- ✅ **集成 Dobby** - 高效的内联 Hook 引擎
- ✅ **集成 Pine ElfImg** - 符号解析和 ELF 文件处理
- ✅ **自动 DEX 编译和打包** - 一键编译生成 Magisk 模块
- ✅ **支持多 ABI** - arm64-v8a, armeabi-v7a, x86, x86_64

## 为什么选择 Zygisk？

### 相比 LSPosed 的优势

| 特性 | Zygisk | LSPosed |
|------|--------|---------|
| **检测难度** | ⭐⭐⭐⭐⭐ 极难检测 | ⭐⭐⭐ 容易被检测 |
| **注入时机** | 进程创建时 | 应用启动后 |
| **隐蔽性** | 模块自卸载，无痕迹 | 常驻内存，易被发现 |
| **反检测** | 原生支持 Hunter 等反检测 | 需要额外对抗 |
| **性能** | 更高效，无额外开销 | 有框架开销 |
| **灵活性** | 可直接修改应用代码 | 受 LSPosed 框架限制 |

### 工作原理对比

**LSPosed 方案：**
```
应用启动 → LSPosed 框架加载 → 注册 Hook → 应用运行
         ↑ 容易被检测到
```

**Zygisk 方案：**
```
Zygote 进程 → 应用进程创建 → Zygisk 注入 → Hook 执行 → 模块卸载 → 应用运行
                                                    ↑ 无痕迹
```

### 反检测能力

- **Hunter 检测**：LSPosed 会被 Hunter 检测到，Zygisk 模块卸载后无法检测
- **内存扫描**：Zygisk 在 Hook 完成后卸载，不会在内存中留下痕迹
- **符号检查**：Zygisk 不依赖 LSPosed 框架，避免框架特征被识别
- **进程检查**：Zygisk 在进程创建时注入，不会有额外的进程

## 项目结构

```
ZygiskModuleTemplate/
├── src/main/
│   ├── cpp/
│   │   ├── example.cpp              # 主要的 C++ 代码（修改这个）
│   │   ├── CMakeLists.txt           # CMake 构建配置
│   │   ├── zygisk.hpp               # Zygisk API 头文件
│   │   ├── dobby.h                  # Dobby Hook 库
│   │   ├── lsplant_src/             # LSPlant 库源码
│   │   ├── Aliucord-hook/           # Pine ElfImg 库
│   │   └── ...
│   └── java/
│       └── com/example/hook/
│           └── HookHelper.java      # Java Helper 类（修改这个）
├── module/
│   ├── module.prop                  # 模块配置文件
│   ├── service.sh                   # Magisk 服务脚本
│   └── post-fs-data.sh              # Magisk 初始化脚本
├── build.gradle.kts                 # Gradle 构建配置
├── settings.gradle                  # Gradle 设置
└── README.md                        # 本文件
```

## 快速开始

### 前置要求

- Android SDK (API 30+)
- Android NDK 25.1.8937393
- Gradle 8.0+
- Java 17+

### 1. 修改模块配置

编辑 `module/module.prop`：

```properties
id=your_module_id              # 模块 ID（唯一标识）
name=Your Module Name          # 模块名称
version=v1.0                   # 版本号
versionCode=100                # 版本代码
author=Your Name               # 作者
description=Your description   # 描述
```

### 2. 修改包名

编辑 `build.gradle.kts` 第 7 行：

```kotlin
namespace = "com.your.package.name"
```

### 3. 修改 C++ 配置参数

编辑 `src/main/cpp/example.cpp` 第 28-34 行：

```cpp
// DEX 文件路径（改为你的模块 ID）
static const char* DEX_PATH = "/data/adb/modules/your_module_id/classes.dex";

// Helper 类名（改为你的包名）
static const char* HELPER_CLASS_NAME = "com.your.package.HookHelper";

// 目标应用包名
static const char* TARGET_APP = "com.target.app";
```

### 4. 实现 Hook 逻辑

编辑 `src/main/java/com/example/hook/HookHelper.java`，在 `init()` 方法中添加你的 Hook 代码：

```java
public static void init() {
    if (initialized) return;
    initialized = true;

    try {
        log("开始初始化 Hook");
        
        // 在这里添加你的 Hook 逻辑
        hookTargetMethod();
        
        log("✓ Hook 初始化完成");
    } catch (Exception e) {
        logError("Hook 初始化失败", e);
    }
}

private static void hookTargetMethod() {
    try {
        Class<?> targetClass = Class.forName("com.example.TargetClass");
        Method targetMethod = targetClass.getDeclaredMethod("targetMethod", String.class);
        
        LSPlant.MethodHook hook = new LSPlant.MethodHook() {
            @Override
            public void beforeHookedMethod(LSPlant.MethodHookParam param) throws Throwable {
                log("方法执行前");
                // 可以修改参数
                // param.args[0] = "modified";
            }
            
            @Override
            public void afterHookedMethod(LSPlant.MethodHookParam param) throws Throwable {
                log("方法执行后");
                // 可以修改返回值
                // param.setResult("modified result");
            }
        };
        
        LSPlant.hookMethod(targetMethod, hook);
        log("✓ Hook 成功");
    } catch (Exception e) {
        logError("Hook 失败", e);
    }
}
```

### 5. 编译

```bash
./gradlew assembleDebug
```

编译后的模块 ZIP 文件会在 `out/` 目录中生成。

## 工作原理

### Zygisk 注入流程

```
1. Zygote 进程启动
   ↓
2. 应用进程创建时触发 preAppSpecialize()
   ├─ 检查是否是目标应用
   ├─ 读取 DEX 文件到内存（此时有 root 权限）
   └─ 避免写入磁盘，无法被检测
   ↓
3. 应用进程初始化完成，触发 postAppSpecialize()
   ├─ 创建 Hook 线程
   ├─ 使用 InMemoryDexClassLoader 加载 DEX
   ├─ 调用 HookHelper.init() 进行 Java 方法 Hook
   └─ Hook 完成后卸载模块
   ↓
4. 应用正常运行
   └─ 模块已卸载，无法被检测
```

### 为什么这样设计更隐蔽？

1. **进程创建时注入**
   - 在应用进程创建的最早阶段注入
   - 避免应用启动后的动态检测

2. **内存加载 DEX**
   - 使用 `InMemoryDexClassLoader` 从内存加载 DEX
   - 不写入磁盘，避免文件系统检测

3. **模块自卸载**
   - Hook 完成后立即卸载模块
   - 不在内存中留下痕迹
   - 无法通过内存扫描检测

4. **无框架特征**
   - 不依赖 LSPosed 框架
   - 不会被识别为 Hook 框架
   - 避免框架级别的检测

### 与 LSPosed 的关键区别

| 方面 | Zygisk | LSPosed |
|------|--------|---------|
| **注入时机** | 进程创建时 | 应用启动后 |
| **模块存在** | Hook 后卸载 | 常驻内存 |
| **检测特征** | 无 | 框架特征明显 |
| **Hunter 检测** | ✅ 无法检测 | ❌ 容易检测 |
| **内存扫描** | ✅ 无痕迹 | ❌ 易被发现 |

## 关键技术

### Zygisk API

Zygisk 是 Magisk 提供的 API，允许在应用进程创建时注入代码。

**优势：**
- 在 Zygote 进程级别工作，最早的注入时机
- 可以在应用初始化前进行任何操作
- 支持模块卸载，完全无痕迹

### LSPlant Hook

LSPlant 是一个基于 ART 方法 Hook 的框架，提供 XposedAPI 兼容的接口。

**在 Zygisk 中的应用：**
- 在应用进程内进行 Java 方法 Hook
- 支持 beforeHookedMethod 和 afterHookedMethod 回调
- 可以修改方法参数和返回值

### Dobby 内联 Hook

Dobby 是高效的内联 Hook 引擎，用作 LSPlant 的底层实现。

**特点：**
- 支持多种 CPU 架构（ARM, ARM64, x86, x86_64）
- 高效的 Hook 实现，性能开销小
- 支持 Hook 卸载

### Pine ElfImg

Pine ElfImg 用于解析 ELF 文件和符号解析。

**功能：**
- 解析 libart.so 等系统库
- 支持 gnu_debugdata 解析
- 用于符号查找和方法定位

## 调试

### 查看日志

```bash
adb logcat | grep "HookHelper\|ZygiskModule"
```

### 常见问题

**Q: 模块没有被加载**
- 检查 `TARGET_APP` 是否正确
- 检查 DEX 文件路径是否正确
- 查看日志中是否有错误信息

**Q: Hook 没有生效**
- 检查目标方法名和签名是否正确
- 检查 Helper 类是否被正确加载
- 使用 try-catch 捕获异常

**Q: 应用崩溃**
- 检查 Hook 回调中的代码是否有异常
- 检查参数修改是否正确
- 查看 logcat 中的 crash 日志

## 参考资源

- [Zygisk API](https://github.com/topjohnwu/Magisk/blob/master/native/src/zygisk/zygisk.hpp)
- [LSPlant](https://github.com/LSPosed/LSPlant)
- [Dobby Hook](https://github.com/jmpews/Dobby)
- [Magisk 模块开发](https://topjohnwu.github.io/Magisk/guides.html)

## 文档

- [README.md](README.md) - 项目说明（本文件）
- [EXAMPLE.md](EXAMPLE.md) - 使用示例和常见问题

## 许可证

MIT License

## 贡献

欢迎提交 Issue 和 Pull Request！


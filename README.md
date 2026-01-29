# Zygisk Module Template

一个纯 Java 方式的 Zygisk Hook 模块模板，使用 LSPlant v2 进行 Java 方法 Hook，无需修改 C++ 代码。

## 特性

- **纯 Java Hook** - 只需在 Java 代码中定义 Hook 规则和回调
- **配置驱动** - 通过 JSON 配置文件控制目标应用
- **LSPlant v2** - 使用最新版本的 LSPlant Hook 框架
- **内存加载 DEX** - 使用 InMemoryDexClassLoader 避免写入磁盘
- **模块自卸载** - Hook 完成后自动卸载模块，避免被检测
- **支持 Framework Hook** - 可选的 system_server 层 Hook

## 项目结构

```
zygisk/
├── src/main/
│   ├── cpp/
│   │   ├── example.cpp              # Zygisk 模块入口（通常不需要修改）
│   │   ├── CMakeLists.txt           # CMake 构建配置
│   │   ├── zygisk.hpp               # Zygisk API 头文件
│   │   ├── dobby.h                  # Dobby Hook 库
│   │   ├── lsplant_src/             # LSPlant 库源码
│   │   └── Aliucord-hook/           # Pine ElfImg 库
│   └── java/
│       └── com/example/hook/
│           └── HookHelper.java      # Hook Helper 类（在这里定义你的 Hook）
├── module/
│   ├── module.prop                  # 模块配置文件
│   └── zygisk/                      # Native 库输出目录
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

编辑 `src/main/cpp/example.cpp` 第 30-33 行：

```cpp
// DEX 文件路径（改为你的模块 ID）
static const char* DEX_PATH = "/data/adb/modules/your_module_id/classes.dex";

// Helper 类名（改为你的包名）
static const char* HELPER_CLASS_NAME = "com.your.package.HookHelper";
```

### 4. 实现 Hook 逻辑

编辑 `src/main/java/com/example/hook/HookHelper.java`：

```java
// 1. 在 getHookRules() 中添加 Hook 规则
public static List<HookRule> getHookRules() {
    List<HookRule> rules = new ArrayList<>();

    // 添加 Hook 规则
    rules.add(new HookRule(
        "android.telephony.TelephonyManager",  // 目标类
        "getSimState",                          // 目标方法
        "()I",                                  // 方法签名
        "hookGetSimState"                       // 回调方法名
    ));

    return rules;
}

// 2. 实现回调方法
public Object hookGetSimState(Object[] args) {
    Log.i(TAG, "[Hook] getSimState() called");
    return 5;  // 返回 SIM_STATE_READY
}
```

### 5. 配置目标应用

创建配置文件 `/data/adb/modules/your_module_id/config.conf`：

```json
{
  "enableFramework": false,
  "hookAllApps": false,
  "targetApps": [
    "com.example.app1",
    "com.example.app2"
  ]
}
```

**配置说明：**
- `enableFramework`: 是否启用 Framework 层 Hook（system_server）
- `hookAllApps`: 是否 Hook 所有应用
- `targetApps`: 目标应用包名列表（为空则不 Hook 应用层）

### 6. 编译

```bash
./gradlew assembleDebug
```

编译后的模块 ZIP 文件会在 `out/` 目录中生成。

## Hook 规则详解

### 方法签名格式

| 类型 | 签名 |
|------|------|
| 无参无返回 | `()V` |
| 返回 int | `()I` |
| 返回 String | `()Ljava/lang/String;` |
| 参数为 String | `(Ljava/lang/String;)V` |
| 多个参数 | `(ILjava/lang/String;Z)V` |

**类型缩写：**
- `Z` - boolean
- `B` - byte
- `C` - char
- `S` - short
- `I` - int
- `J` - long
- `F` - float
- `D` - double
- `V` - void
- `L...;` - 类

### Hook 规则示例

```java
// Hook 实例方法
rules.add(new HookRule(
    "com.example.TargetClass",
    "targetMethod",
    "(Ljava/lang/String;)I",
    "hookCallback"
));

// Hook 静态方法
rules.add(new HookRule(
    "com.example.TargetClass",
    "staticMethod",
    "()Z",
    "hookStaticCallback",
    true  // isStatic = true
));

// Hook 构造函数
rules.add(new HookRule(
    "android.app.Activity",
    "<init>",
    "()V",
    "hookActivityInit"
));
```

### 回调方法实现

```java
// 返回自定义值
public Object hookGetSimState(Object[] args) {
    return 5;  // 直接返回自定义值
}

// 返回 null 调用原始方法
public Object hookCallback(Object[] args) {
    // 做一些处理，但仍然调用原始方法
    Log.i(TAG, "Method called with args: " + Arrays.toString(args));
    return null;  // 返回 null 会调用原始方法
}

// 修改参数后调用原始方法
public Object hookCallback(Object[] args) {
    if (args != null && args.length > 0) {
        args[0] = "modified";
    }
    return null;  // 返回 null 调用原始方法（使用修改后的参数）
}
```

## 安装和使用

### 安装模块

```bash
adb push out/zygisk_module.zip /data/local/tmp/
adb shell su -c "magisk --install-module /data/local/tmp/zygisk_module.zip"
adb reboot
```

### 创建配置文件

```bash
adb shell su -c "cat > /data/adb/modules/zygisk_module/config.conf <<'EOF'
{
  \"enableFramework\": false,
  \"hookAllApps\": false,
  \"targetApps\": [\"com.example.app\"]
}
EOF"
```

### 查看日志

```bash
adb logcat | grep "HookHelper\|ZygiskModule"
```

## 工作原理

### Zygisk 注入流程

```
1. Zygote 进程启动
   ↓
2. 应用进程创建时触发 preAppSpecialize()
   ├─ 读取配置文件
   ├─ 检查是否是目标应用
   └─ 读取 DEX 文件到内存（有 root 权限）
   ↓
3. 应用进程初始化完成，触发 postAppSpecialize()
   ├─ 创建 Hook 线程
   ├─ 使用 InMemoryDexClassLoader 加载 DEX
   ├─ 读取 Hook 规则
   └─ 应用所有 Hook
   ↓
4. Hook 完成后卸载模块
   └─ 应用正常运行，无法检测到模块
```

### Java-Only Hook 框架

1. **规则定义** - 在 Java 中通过 `getHookRules()` 定义 Hook 规则
2. **反射执行** - C++ 代码使用反射查找目标方法
3. **LSPlant Hook** - 使用 LSPlant 进行方法 Hook
4. **回调调用** - Hook 触发时调用 Java 回调方法

## 调试

### 常见问题

**Q: 模块没有被加载**
- 检查配置文件中的 `targetApps` 是否正确
- 检查 DEX 文件路径是否正确
- 查看日志中是否有错误信息

**Q: Hook 没有生效**
- 检查目标类名、方法名和签名是否正确
- 检查回调方法是否存在
- 查看 logcat 中的日志

**Q: 应用崩溃**
- 检查回调方法中是否有异常
- 检查返回值类型是否匹配
- 查看 logcat 中的 crash 日志

### 日志示例

```
I/ZygiskModule: ========== App Hook Thread Started ==========
I/HookHelper: HookHelper init() called (App layer)
I/ZygiskModule: [App] Found 2 hook rules
I/ZygiskModule: [App] Hooking: android.telephony.TelephonyManager.getSimState()I
I/ZygiskModule: [App] ✓ Successfully hooked: android.telephony.TelephonyManager.getSimState()
I/HookHelper: [Hook] getSimState() called
```

## 参考

- [Zygisk API](https://github.com/topjohnwu/Magisk/blob/master/native/src/zygisk/zygisk.hpp)
- [LSPlant](https://github.com/LSPosed/LSPlant)
- [Dobby Hook](https://github.com/jmpews/Dobby)

## 许可证

MIT License

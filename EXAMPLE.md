# 使用示例

本文档展示如何使用这个框架来创建一个实际的 Zygisk 模块。

## 示例：Hook 应用的网络请求

假设我们要 Hook 某个应用的网络请求方法。

### 1. 修改配置参数

编辑 `src/main/cpp/example.cpp`：

```cpp
// 修改为你的模块 ID
static const char* DEX_PATH = "/data/adb/modules/network_hook/classes.dex";

// 修改为你的包名
static const char* HELPER_CLASS_NAME = "com.example.networkhook.HookHelper";

// 修改为目标应用
static const char* TARGET_APP = "com.example.targetapp";
```

### 2. 修改模块信息

编辑 `module/module.prop`：

```properties
id=network_hook
name=Network Hook Module
version=v1.0
versionCode=100
author=Your Name
description=Hook network requests
```

### 3. 修改包名

编辑 `build.gradle.kts`：

```kotlin
namespace = "com.example.networkhook"
```

### 4. 实现 Hook 逻辑

编辑 `src/main/java/com/example/hook/HookHelper.java`，改为 `src/main/java/com/example/networkhook/HookHelper.java`：

```java
package com.example.networkhook;

import android.util.Log;
import org.lsplant.LSPlant;
import java.lang.reflect.Method;

public class HookHelper {
    private static final String TAG = "NetworkHook";
    private static boolean initialized = false;

    public static void init() {
        if (initialized) return;
        initialized = true;

        try {
            log("开始初始化网络 Hook");
            
            // Hook 网络请求方法
            hookHttpRequest();
            
            log("✓ 网络 Hook 初始化完成");
        } catch (Exception e) {
            logError("网络 Hook 初始化失败", e);
        }
    }

    private static void hookHttpRequest() {
        try {
            // 获取目标类
            Class<?> httpClientClass = Class.forName("com.example.targetapp.network.HttpClient");
            
            // 获取目标方法
            Method sendRequest = httpClientClass.getDeclaredMethod("sendRequest", String.class, String.class);
            
            // 创建 Hook 回调
            LSPlant.MethodHook hook = new LSPlant.MethodHook() {
                @Override
                public void beforeHookedMethod(LSPlant.MethodHookParam param) throws Throwable {
                    // Hook 前：记录请求信息
                    String url = (String) param.args[0];
                    String data = (String) param.args[1];
                    
                    log("发送请求: " + url);
                    log("请求数据: " + data);
                    
                    // 可以修改请求数据
                    // param.args[1] = "modified data";
                }
                
                @Override
                public void afterHookedMethod(LSPlant.MethodHookParam param) throws Throwable {
                    // Hook 后：记录响应信息
                    String response = (String) param.getResult();
                    
                    log("响应数据: " + response);
                    
                    // 可以修改响应数据
                    // param.setResult("modified response");
                }
            };
            
            // 进行 Hook
            LSPlant.hookMethod(sendRequest, hook);
            log("✓ Hook HttpClient.sendRequest 成功");
            
        } catch (Exception e) {
            logError("Hook HttpClient.sendRequest 失败", e);
        }
    }

    private static void log(String msg) {
        Log.i(TAG, msg);
    }

    private static void logError(String msg, Exception e) {
        Log.e(TAG, msg, e);
    }
}
```

### 5. 编译

```bash
./gradlew assembleDebug
```

编译后的模块会在 `out/network_hook.zip` 中。

### 6. 安装

1. 将 `out/network_hook.zip` 复制到手机
2. 在 Magisk 中安装模块
3. 重启手机

### 7. 验证

```bash
adb logcat | grep "NetworkHook"
```

你应该能看到类似的日志：

```
I/NetworkHook: 开始初始化网络 Hook
I/NetworkHook: ✓ Hook HttpClient.sendRequest 成功
I/NetworkHook: ✓ 网络 Hook 初始化完成
I/NetworkHook: 发送请求: https://api.example.com/data
I/NetworkHook: 请求数据: {"key":"value"}
I/NetworkHook: 响应数据: {"result":"success"}
```

## 常见问题

### Q: 如何 Hook 静态方法？

A: 使用 `env->GetStaticMethodID()` 获取方法 ID：

```java
Method staticMethod = targetClass.getDeclaredMethod("staticMethod", String.class);
LSPlant.hookMethod(staticMethod, hook);
```

### Q: 如何 Hook 构造方法？

A: 构造方法的方法名是 `<init>`：

```java
Method constructor = targetClass.getDeclaredMethod("<init>", String.class);
LSPlant.hookMethod(constructor, hook);
```

### Q: 如何获取私有方法？

A: 使用 `getDeclaredMethod()` 而不是 `getMethod()`：

```java
// 获取私有方法
Method privateMethod = targetClass.getDeclaredMethod("privateMethod");
privateMethod.setAccessible(true);
LSPlant.hookMethod(privateMethod, hook);
```

### Q: 如何调用原始方法？

A: LSPlant 会自动处理，你可以在 `afterHookedMethod` 中获取原始返回值：

```java
@Override
public void afterHookedMethod(LSPlant.MethodHookParam param) throws Throwable {
    Object originalResult = param.getResult();
    // 使用原始返回值
}
```

### Q: 模块没有生效？

A: 检查以下几点：

1. 确认 `TARGET_APP` 是否正确
2. 确认目标方法名和签名是否正确
3. 查看 logcat 日志是否有错误
4. 确认 DEX 文件是否正确生成

```bash
# 查看日志
adb logcat | grep "NetworkHook\|ZygiskModule"

# 检查模块是否加载
adb shell magisk --list-modules
```

## 更多示例

- Hook 数据库操作
- Hook 文件访问
- Hook 加密/解密方法
- Hook 网络通信
- Hook UI 事件

所有这些都可以使用相同的框架实现！


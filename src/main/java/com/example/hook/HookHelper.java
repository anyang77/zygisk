package com.example.hook;

import android.util.Log;
import org.lsplant.LSPlant;
import java.lang.reflect.Method;

/**
 * Hook Helper 类 - 通用模板
 *
 * 这是一个通用的 Hook Helper 模板，用于在 Zygisk 模块中进行方法 Hook。
 *
 * 修改说明：
 * 1. 修改包名为你的包名（在 build.gradle.kts 中配置）
 * 2. 在 init() 方法中添加你的 Hook 逻辑
 * 3. 使用 LSPlant.hookMethod() 进行方法 Hook
 * 4. 在 Hook 回调中处理你的业务逻辑
 *
 * 示例见下方的 hookExample() 方法
 */
public class HookHelper {
    private static final String TAG = "HookHelper";
    private static boolean initialized = false;

    /**
     * 初始化 Hook
     * 在这里添加你的 Hook 逻辑
     */
    public static void init() {
        if (initialized) return;
        initialized = true;

        try {
            log("开始初始化 Hook");

            // ========== 在这里添加你的 Hook 逻辑 ==========
            // 示例：
            // hookTargetMethod1();
            // hookTargetMethod2();
            // hookTargetMethod3();

            log("✓ Hook 初始化完成");
        } catch (Exception e) {
            logError("Hook 初始化失败", e);
        }
    }

    /**
     * 示例 Hook 方法 - 删除或修改这个方法来实现你的 Hook 逻辑
     *
     * 使用 LSPlant 进行方法 Hook 的完整示例：
     *
     * private static void hookTargetMethod() {
     *     try {
     *         // 1. 获取目标方法
     *         Class<?> targetClass = Class.forName("com.example.TargetClass");
     *         Method targetMethod = targetClass.getDeclaredMethod("targetMethod", String.class);
     *
     *         // 2. 创建 Hook 回调
     *         LSPlant.MethodHook hook = new LSPlant.MethodHook() {
     *             @Override
     *             public void beforeHookedMethod(LSPlant.MethodHookParam param) throws Throwable {
     *                 // Hook 前的逻辑 - 方法执行前调用
     *                 log("beforeHookedMethod called");
     *                 log("参数: " + java.util.Arrays.toString(param.args));
     *
     *                 // 可以修改参数
     *                 // if (param.args.length > 0) {
     *                 //     param.args[0] = "modified";
     *                 // }
     *             }
     *
     *             @Override
     *             public void afterHookedMethod(LSPlant.MethodHookParam param) throws Throwable {
     *                 // Hook 后的逻辑 - 方法执行后调用
     *                 log("afterHookedMethod called");
     *                 log("返回值: " + param.getResult());
     *
     *                 // 可以修改返回值
     *                 // param.setResult("modified result");
     *             }
     *         };
     *
     *         // 3. 进行 Hook
     *         LSPlant.hookMethod(targetMethod, hook);
     *         log("✓ Hook targetMethod 成功");
     *     } catch (Exception e) {
     *         logError("Hook targetMethod 失败", e);
     *     }
     * }
     */

    /**
     * 日志输出
     */
    private static void log(String msg) {
        Log.i(TAG, msg);
        System.out.println("[" + TAG + "] " + msg);
    }

    /**
     * 错误日志输出
     */
    private static void logError(String msg, Exception e) {
        Log.e(TAG, msg, e);
        System.err.println("[" + TAG + "] " + msg);
        e.printStackTrace();
    }
}


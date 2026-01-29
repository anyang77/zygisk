package com.example.hook;

import android.util.Log;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONObject;
import org.json.JSONException;

/**
 * Hook Helper Class - Java-Only Hook Framework
 *
 * 用户只需要在这个类中定义 hook 规则和回调方法即可
 * 无需修改 C++ 代码
 *
 * 配置文件优先级高于代码配置
 */
public class HookHelper {
    private static final String TAG = "HookHelper";
    private static final String CONFIG_FILE = "/data/adb/modules/zygisk_module/config.conf";

    // 缓存的配置
    private static Config sCachedConfig = null;

    /**
     * 配置类
     */
    public static class Config {
        public boolean enableFramework = true;
        public boolean hookAllApps = false;
        public List<String> targetApps = new ArrayList<>();

        public Config() {
            // 默认值
            enableFramework = true;
            hookAllApps = false;
            targetApps = new ArrayList<>();
        }
    }

    /**
     * Hook 规则类
     */
    public static class HookRule {
        public String targetClass;      // 目标类名
        public String targetMethod;     // 目标方法名
        public String methodSignature;  // 方法签名
        public String callbackMethod;   // 回调方法名
        public boolean isStatic;        // 是否静态方法

        public HookRule(String targetClass, String targetMethod, String methodSignature, String callbackMethod) {
            this(targetClass, targetMethod, methodSignature, callbackMethod, false);
        }

        public HookRule(String targetClass, String targetMethod, String methodSignature, String callbackMethod, boolean isStatic) {
            this.targetClass = targetClass;
            this.targetMethod = targetMethod;
            this.methodSignature = methodSignature;
            this.callbackMethod = callbackMethod;
            this.isStatic = isStatic;
        }
    }

    /**
     * 应用层 Hook 入口
     */
    public static void init() {
        Log.i(TAG, "HookHelper init() called (App layer)");
    }

    /**
     * Framework 层 Hook 入口 (system_server)
     */
    public static void frameworkInit() {
        Log.i(TAG, "HookHelper frameworkInit() called (Framework layer)");
    }

    /**
     * 获取要 Hook 的目标应用列表
     *
     * 返回 null 表示不 hook 应用层
     * 返回空列表表示 hook 所有应用
     * 返回包名列表表示只 hook 指定应用
     *
     * @return 目标应用包名列表
     */
    public static List<String> getTargetApps() {
        Config config = loadConfig();

        if (config == null) {
            // 默认：不 hook 应用层（只 hook Framework）
            return null;
        }

        if (config.hookAllApps) {
            // Hook 所有应用
            return new ArrayList<>();
        }

        if (config.targetApps.isEmpty()) {
            // 没有配置应用，不 hook 应用层
            return null;
        }

        return config.targetApps;
    }

    /**
     * 是否启用 Framework 层 Hook
     *
     * @return true 启用, false 禁用
     */
    public static boolean enableFrameworkHook() {
        Config config = loadConfig();
        return config != null ? config.enableFramework : true;
    }

    /**
     * 加载配置文件
     */
    private static Config loadConfig() {
        if (sCachedConfig != null) {
            return sCachedConfig;
        }

        File configFile = new File(CONFIG_FILE);
        if (!configFile.exists()) {
            Log.i(TAG, "[Config] 配置文件不存在，使用默认配置");
            return null;
        }

        FileReader reader = null;
        try {
            reader = new FileReader(configFile);
            StringBuilder sb = new StringBuilder();
            char[] buffer = new char[1024];
            int len;
            while ((len = reader.read(buffer)) != -1) {
                sb.append(buffer, 0, len);
            }

            JSONObject json = new JSONObject(sb.toString());
            Config config = new Config();

            config.enableFramework = json.optBoolean("enableFramework", true);
            config.hookAllApps = json.optBoolean("hookAllApps", false);

            JSONArray appsArray = json.optJSONArray("targetApps");
            if (appsArray != null) {
                for (int i = 0; i < appsArray.length(); i++) {
                    config.targetApps.add(appsArray.getString(i));
                }
            }

            sCachedConfig = config;
            Log.i(TAG, "[Config] 已加载配置: Framework=" + config.enableFramework +
                      ", HookAll=" + config.hookAllApps +
                      ", Apps=" + config.targetApps.size());
            return config;

        } catch (IOException | JSONException e) {
            Log.e(TAG, "[Config] 解析配置文件失败", e);
            return null;
        } finally {
            if (reader != null) {
                try {
                    reader.close();
                } catch (IOException e) {
                    // ignore
                }
            }
        }
    }

    /**
     * 清除配置缓存（用于重新加载配置）
     */
    public static void reloadConfig() {
        sCachedConfig = null;
    }

    /**
     * 获取 Hook 规则列表
     *
     * 在这里定义你要 hook 的所有方法
     *
     * @return Hook 规则列表
     */
    public static List<HookRule> getHookRules() {
        List<HookRule> rules = new ArrayList<>();

        // ========== 在这里添加你的 Hook 规则 ==========
        // 示例格式：
        // rules.add(new HookRule(
        //     "目标类全名",           // targetClass
        //     "目标方法名",            // targetMethod
        //     "方法签名",              // methodSignature
        //     "回调方法名"             // callbackMethod
        // ));

        // 示例 1: Hook TelephonyManager.getSimState()
        // rules.add(new HookRule(
        //     "android.telephony.TelephonyManager",
        //     "getSimState",
        //     "()I",
        //     "hookGetSimState"
        // ));

        // 示例 2: Hook TelephonyManager.hasIccCard()
        // rules.add(new HookRule(
        //     "android.telephony.TelephonyManager",
        //     "hasIccCard",
        //     "()Z",
        //     "hookHasIccCard"
        // ));

        // 示例 3: Hook 静态方法
        // rules.add(new HookRule(
        //     "android.os.SystemProperties",
        //     "get",
        //     "(Ljava/lang/String;)Ljava/lang/String;",
        //     "hookSystemPropertiesGet",
        //     true  // isStatic = true
        // ));

        // 示例 4: Hook 构造函数
        // rules.add(new HookRule(
        //     "android.app.Activity",
        //     "<init>",
        //     "()V",
        //     "hookActivityInit"
        // ));

        return rules;
    }

    // ========== Hook 回调方法区 ==========
    // 在这里实现你的 hook 回调方法（实例方法）

    /**
     * Hook 回调方法示例
     *
     * @param args 原始方法的参数数组
     * @return 你想要返回的值（返回 null 会调用原始方法）
     */
    public Object hookGetSimState(Object[] args) {
        // 示例：返回 SIM_STATE_READY (5)
        Log.i(TAG, "[Hook] getSimState() called");
        return 5;
    }

    public Object hookHasIccCard(Object[] args) {
        // 示例：返回 true
        Log.i(TAG, "[Hook] hasIccCard() called");
        return true;
    }

    public Object hookSystemPropertiesGet(Object[] args) {
        // 示例：修改系统属性返回值
        if (args != null && args.length > 0 && args[0] instanceof String) {
            String key = (String) args[0];
            Log.i(TAG, "[Hook] SystemProperties.get(" + key + ")");

            // 修改特定的属性值
            if ("ro.build.type".equals(key)) {
                return "user";  // 伪装成正式版
            }
        }
        return null;  // 返回 null 调用原始方法
    }

    public Object hookActivityInit(Object[] args) {
        Log.i(TAG, "[Hook] Activity.<init>() called");
        return null;  // 返回 null 调用原始方法
    }
}

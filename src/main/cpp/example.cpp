#include <jni.h>
#include <string>
#include <vector>
#include <cstring>
#include <pthread.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <cerrno>
#include <bits/sysconf.h>
#include <android/log.h>
#include "zygisk.hpp"
#include "dobby.h"
#include "lsplant_src/lsplant/src/main/jni/include/lsplant.hpp"
#include "Aliucord-hook/core/src/main/cpp/elf_img.h"

using zygisk::Api;
using zygisk::AppSpecializeArgs;
using zygisk::ServerSpecializeArgs;

// ========== Configuration Parameters ==========
#define LOG_TAG "ZygiskModule"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

// DEX file path (modify to your module name)
static const char* DEX_PATH = "/data/adb/modules/zygisk_module/classes.dex";

// Helper class name (modify to your Helper class)
static const char* HELPER_CLASS_NAME = "com.example.hook.HookHelper";

// Scope configuration (will be read from Java at runtime)
static std::vector<std::string> g_target_apps;
static bool g_enable_framework_hook = true;

// ========== Global Variables ==========
static JavaVM* g_jvm = nullptr;
static jobject g_class_loader = nullptr;
static Api* g_api = nullptr;

// LSPlant related
static bool g_lsplant_initialized = false;

// DEX file content (loaded in preAppSpecialize with root access)
static uint8_t* g_dex_data = nullptr;
static size_t g_dex_size = 0;

// ========== Pine ElfImg Symbol Resolver ==========
static pine::ElfImg g_elf_img;
static bool g_elf_img_initialized = false;
static size_t g_page_size = 0;

// mprotect helper functions
#define ALIGN_DOWN(addr, page_size)         ((addr) & -(page_size))
#define ALIGN_UP(addr, page_size)           (((addr) + ((page_size) - 1)) & ~((page_size) - 1))

static bool Unprotect(void *addr) {
    auto addr_uint = reinterpret_cast<uintptr_t>(addr);
    auto page_aligned_prt = reinterpret_cast<void *>(ALIGN_DOWN(addr_uint, g_page_size));
    size_t size = g_page_size;
    if (ALIGN_UP(addr_uint + g_page_size, g_page_size) != ALIGN_UP(addr_uint, g_page_size)) {
        size += g_page_size;
    }
    return mprotect(page_aligned_prt, size, PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
}

static void* InlineHooker(void *address, void *replacement) {
    Unprotect(address);
    void *origin_call = nullptr;
    if (DobbyHook(address, replacement, &origin_call) == 0 && origin_call) {
        return origin_call;
    }
    return nullptr;
}

static bool InlineUnhooker(void *func) {
    return DobbyDestroy(func) == 0;
}

// Initialize LSPlant
static bool initLSPlant(JNIEnv* env) {
    if (g_lsplant_initialized) return true;

    g_page_size = static_cast<size_t>(sysconf(_SC_PAGESIZE));

#if !defined(__i386__) && !defined(__x86_64__)
    dobby_enable_near_branch_trampoline();
#endif

    if (!g_elf_img_initialized) {
        g_elf_img.Init("libart.so", android_get_device_api_level());
        g_elf_img_initialized = true;
    }

    if (!g_elf_img.GetSymbolAddress("_ZN3art9ArtMethod12PrettyMethodEb", false, false)) {
        return false;
    }

    lsplant::InitInfo initInfo{
        .inline_hooker = InlineHooker,
        .inline_unhooker = InlineUnhooker,
        .art_symbol_resolver = [](std::string_view symbol) -> void* {
            return g_elf_img.GetSymbolAddress(symbol, false, false);
        },
        .art_symbol_prefix_resolver = [](std::string_view symbol) -> void* {
            return g_elf_img.GetSymbolAddress(symbol, false, true);
        }
    };

    g_lsplant_initialized = lsplant::Init(env, initInfo);
    if (!g_lsplant_initialized && env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    return g_lsplant_initialized;
}

// Load DEX file to memory in preAppSpecialize (with root access)
static bool loadDexToMemory() {
    int fd = open(DEX_PATH, O_RDONLY);
    if (fd < 0) return false;

    struct stat st;
    if (fstat(fd, &st) != 0) { close(fd); return false; }

    g_dex_size = st.st_size;
    g_dex_data = new uint8_t[g_dex_size];
    ssize_t bytes_read = read(fd, g_dex_data, g_dex_size);
    close(fd);

    if (bytes_read != (ssize_t)g_dex_size) {
        delete[] g_dex_data;
        g_dex_data = nullptr;
        g_dex_size = 0;
        return false;
    }
    return true;
}

static jclass loadHelperClass(JNIEnv* env) {
    if (!g_dex_data || g_dex_size == 0) return nullptr;

    jclass byte_buffer_class = env->FindClass("java/nio/ByteBuffer");
    if (!byte_buffer_class) { env->ExceptionClear(); return nullptr; }

    jmethodID allocate_direct = env->GetStaticMethodID(byte_buffer_class, "allocateDirect", "(I)Ljava/nio/ByteBuffer;");
    jobject byte_buffer = env->CallStaticObjectMethod(byte_buffer_class, allocate_direct, (jint)g_dex_size);
    if (!byte_buffer || env->ExceptionCheck()) { env->ExceptionClear(); env->DeleteLocalRef(byte_buffer_class); return nullptr; }

    void* buffer_addr = env->GetDirectBufferAddress(byte_buffer);
    if (!buffer_addr) { env->DeleteLocalRef(byte_buffer); env->DeleteLocalRef(byte_buffer_class); return nullptr; }
    memcpy(buffer_addr, g_dex_data, g_dex_size);

    jclass in_memory_loader_class = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    if (!in_memory_loader_class) { env->ExceptionClear(); env->DeleteLocalRef(byte_buffer); env->DeleteLocalRef(byte_buffer_class); return nullptr; }

    jmethodID constructor = env->GetMethodID(in_memory_loader_class, "<init>", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
    if (!constructor) { env->ExceptionClear(); env->DeleteLocalRef(in_memory_loader_class); env->DeleteLocalRef(byte_buffer); env->DeleteLocalRef(byte_buffer_class); return nullptr; }

    jclass class_loader_class = env->FindClass("java/lang/ClassLoader");
    jmethodID get_system_cl = env->GetStaticMethodID(class_loader_class, "getSystemClassLoader", "()Ljava/lang/ClassLoader;");
    jobject system_cl = env->CallStaticObjectMethod(class_loader_class, get_system_cl);

    jobject dex_loader = env->NewObject(in_memory_loader_class, constructor, byte_buffer, system_cl);
    if (env->ExceptionCheck() || !dex_loader) {
        env->ExceptionClear();
        env->DeleteLocalRef(system_cl); env->DeleteLocalRef(class_loader_class);
        env->DeleteLocalRef(in_memory_loader_class); env->DeleteLocalRef(byte_buffer); env->DeleteLocalRef(byte_buffer_class);
        return nullptr;
    }

    jmethodID load_class = env->GetMethodID(in_memory_loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring helper_class_name = env->NewStringUTF(HELPER_CLASS_NAME);
    jclass helper_class_local = (jclass)env->CallObjectMethod(dex_loader, load_class, helper_class_name);
    if (env->ExceptionCheck()) { env->ExceptionClear(); helper_class_local = nullptr; }

    jclass helper_class_global = helper_class_local ? (jclass)env->NewGlobalRef(helper_class_local) : nullptr;

    if (helper_class_local) env->DeleteLocalRef(helper_class_local);
    env->DeleteLocalRef(helper_class_name); env->DeleteLocalRef(dex_loader);
    env->DeleteLocalRef(system_cl); env->DeleteLocalRef(class_loader_class);
    env->DeleteLocalRef(in_memory_loader_class); env->DeleteLocalRef(byte_buffer); env->DeleteLocalRef(byte_buffer_class);

    return helper_class_global;
}

// Find class using ClassLoader
static jclass findClassWithLoader(JNIEnv* env, const char* class_name) {
    if (!g_class_loader) return nullptr;

    jclass class_loader_class = env->FindClass("java/lang/ClassLoader");
    jmethodID load_class_method = env->GetMethodID(class_loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring class_name_str = env->NewStringUTF(class_name);
    jclass result = (jclass)env->CallObjectMethod(g_class_loader, load_class_method, class_name_str);
    env->DeleteLocalRef(class_name_str);
    env->DeleteLocalRef(class_loader_class);
    return result;
}

/**
 * Read scope configuration from Java
 * 从 Java 读取作用域配置
 */
static void readScopeConfig(JNIEnv* env, jclass helper_class) {
    // 读取 Framework hook 开关
    jmethodID enable_framework_method = env->GetStaticMethodID(helper_class, "enableFrameworkHook", "()Z");
    if (enable_framework_method) {
        jboolean enable = env->CallStaticBooleanMethod(helper_class, enable_framework_method);
        g_enable_framework_hook = (enable == JNI_TRUE);
        LOGI("[Scope] Framework hook: %s", g_enable_framework_hook ? "enabled" : "disabled");
    } else {
        env->ExceptionClear();
    }

    // 读取目标应用列表
    g_target_apps.clear();
    jmethodID get_apps_method = env->GetStaticMethodID(helper_class, "getTargetApps", "()Ljava/util/List;");
    if (get_apps_method) {
        jobject apps_list = env->CallStaticObjectMethod(helper_class, get_apps_method);
        if (apps_list && !env->ExceptionCheck()) {
            // 检查是否为 null（表示不 hook 应用层）
            if (apps_list) {
                jclass list_class = env->FindClass("java/util/List");
                jmethodID size_method = env->GetMethodID(list_class, "size", "()I");
                jmethodID get_method = env->GetMethodID(list_class, "get", "(I)Ljava/lang/Object;");

                jint size = env->CallIntMethod(apps_list, size_method);

                if (size == 0) {
                    LOGI("[Scope] Hooking ALL apps (empty list = all apps)");
                    // 空列表表示 hook 所有应用，保持 g_target_apps 为空
                } else {
                    for (jint i = 0; i < size; i++) {
                        jstring app = (jstring)env->CallObjectMethod(apps_list, get_method, i);
                        if (app && !env->ExceptionCheck()) {
                            const char* app_str = env->GetStringUTFChars(app, nullptr);
                            g_target_apps.push_back(std::string(app_str));
                            LOGI("[Scope] Target app: %s", app_str);
                            env->ReleaseStringUTFChars(app, app_str);
                            env->DeleteLocalRef(app);
                        }
                    }
                }
                env->DeleteLocalRef(list_class);
                env->DeleteLocalRef(apps_list);
            }
        } else {
            env->ExceptionClear();
            LOGI("[Scope] getTargetApps() returned null - no app layer hooking");
        }
    } else {
        env->ExceptionClear();
    }
}

/**
 * Check if an app should be hooked
 * 检查应用是否应该被 hook
 */
static bool shouldHookApp(const char* package_name) {
    // 如果列表为空且不是"全部"模式，不 hook
    // 如果启用了 Framework hook 且没有指定应用，不 hook 应用层
    if (g_enable_framework_hook && g_target_apps.empty()) {
        return false;  // 只 hook Framework
    }

    // 如果列表为空（"全部"模式），hook 所有应用
    if (g_target_apps.empty()) {
        return true;
    }

    // 检查是否在目标列表中
    std::string pkg(package_name);
    for (const auto& target : g_target_apps) {
        if (target == pkg) {
            return true;
        }
    }
    return false;
}

/**
 * Apply hooks from Java-defined rules
 * 通用 Hook 函数 - 从 Java 定义的规则读取并应用 Hook
 */
static void applyHooksFromRules(JNIEnv* env, jclass helper_class, jobject helper_instance, const char* layer_name) {
    LOGI("[%s] Reading hook rules from Java...", layer_name);

    // 调用 Java 的 getHookRules() 方法获取 Hook 规则列表
    jmethodID get_rules_method = env->GetStaticMethodID(helper_class, "getHookRules", "()Ljava/util/List;");
    if (!get_rules_method) {
        LOGE("[%s] getHookRules() method not found", layer_name);
        env->ExceptionClear();
        return;
    }

    jobject rules_list = env->CallStaticObjectMethod(helper_class, get_rules_method);
    if (!rules_list || env->ExceptionCheck()) {
        env->ExceptionClear();
        LOGE("[%s] Failed to get hook rules", layer_name);
        return;
    }

    // 获取 List 大小
    jclass list_class = env->FindClass("java/util/List");
    jmethodID size_method = env->GetMethodID(list_class, "size", "()I");
    jint rules_count = env->CallIntMethod(rules_list, size_method);

    if (rules_count == 0) {
        LOGI("[%s] No hook rules defined", layer_name);
        env->DeleteLocalRef(rules_list);
        env->DeleteLocalRef(list_class);
        return;
    }

    LOGI("[%s] Found %d hook rules", layer_name, rules_count);

    // 获取 List 的 get 方法
    jmethodID get_method = env->GetMethodID(list_class, "get", "(I)Ljava/lang/Object;");

    // 获取 HookRule 类的字段 ID
    jclass hook_rule_class = env->FindClass("com/example/hook/HookHelper$HookRule");
    if (!hook_rule_class) {
        LOGE("[%s] HookRule class not found", layer_name);
        env->DeleteLocalRef(rules_list);
        env->DeleteLocalRef(list_class);
        env->ExceptionClear();
        return;
    }

    jfieldID target_class_field = env->GetFieldID(hook_rule_class, "targetClass", "Ljava/lang/String;");
    jfieldID target_method_field = env->GetFieldID(hook_rule_class, "targetMethod", "Ljava/lang/String;");
    jfieldID method_signature_field = env->GetFieldID(hook_rule_class, "methodSignature", "Ljava/lang/String;");
    jfieldID callback_method_field = env->GetFieldID(hook_rule_class, "callbackMethod", "Ljava/lang/String;");
    jfieldID is_static_field = env->GetFieldID(hook_rule_class, "isStatic", "Z");

    int success_count = 0;
    int failed_count = 0;

    // 遍历所有 Hook 规则
    for (jint i = 0; i < rules_count; i++) {
        jobject rule = env->CallObjectMethod(rules_list, get_method, i);
        if (!rule || env->ExceptionCheck()) {
            env->ExceptionClear();
            continue;
        }

        // 读取 Hook 规则的字段
        jstring target_class_str = (jstring)env->GetObjectField(rule, target_class_field);
        jstring target_method_str = (jstring)env->GetObjectField(rule, target_method_field);
        jstring method_signature_str = (jstring)env->GetObjectField(rule, method_signature_field);
        jstring callback_method_str = (jstring)env->GetObjectField(rule, callback_method_field);
        jboolean is_static = env->GetBooleanField(rule, is_static_field);

        if (!target_class_str || !target_method_str || !method_signature_str || !callback_method_str) {
            LOGE("[%s] Invalid hook rule at index %d", layer_name, i);
            env->DeleteLocalRef(rule);
            continue;
        }

        // 转换字符串为 C 字符串
        const char* target_class_cstr = env->GetStringUTFChars(target_class_str, nullptr);
        const char* target_method_cstr = env->GetStringUTFChars(target_method_str, nullptr);
        const char* method_signature_cstr = env->GetStringUTFChars(method_signature_str, nullptr);
        const char* callback_method_cstr = env->GetStringUTFChars(callback_method_str, nullptr);

        LOGI("[%s] Hooking: %s.%s%s", layer_name, target_class_cstr, target_method_cstr, method_signature_cstr);

        // 查找目标类
        jclass target_class = env->FindClass(target_class_cstr);
        if (!target_class) {
            env->ExceptionClear();
            LOGW("[%s] Class not found: %s", layer_name, target_class_cstr);
            failed_count++;
        } else {
            // 获取目标方法的 jmethodID
            jmethodID target_method_id;
            if (strcmp(target_method_cstr, "<init>") == 0) {
                // 构造函数
                target_method_id = env->GetMethodID(target_class, "<init>", method_signature_cstr);
            } else if (is_static) {
                // 静态方法
                target_method_id = env->GetStaticMethodID(target_class, target_method_cstr, method_signature_cstr);
            } else {
                // 实例方法
                target_method_id = env->GetMethodID(target_class, target_method_cstr, method_signature_cstr);
            }

            if (!target_method_id) {
                env->ExceptionClear();
                LOGW("[%s] Method not found: %s.%s%s", layer_name, target_class_cstr, target_method_cstr, method_signature_cstr);
                failed_count++;
            } else {
                // 转换为反射方法对象
                jobject reflected_target = env->ToReflectedMethod(target_class, target_method_id, is_static ? JNI_TRUE : JNI_FALSE);
                if (!reflected_target) {
                    env->ExceptionClear();
                    LOGW("[%s] Failed to reflect method", layer_name);
                    failed_count++;
                } else {
                    // 获取回调方法的 jmethodID（实例方法）
                    jmethodID callback_method_id = env->GetMethodID(helper_class, callback_method_cstr, "([Ljava/lang/Object;)Ljava/lang/Object;");
                    if (!callback_method_id) {
                        env->ExceptionClear();
                        LOGW("[%s] Callback method not found: %s", layer_name, callback_method_cstr);
                        failed_count++;
                    } else {
                        // 转换回调方法为反射方法对象
                        jobject reflected_callback = env->ToReflectedMethod(helper_class, callback_method_id, JNI_FALSE);
                        if (!reflected_callback) {
                            env->ExceptionClear();
                            LOGW("[%s] Failed to reflect callback method", layer_name);
                            failed_count++;
                        } else {
                            // 执行 Hook，使用 helper_instance 作为 hooker_object
                            jobject backup = lsplant::Hook(env, reflected_target, helper_instance, reflected_callback);

                            // 验证 Hook 是否成功
                            bool is_hooked = lsplant::IsHooked(env, reflected_target);

                            if (backup && is_hooked) {
                                LOGI("[%s] ✓ Successfully hooked: %s.%s()", layer_name, target_class_cstr, target_method_cstr);
                                success_count++;
                            } else {
                                LOGE("[%s] ✗ Failed to hook: %s.%s() (backup=%p, IsHooked=%d)", layer_name, target_class_cstr, target_method_cstr, backup, is_hooked);
                                failed_count++;
                            }

                            env->DeleteLocalRef(reflected_callback);
                        }
                    }
                    env->DeleteLocalRef(reflected_target);
                }
                env->DeleteLocalRef(target_class);
            }
        }

        // 清理字符串
        if (target_class_cstr) env->ReleaseStringUTFChars(target_class_str, target_class_cstr);
        if (target_method_cstr) env->ReleaseStringUTFChars(target_method_str, target_method_cstr);
        if (method_signature_cstr) env->ReleaseStringUTFChars(method_signature_str, method_signature_cstr);
        if (callback_method_cstr) env->ReleaseStringUTFChars(callback_method_str, callback_method_cstr);

        env->DeleteLocalRef(target_class_str);
        env->DeleteLocalRef(target_method_str);
        env->DeleteLocalRef(method_signature_str);
        env->DeleteLocalRef(callback_method_str);
        env->DeleteLocalRef(rule);
    }

    LOGI("[%s] Hook complete: %d succeeded, %d failed", layer_name, success_count, failed_count);

    env->DeleteLocalRef(hook_rule_class);
    env->DeleteLocalRef(rules_list);
    env->DeleteLocalRef(list_class);
}

// ========== Framework Hook Thread (system_server) ==========
static void* frameworkHookThread(void* arg) {
    JNIEnv* env = nullptr;
    if (g_jvm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;

    LOGI("========== Framework Hook Thread Started ==========");

    // Wait for system_server to fully initialize
    sleep(5);

    // Initialize LSPlant
    if (!initLSPlant(env)) {
        LOGE("[Framework] LSPlant initialization failed");
        g_jvm->DetachCurrentThread();
        return nullptr;
    }
    LOGI("[Framework] LSPlant initialized successfully");

    // Get system_server's ClassLoader
    jclass thread_class = env->FindClass("java/lang/Thread");
    if (thread_class) {
        jmethodID current_thread_method = env->GetStaticMethodID(thread_class, "currentThread", "()Ljava/lang/Thread;");
        jobject thread = env->CallStaticObjectMethod(thread_class, current_thread_method);
        if (thread) {
            jmethodID get_context_loader = env->GetMethodID(thread_class, "getContextClassLoader", "()Ljava/lang/ClassLoader;");
            jobject boot_loader = env->CallObjectMethod(thread, get_context_loader);
            if (boot_loader) {
                if (g_class_loader) env->DeleteGlobalRef(g_class_loader);
                g_class_loader = env->NewGlobalRef(boot_loader);
                env->DeleteLocalRef(boot_loader);
            }
            env->DeleteLocalRef(thread);
        }
        env->DeleteLocalRef(thread_class);
    }

    // Load Helper class
    jclass helper_class = loadHelperClass(env);
    if (!helper_class) {
        LOGE("[Framework] Failed to load Helper class");
        g_jvm->DetachCurrentThread();
        return nullptr;
    }
    LOGI("[Framework] Helper class loaded");

    // Call frameworkInit() method
    jmethodID framework_init_mid = env->GetStaticMethodID(helper_class, "frameworkInit", "()V");
    if (framework_init_mid) {
        env->CallStaticVoidMethod(helper_class, framework_init_mid);
        if (env->ExceptionCheck()) env->ExceptionClear();
        LOGI("[Framework] frameworkInit() executed");
    }

    // Create HookHelper instance for callback methods
    jmethodID helper_constructor = env->GetMethodID(helper_class, "<init>", "()V");
    if (!helper_constructor) {
        LOGE("[Framework] HookHelper constructor not found");
        env->ExceptionClear();
        g_jvm->DetachCurrentThread();
        return nullptr;
    }

    jobject helper_instance = env->NewObject(helper_class, helper_constructor);
    if (!helper_instance) {
        LOGE("[Framework] Failed to create HookHelper instance");
        env->ExceptionClear();
        g_jvm->DetachCurrentThread();
        return nullptr;
    }

    // Create global reference to prevent GC
    jobject helper_instance_global = env->NewGlobalRef(helper_instance);
    env->DeleteLocalRef(helper_instance);
    LOGI("[Framework] HookHelper instance created");

    // Apply hooks from Java-defined rules
    applyHooksFromRules(env, helper_class, helper_instance_global, "Framework");

    // Clean up
    env->DeleteGlobalRef(helper_instance_global);

    LOGI("[Framework] ========== Framework Hook Complete ==========");

    g_jvm->DetachCurrentThread();
    return nullptr;
}

// ========== App Hook Thread ==========
static void* hookThread(void* arg) {
    JNIEnv* env = nullptr;
    if (g_jvm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;

    LOGI("========== App Hook Thread Started ==========");

    sleep(5);

    // Get Application ClassLoader
    jclass at_class = env->FindClass("android/app/ActivityThread");
    if (at_class) {
        jmethodID cur_app_mid = env->GetStaticMethodID(at_class, "currentApplication", "()Landroid/app/Application;");
        jobject app = env->CallStaticObjectMethod(at_class, cur_app_mid);
        if (app) {
            jclass app_cls = env->GetObjectClass(app);
            jmethodID get_cl_mid = env->GetMethodID(app_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
            jobject cl = env->CallObjectMethod(app, get_cl_mid);
            if (cl) {
                if (g_class_loader) env->DeleteGlobalRef(g_class_loader);
                g_class_loader = env->NewGlobalRef(cl);
                env->DeleteLocalRef(cl);
            }
            env->DeleteLocalRef(app_cls); env->DeleteLocalRef(app);
        }
        env->DeleteLocalRef(at_class);
    } else { env->ExceptionClear(); }

    // Initialize LSPlant
    if (!initLSPlant(env)) {
        LOGE("LSPlant initialization failed");
        g_jvm->DetachCurrentThread();
        return nullptr;
    }

    // Load Helper class
    jclass helper_class = loadHelperClass(env);
    if (!helper_class) {
        LOGE("Failed to load Helper class");
        g_jvm->DetachCurrentThread();
        return nullptr;
    }

    // Call init() method
    jmethodID init_mid = env->GetStaticMethodID(helper_class, "init", "()V");
    if (init_mid) {
        env->CallStaticVoidMethod(helper_class, init_mid);
        if (env->ExceptionCheck()) env->ExceptionClear();
        LOGI("HookHelper.init() executed");
    }

    // Create HookHelper instance for callback methods
    jmethodID helper_constructor = env->GetMethodID(helper_class, "<init>", "()V");
    if (!helper_constructor) {
        LOGE("HookHelper constructor not found");
        env->ExceptionClear();
        g_jvm->DetachCurrentThread();
        return nullptr;
    }

    jobject helper_instance = env->NewObject(helper_class, helper_constructor);
    if (!helper_instance) {
        LOGE("Failed to create HookHelper instance");
        env->ExceptionClear();
        g_jvm->DetachCurrentThread();
        return nullptr;
    }

    // Create global reference to prevent GC
    jobject helper_instance_global = env->NewGlobalRef(helper_instance);
    env->DeleteLocalRef(helper_instance);
    LOGI("HookHelper instance created");

    // Apply hooks from Java-defined rules
    applyHooksFromRules(env, helper_class, helper_instance_global, "App");

    // Clean up
    env->DeleteGlobalRef(helper_instance_global);

    LOGI("========== App Hook Complete ==========");

    // Unload module after hooking to avoid detection
    if (g_api) {
        g_api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
        LOGI("Module unloaded");
    }

    g_jvm->DetachCurrentThread();
    return nullptr;
}

class M : public zygisk::ModuleBase {
public:
    void onLoad(Api *api, JNIEnv *env) override {
        this->api = api;
        this->env = env;
        g_api = api;
        env->GetJavaVM(&g_jvm);
    }

    void preAppSpecialize(AppSpecializeArgs *args) override {
        // Load Helper class to read scope configuration
        bool scope_loaded = false;
        if (loadDexToMemory()) {
            jclass helper_class = loadHelperClass(env);
            if (helper_class) {
                readScopeConfig(env, helper_class);
                scope_loaded = true;
                env->DeleteGlobalRef(helper_class);
            }
        }

        // Check if we should hook this app
        const char *p = env->GetStringUTFChars(args->nice_name, nullptr);

        if (shouldHookApp(p)) {
            f = true;
            if (!scope_loaded) {
                loadDexToMemory();
            }
            LOGI("Target app: %s", p);
        } else {
            // Not target app, unload module immediately
            api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
        }

        env->ReleaseStringUTFChars(args->nice_name, p);
    }

    void postAppSpecialize(const AppSpecializeArgs *args) override {
        if (!f) return;

        jclass tc = env->FindClass("java/lang/Thread");
        if (tc) {
            jmethodID ct = env->GetStaticMethodID(tc, "currentThread", "()Ljava/lang/Thread;");
            jobject t = env->CallStaticObjectMethod(tc, ct);
            if (t) {
                jmethodID gc = env->GetMethodID(tc, "getContextClassLoader", "()Ljava/lang/ClassLoader;");
                jobject cl = env->CallObjectMethod(t, gc);
                if (cl) { g_class_loader = env->NewGlobalRef(cl); env->DeleteLocalRef(cl); }
                env->DeleteLocalRef(t);
            }
            env->DeleteLocalRef(tc);
        } else { env->ExceptionClear(); }

        pthread_t th;
        pthread_create(&th, nullptr, hookThread, nullptr);
        pthread_detach(th);
    }

    // ========== Framework Layer Hook (system_server) ==========
    void preServerSpecialize(ServerSpecializeArgs *args) override {
        // Load Helper class to read scope configuration
        bool should_hook_framework = true;

        if (loadDexToMemory()) {
            jclass helper_class = loadHelperClass(env);
            if (helper_class) {
                readScopeConfig(env, helper_class);

                // Check if Framework hook is enabled
                if (!g_enable_framework_hook) {
                    should_hook_framework = false;
                }

                env->DeleteGlobalRef(helper_class);
            }
        }

        if (!should_hook_framework) {
            api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        LOGI("========== preServerSpecialize: system_server starting ==========");
        sf = true;
        LOGI("[Framework] DEX file loaded to memory");
    }

    void postServerSpecialize(const ServerSpecializeArgs *args) override {
        if (!sf) return;

        LOGI("========== postServerSpecialize: system_server started ==========");

        // Get system_server's ClassLoader
        jclass tc = env->FindClass("java/lang/Thread");
        if (tc) {
            jmethodID ct = env->GetStaticMethodID(tc, "currentThread", "()Ljava/lang/Thread;");
            jobject t = env->CallStaticObjectMethod(tc, ct);
            if (t) {
                jmethodID gc = env->GetMethodID(tc, "getContextClassLoader", "()Ljava/lang/ClassLoader;");
                jobject cl = env->CallObjectMethod(t, gc);
                if (cl) {
                    if (g_class_loader) env->DeleteGlobalRef(g_class_loader);
                    g_class_loader = env->NewGlobalRef(cl);
                    env->DeleteLocalRef(cl);
                }
                env->DeleteLocalRef(t);
            }
            env->DeleteLocalRef(tc);
        } else { env->ExceptionClear(); }

        // Create Framework Hook thread
        pthread_t th;
        pthread_create(&th, nullptr, frameworkHookThread, nullptr);
        pthread_detach(th);
        LOGI("[Framework] Framework Hook thread created");
    }

private:
    Api *api = nullptr;
    JNIEnv *env = nullptr;
    bool f = false;      // App layer hook flag
    bool sf = false;     // Framework layer hook flag
};

REGISTER_ZYGISK_MODULE(M)

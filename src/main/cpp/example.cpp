#include <jni.h>
#include <string>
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

// ========== 配置参数（修改这些来适配你的模块）==========
#define LOG_TAG "ZygiskModule"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

// DEX 文件路径（Magisk 模块目录，修改为你的模块名）
static const char* DEX_PATH = "/data/adb/modules/zygisk_module/classes.dex";

// Helper 类名（修改为你的 Helper 类）
static const char* HELPER_CLASS_NAME = "com.example.hook.HookHelper";

// 目标应用包名（修改为你的目标应用）
static const char* TARGET_APP = "com.example.app";

// ========== 全局变量 ==========
static JavaVM* g_jvm = nullptr;
static jobject g_class_loader = nullptr;
static Api* g_api = nullptr;  // 保存 api 指针用于卸载

// LSPlant 相关
static bool g_lsplant_initialized = false;
static jobject g_backup_method = nullptr;

// DEX 文件内容（在 preAppSpecialize 阶段读取，此时有 root 权限）
static uint8_t* g_dex_data = nullptr;
static size_t g_dex_size = 0;

// ========== Pine ElfImg 符号解析器（来自 Aliucord/hook 项目）==========
static pine::ElfImg g_elf_img;
static bool g_elf_img_initialized = false;
static size_t g_page_size = 0;

// mprotect 辅助函数（来自 Aliucord/hook）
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

// 初始化 LSPlant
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

// 在 preAppSpecialize 阶段读取 DEX 文件（此时有 root 权限）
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
    // 修改为你的 Helper 类名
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

// 使用 ClassLoader 加载类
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

// ========== 辅助函数示例 ==========
// 这些是通用的辅助函数，用于在 Hook 中查找和操作方法
// 根据你的需要修改或添加新的辅助函数

// 示例：通过方法名和签名查找方法
// static jobject findMethodBySignature(JNIEnv* env, jclass target_class,
//                                      const char* method_name, const char* signature) {
//     jmethodID method = env->GetMethodID(target_class, method_name, signature);
//     if (method) {
//         jobject local = env->ToReflectedMethod(target_class, method, JNI_FALSE);
//         jobject global = env->NewGlobalRef(local);
//         env->DeleteLocalRef(local);
//         return global;
//     }
//     env->ExceptionClear();
//     return nullptr;
// }

// 示例：通过反射枚举查找方法
// static jobject findMethodByName(JNIEnv* env, jclass target_class, const char* method_name) {
//     jclass class_class = env->FindClass("java/lang/Class");
//     jmethodID get_declared_methods = env->GetMethodID(class_class, "getDeclaredMethods", "()[Ljava/lang/reflect/Method;");
//     jobjectArray methods = (jobjectArray)env->CallObjectMethod(target_class, get_declared_methods);
//
//     jsize count = methods ? env->GetArrayLength(methods) : 0;
//     jclass method_class = env->FindClass("java/lang/reflect/Method");
//     jmethodID get_name = env->GetMethodID(method_class, "getName", "()Ljava/lang/String;");
//
//     jobject result = nullptr;
//     for (jsize i = 0; i < count && !result; i++) {
//         jobject m = env->GetObjectArrayElement(methods, i);
//         jstring name = (jstring)env->CallObjectMethod(m, get_name);
//         const char* name_c = env->GetStringUTFChars(name, nullptr);
//
//         if (strcmp(name_c, method_name) == 0) {
//             result = env->NewGlobalRef(m);
//         }
//         env->ReleaseStringUTFChars(name, name_c);
//         env->DeleteLocalRef(name);
//         env->DeleteLocalRef(m);
//     }
//
//     if (methods) env->DeleteLocalRef(methods);
//     env->DeleteLocalRef(method_class);
//     env->DeleteLocalRef(class_class);
//     return result;
// }

// ========== Hook 线程 ==========
// 这是 Hook 的主要逻辑，在这里添加你的 Hook 代码
static void* hookThread(void* arg) {
    JNIEnv* env = nullptr;
    if (g_jvm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;

    sleep(5);

    // 获取 Application ClassLoader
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

    // 初始化 LSPlant
    if (!initLSPlant(env)) {
        LOGE("LSPlant 初始化失败");
        g_jvm->DetachCurrentThread();
        return nullptr;
    }

    // 加载 Helper 类
    jclass helper_class = loadHelperClass(env);
    if (!helper_class) {
        LOGE("加载 Helper 类失败");
        g_jvm->DetachCurrentThread();
        return nullptr;
    }

    // 调用 Helper 类的 init() 方法
    jmethodID init_mid = env->GetStaticMethodID(helper_class, "init", "()V");
    if (init_mid) {
        env->CallStaticVoidMethod(helper_class, init_mid);
        if (env->ExceptionCheck()) env->ExceptionClear();
        LOGI("✓ HookHelper.init() 执行完成");
    } else {
        LOGE("找不到 init() 方法");
    }

    // ========== 在这里添加你的 Hook 逻辑 ==========
    // 示例：
    // 1. 使用 findClassWithLoader() 加载目标类
    // 2. 使用 findTargetMethod() 或 findCastCallbackMethod() 找到目标方法
    // 3. 使用 lsplant::Hook() 进行 Hook
    // 4. 保存 backup 方法以便调用原始方法
    //
    // 参考原始代码中的 Hook 逻辑

    LOGI("✓ Hook 线程完成");

    // Hook 完成后立即卸载模块以避免被检测
    if (g_api) {
        g_api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
        LOGI("✓ 模块已卸载");
    }

    g_jvm->DetachCurrentThread();
    return nullptr;
}

class M : public zygisk::ModuleBase {
public:
    void onLoad(Api *api, JNIEnv *env) override {
        this->api = api;
        this->env = env;
        g_api = api;  // 保存全局 api 指针
        env->GetJavaVM(&g_jvm);
    }

    void preAppSpecialize(AppSpecializeArgs *args) override {
        const char *p = env->GetStringUTFChars(args->nice_name, nullptr);
        // 修改为你的目标应用包名
        if (strcmp(p, TARGET_APP) == 0) {
            f = true;
            loadDexToMemory();
            LOGI("✓ 目标应用: %s", p);
        } else {
            // 不是目标应用，立即卸载模块以避免被检测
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

private:
    Api *api = nullptr;
    JNIEnv *env = nullptr;
    bool f = false;
};

REGISTER_ZYGISK_MODULE(M)

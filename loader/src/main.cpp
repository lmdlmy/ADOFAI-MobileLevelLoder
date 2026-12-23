#include "storage_access.hpp"
#include "bindings.hpp"
#include "build_profile.hpp"
#include "util.hpp"
#include "il2cpp.hpp"
#include "game.hpp"
#include "input.hpp"
#include "render.hpp"
#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <dlfcn.h>
#include <string.h>

// The EGL callback only signals frame progress. Never run metadata lookups
// on the GL thread, and never rely on an Input callback to discover Input.
static void* bootstrap_thread(void*) {
    // 1) wait for libil2cpp.so
    for (int i = 0; i < 2000; i++) {
        g_il2cpp_base = find_module_base("libil2cpp.so");
        if (g_il2cpp_base) break;
        usleep(20 * 1000);
    }
    if (!g_il2cpp_base) { LOGE("bootstrap: libil2cpp.so never loaded"); return nullptr; }
    LOGI("bootstrap: libil2cpp.so @ 0x%llx", (unsigned long long)g_il2cpp_base);

    profile::active = profile::detect(reinterpret_cast<const void*>(g_il2cpp_base));
    LOGI("bootstrap: arm64 profile %s", profile::active == profile::Build::V341 ? "3.4.1" :
         profile::active == profile::Build::V331 ? "3.3.1" : "dynamic");
    if (!render_install_egl_hook()) return nullptr;
    for (int i=0; i<2000 && !render_has_frames(); ++i) usleep(20000);
    if (!render_has_frames() || !il2cpp_resolve()) {
        LOGE("bootstrap: no EGL frames or missing IL2CPP exports");
        return nullptr;
    }

    auto corlib = reinterpret_cast<const Il2CppImage* (*)()>(
        dlsym(il2cpp_lib_handle(), "il2cpp_get_corlib"));
    auto detach = reinterpret_cast<void (*)(Il2CppObject*)>(
        dlsym(il2cpp_lib_handle(), "il2cpp_thread_detach"));
    if (!corlib || !detach) {
        LOGE("bootstrap: runtime lifecycle exports missing");
        return nullptr;
    }
    Il2CppDomain* domain = nullptr;
    for (int i=0; i<1000 && !domain; ++i) {
        if (corlib()) domain = il2cpp.domain_get();
        if (!domain) usleep(20000);
    }
    auto* thread = domain ? il2cpp.thread_attach(domain) : nullptr;
    if (!thread) {
        LOGE("bootstrap: managed runtime not ready");
        return nullptr;
    }
    bool ready = false;
    for (int i=0; i<200; ++i) {
        if (il2cpp_find_class("Assembly-CSharp","","scrController") &&
            il2cpp_find_class("UnityEngine.InputLegacyModule","UnityEngine","Input")) {
            ready = binding::resolve() && game_prepare_bindings();
            break;
        }
        usleep(50000);
    }
    detach(thread);
    if (!ready) {
        LOGE("bootstrap: compatibility check failed, overlay disabled");
        return nullptr;
    }
    if (!game_install_load_level_hooks() || !input_hooks_install()) {
        LOGE("bootstrap: essential hooks unavailable, overlay disabled");
        return nullptr;
    }
    binding::charts.store(true);
    LOGI("bootstrap: chart loader ready, autoplay=%d texturePatch=%d",
         int(binding::RDC_get_auto && binding::RDC_set_auto), int(binding::LoadTexture_exists_fail != 0));
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    storage::init(vm); (void)reserved;
    LOGI("JNI_OnLoad: ADoFai Mobile Level Loader (runtime bindings, page size %d)", getpagesize());
    // Coexistence note: if the original example libTool.so is also loaded,
    // we isolate our rendering to Unity's main GL context only (see
    // render.cpp) so the two tools can run side by side.
    if (dlopen("libTool.so", RTLD_NOLOAD)) {
        LOGI("JNI_OnLoad: libTool detected - coexistence mode");
    }
    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&th, &attr, bootstrap_thread, nullptr);
    pthread_attr_destroy(&attr);
    return JNI_VERSION_1_6;
}

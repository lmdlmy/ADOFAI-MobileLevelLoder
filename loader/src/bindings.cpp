#include "bindings.hpp"
#include "compat_checks.hpp"
#include "il2cpp.hpp"
#include "util.hpp"
#include <dlfcn.h>
#include <link.h>
#include <string.h>

extern uint64_t g_il2cpp_base;

namespace binding {
namespace {
struct Text {
    uintptr_t begin = 0, end = 0;
    bool contains(uintptr_t p, size_t bytes = 16) const {
        return begin && !(p & 3) && p >= begin && p < end && bytes <= end-p;
    }
} text;

int locate(dl_phdr_info* info, size_t, void*) {
    if (info->dlpi_addr != g_il2cpp_base) return 0;
    for (int i=0; i<info->dlpi_phnum; ++i) {
        const auto& seg = info->dlpi_phdr[i];
        if (seg.p_type == PT_LOAD && (seg.p_flags & (PF_R|PF_X)) == (PF_R|PF_X)) {
            text.begin = info->dlpi_addr + seg.p_vaddr;
            text.end = text.begin + seg.p_filesz;
            return 1;
        }
    }
    return 0;
}

uintptr_t known(profile::Rva pair) {
    const uint64_t offset = pair;
    const uintptr_t p = g_il2cpp_base + offset;
    return offset && text.contains(p) ? p : 0;
}

struct Metadata {
    const MethodInfo* (*methods_of)(Il2CppClass*, void**);
    const char* (*name)(const MethodInfo*);
    uint32_t (*arity)(const MethodInfo*);
    uint32_t (*flags)(const MethodInfo*, uint32_t*);
    const Il2CppType* (*param)(const MethodInfo*, uint32_t);
    const Il2CppType* (*result)(const MethodInfo*);
    char* (*type_name)(const Il2CppType*);
    int32_t (*value_size)(Il2CppClass*, uint32_t*);
    size_t (*offset)(FieldInfo*);
    const Il2CppType* (*field_type)(FieldInfo*);
    int (*field_flags)(FieldInfo*);
    bool open() {
#define GET(member,suffix) member = reinterpret_cast<decltype(member)>(dlsym(il2cpp_lib_handle(), "il2cpp_" #suffix)); if (!member) return false
        GET(methods_of, class_get_methods);
        GET(name, method_get_name);
        GET(arity, method_get_param_count);
        GET(flags, method_get_flags);
        GET(param, method_get_param);
        GET(result, method_get_return_type);
        GET(type_name, type_get_name);
        GET(value_size, class_value_size);
        GET(offset, field_get_offset);
        GET(field_type, field_get_type);
        GET(field_flags, field_get_flags);
#undef GET
        return true;
    }
    bool is(const Il2CppType* type, const char* expected) {
        if (!type) return false;
        char* str = type_name(type);
        const bool ok = type_matches(str, expected);
        if (str) il2cpp.free(str);
        return ok;
    }
    uintptr_t find(const Method& spec) {
        const char* image = !strcmp(spec.klass,"Input") ? "UnityEngine.InputLegacyModule" :
            !strcmp(spec.klass,"SceneManager") ? "UnityEngine.CoreModule" :
            !strcmp(spec.ns,"System") ? "mscorlib" : "Assembly-CSharp";
        auto* klass = il2cpp_find_class(image, spec.ns, spec.klass);
        if (!klass) return 0;
        unsigned n = 0;
        while (n < 5 && spec.args[n]) ++n;
        if (n == 5) return 0;
        const MethodInfo* found = nullptr;
        void* it = nullptr;
        while (auto* m = methods_of(klass, &it)) {
            uint32_t impl = 0;
            if (arity(m) != n || strcmp(name(m), spec.name) ||
                bool(flags(m,&impl) & 0x10) != spec.is_static || !is(result(m), spec.result)) continue;
            unsigned i = 0;
            while (i<n && is(param(m,i),spec.args[i])) ++i;
            if (i != n) continue;
            if (found) return 0;
            found = m;
        }
        uintptr_t code = 0;
        if (found) memcpy(&code, found, sizeof(code));
        return text.contains(code) ? code : 0;
    }
    bool touch_layout() {
        auto* k = il2cpp_find_class("UnityEngine.InputLegacyModule","UnityEngine","Touch");
        uint32_t align = 0;
        if (!k || value_size(k,&align) != 68) return false;
        auto at = [&](const char* field, size_t pos) {
            auto* f = il2cpp.class_get_field_from_name(k,field);
            return f && offset(f) == pos + sizeof(Il2CppObject);
        };
        return at("m_FingerId",0) && at("m_Position",4) && at("m_Phase",36);
    }
} meta;
bool metadata_ready;
}

bool field_matches(FieldInfo* field, const char* type, bool is_static) {
    if (!field) return false;
    if (!metadata_ready) return profile::active != profile::Build::Unknown;
    return bool(meta.field_flags(field) & 0x10) == is_static && meta.is(meta.field_type(field),type);
}

bool resolve() {
    if (!dl_iterate_phdr(locate,nullptr)) return false;
    const bool pinned = profile::active != profile::Build::Unknown;
    metadata_ready = meta.open();
    if (!pinned && (!metadata_ready || !meta.touch_layout())) {
        LOGE("compat: missing metadata or unsupported Unity Touch layout");
        return false;
    }
    bool ready = true;
    unsigned dynamic = 0, fallback = 0;
    for (auto& spec : methods) {
        const uintptr_t fixed = known(spec.fallback);
        uintptr_t p = metadata_ready ? meta.find(spec) : 0;
        if (pinned && p && p != fixed) {
            LOGW("compat: %s.%s differs from table, using metadata",spec.klass,spec.name);
        }
        if (p) ++dynamic;
        else if (fixed) {
            p = fixed;
            ++fallback;
            LOGW("compat: fallback %s.%s RVA=0x%llx",spec.klass,spec.name,
                 (unsigned long long)(fixed-g_il2cpp_base));
        }
        if (p) {
            for (auto& prev : methods) {
                if (&prev == &spec) break;
                if (*prev.slot == p) {
                    LOGE("compat: shared entry %s.%s",spec.klass,spec.name);
                    return false;
                }
            }
        } else {
            LOGW("compat: %s missing %s.%s",spec.required?"required":"optional",spec.klass,spec.name);
            if (spec.required) ready = false;
        }
        *spec.slot = p;
    }
    LOGI("compat: metadata=%u fallback=%u ready=%d",dynamic,fallback,int(ready));
    if (!ready) return false;
    if (!pinned) return true;

    // Native-only helpers and mid-function instructions never use guessed offsets.
    string_new_size = known({0x1F87C60,0x1F84370});
    const auto after = known({0x254F980,0x253D2E4});
    const auto input = known({0x2552950,0x2540434});
    if (after && input && text.contains(after-4) &&
        branch_target(after-4,*reinterpret_cast<const uint32_t*>(after-4)) == input) {
        WaitForStart_after_input = after;
        AnyValidInputWasTriggered = input;
    }
    if (text.contains(TextureManager_LoadTexture,0x440) && RDFile_Exists) {
        const auto test = texture_test(reinterpret_cast<const uint32_t*>(TextureManager_LoadTexture),
                                       0x440/4,RDFile_Exists);
        if (test && test == known({0x229F130,0x22272F0})) LoadTexture_exists_fail = test;
        else LOGW("compat: LoadTexture instruction mismatch, skipping patch");
    }
    return true;
}
}

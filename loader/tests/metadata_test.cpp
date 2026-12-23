// Exercise overload selection with synthetic MethodInfo records on the host.
#include <cstdlib>
#include "../src/bindings.cpp"
#include <cassert>
#include <cstring>
struct Il2CppType { const char* name; };
struct MethodInfo {
    uintptr_t entry;
    const char* name;
    bool is_static;
    Il2CppType ret, arg;
};
static MethodInfo candidates[] = {
    {0x1100,"LoadScene",true,{"System.Void"},{"System.Int32"}},
    {0x1200,"LoadScene",true,{"System.Void"},{"System.String"}},
    {0x1300,"LoadScene",false,{"System.Void"},{"System.String"}},
};
Il2CppApi il2cpp{};
uint64_t g_il2cpp_base = 0;
Il2CppClass* il2cpp_find_class(const char*,const char*,const char*) {
    return reinterpret_cast<Il2CppClass*>(candidates);
}
int main() {
    using namespace binding;
    text = {0x1000,0x2000};
    meta.methods_of = [](Il2CppClass*, void** it)->const MethodInfo* {
        size_t i = uintptr_t(*it);
        *it = reinterpret_cast<void*>(i+1);
        return i<3 ? candidates+i : nullptr;
    };
    meta.arity = [](const MethodInfo*) { return 1u; };
    meta.name = [](const MethodInfo* m) { return m->name; };
    meta.flags = [](const MethodInfo* m,uint32_t*) { return m->is_static ? 16u : 0u; };
    meta.param = [](const MethodInfo* m,uint32_t) { return &m->arg; };
    meta.result = [](const MethodInfo* m) { return &m->ret; };
    meta.type_name = [](const Il2CppType* t) { return strdup(t->name); };
    il2cpp.free = [](void* p){ free(p); };
    const Method spec{nullptr, {}, "", "SceneManager","LoadScene",true,true,
                      "System.Void",{"System.String"}};
    assert(meta.find(spec) == 0x1200);
    candidates[2].is_static = true;
    assert(!meta.find(spec)); // ambiguity
    candidates[2].name = "Other";
    candidates[1].entry = 0x1201;
    assert(!meta.find(spec)); // unaligned
    candidates[1].entry = 0x3000;
    assert(!meta.find(spec)); // outside executable segment
    candidates[1].entry = 0x1200;
    candidates[1].ret.name = "System.Int32";
    assert(!meta.find(spec)); // no compatible overload
    assert(!known({0x1100,0x1200})); // unknown build
}

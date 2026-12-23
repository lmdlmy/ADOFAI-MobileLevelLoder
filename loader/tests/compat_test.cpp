// Host-only validation against both ARM64 libraries. No native game code runs.
#include "../src/bindings.hpp"
#include "../src/compat_checks.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
#include <set>

static void verify(const char* path, profile::Build expected) {
    auto* f = fopen(path,"rb");
    assert(f);
    fseek(f,0,SEEK_END);
    const auto size = ftell(f);
    assert(size > 0x4000);
    rewind(f);
    std::vector<uint32_t> file((size+3)/4);
    auto bytes = fread(file.data(),1,size,f);
    fclose(f);
    assert(bytes == size_t(size));
    profile::active = profile::detect(file.data());
    assert(profile::active == expected);
    auto code = [&](uint64_t rva) {
        assert(rva >= 0x4000 && rva%4 == 0 && rva < bytes);
        return file.data()+(rva-0x4000)/4;
    };
    std::set<uint64_t> seen;
    for (const auto& spec : binding::methods) {
        assert(seen.insert(spec.fallback).second);
        auto entry = code(spec.fallback);
        assert(*entry && *entry != UINT32_MAX);
        *spec.slot = uintptr_t(entry);
    }
    const auto* start = reinterpret_cast<uint32_t*>(binding::TextureManager_LoadTexture);
    const auto exists = binding::RDFile_Exists;
    auto site = binding::texture_test(start,0x440/4,exists);
    assert(site == uintptr_t(code(profile::Rva{0x229F130,0x22272F0})));
    assert(!binding::texture_test(start,0x440/4,exists+4));
    auto* after = code(profile::Rva{0x254F980,0x253D2E4});
    assert(binding::branch_target(uintptr_t(after-1),after[-1]) ==
           uintptr_t(code(profile::Rva{0x2552950,0x2540434})));
    printf("%zu distinct entries and both instruction checks passed\n",seen.size());
}
int main(int argc, char** argv) {
    assert(argc==3);
    verify(argv[1],profile::Build::V331);
    verify(argv[2],profile::Build::V341);
    profile::active = profile::Build::Unknown;
    for (auto& spec : binding::methods) assert(uint64_t(spec.fallback)==0);
    assert(binding::type_matches("ADOFAI.LoadResult&","LoadResult&"));
    assert(!binding::type_matches("ADOFAI.LoadResult","LoadResult&"));
    assert(!binding::type_matches("System.Int32","System.Boolean"));
}

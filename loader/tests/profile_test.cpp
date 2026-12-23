// g++ -std=c++17 profile_test.cpp -o /tmp/profile_test
// /tmp/profile_test path/to/3.3.1/libil2cpp.so path/to/3.4.1/libil2cpp.so
#include "../src/build_profile.hpp"
#include <cassert>
#include <cstdio>

int main(int argc, char** argv) {
    assert(argc == 3);
    constexpr profile::Rva mouse{0x461FD44, 0x45EC600};
    for (int i = 1; i <= 2; ++i) {
        unsigned char page[4096];
        FILE* f = fopen(argv[i], "rb");
        assert(f);
        const auto count = fread(page, 1, sizeof(page), f);
        fclose(f);
        assert(count == sizeof(page));
        profile::active = profile::detect(page);
        assert(profile::active == (i == 1 ? profile::Build::V331 : profile::Build::V341));
        assert(uint64_t(mouse) == (i == 1 ? mouse.v331 : mouse.v341));
        page[0x32b] ^= 1;
        assert(profile::detect(page) == profile::Build::Unknown);
    }
}

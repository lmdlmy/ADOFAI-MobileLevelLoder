#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace binding {
inline uintptr_t branch_target(uintptr_t pc, uint32_t word) {
    if ((word >> 26) != 0x25) return 0;
    int64_t offset = int64_t((word & 0x03ffffff) ^ 0x02000000) - 0x02000000;
    return pc + offset * 4;
}

// Match the complete Exists test, including the direct call. Never choose
// between multiple matches. Only used inside a known LoadTexture body.
inline uintptr_t texture_test(const uint32_t* code, size_t count, uintptr_t exists) {
    uintptr_t match = 0;
    for (size_t i = 0; i + 11 <= count; ++i) {
        const auto* p = code + i;
        if (p[0] != 0xaa1403e0 || p[1] != 0xaa1f03e1 ||
            branch_target(uintptr_t(p+2), p[2]) != exists ||
            p[3] != 0x2a0003e8 || p[4] != 0xaa1f03e0 || p[5] != 0x3607fde8 ||
            p[6] != 0xf94002c0 || p[7] != 0xb940e408 || p[8] != 0x35000048 ||
            (p[9] >> 26) != 0x25 || p[10] != 0xaa1403e0) continue;
        if (match) return 0;
        match = uintptr_t(p + 5);
    }
    return match;
}

inline bool type_matches(const char* actual, const char* wanted) {
    if (!actual || !wanted) return false;
    if (!strcmp(actual, wanted)) return true;
    return !strcmp(wanted, "LoadResult&") && !strcmp(actual, "ADOFAI.LoadResult&");
}
}

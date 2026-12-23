#pragma once
#include <stdint.h>
#include <string.h>

namespace profile {
enum class Build { Unknown, V331, V341 };
inline Build active = Build::Unknown;

// Both supported arm64 ELFs map .note.gnu.build-id at 0x308 in page zero.
// Compare the entire note, including its type, size and owner.
inline Build detect(const void* base) {
    if (!base) return Build::Unknown;
    const auto* note = static_cast<const unsigned char*>(base) + 0x308;
    constexpr unsigned char header[] = {4,0,0,0,20,0,0,0,3,0,0,0,'G','N','U',0};
    if (memcmp(note, header, sizeof(header))) return Build::Unknown;
    const auto* id = note + sizeof(header);
    if (!memcmp(id, "\x47\xb7\xab\x40\x0a\xec\x5e\xd7\x3e\x7f\xaa\xd6\xf4\xd4\x1e\x59\x32\xbd\x6f\x0c", 20)) return Build::V331;
    if (!memcmp(id, "\xf8\x73\x6b\x9c\x8b\xa4\xeb\x84\xfc\xa0\xd0\x38\x96\xb9\x2c\x9a\x8c\xf1\x33\xe5", 20)) return Build::V341;
    return Build::Unknown;
}

// Constants remain pairs until bootstrap has identified the loaded image.
struct Rva {
    uint32_t v331, v341;
    operator uint64_t() const {
        if (active == Build::V341) return v341;
        if (active == Build::V331) return v331;
        return 0;
    }
};
}

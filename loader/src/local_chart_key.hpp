#pragma once
#include <stdint.h>
#include <stdio.h>

namespace local_chart {
inline bool needs_key(const void* level, const void* current, bool official,
                      bool artist, bool song, bool author) {
    return level && level == current && !official && !artist && !song && !author;
}

// A local statistics key, never a filename or a replacement for chart metadata.
// Hash UTF-16 units explicitly so the key is stable across process restarts.
inline void make_key(const uint16_t* path, int length, char (&out)[32]) {
    uint64_t id = 14695981039346656037ULL;
    for (int i=0; i<length; ++i) {
        id ^= path[i];
        id *= 1099511628211ULL;
    }
    snprintf(out, sizeof(out), "local-%016llx", (unsigned long long)id);
}
}

#include "hooks.hpp"
#include "util.hpp"
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <mutex>

// ---------------------------------------------------------------- helpers

static uint32_t read32(const void* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void write32(void* p, uint32_t v) { memcpy(p, &v, 4); }
static void write64(void* p, uint64_t v) { memcpy(p, &v, 8); }

static inline int64_t sext(int64_t v, int bits) {
    return (v << (64 - bits)) >> (64 - bits);
}

// Encode B / BL
static uint32_t enc_b(uint32_t base, int64_t target, uint64_t pc) {
    int64_t off = (target - (int64_t)pc) >> 2;
    if (off < -(1 << 25) || off >= (1 << 25)) return 0; // out of range
    return base | ((uint32_t)off & 0x03FFFFFF);
}

// Relocate one instruction from `src_pc` to `dst` (executed at `dst_pc`).
// Returns true on success.
static bool relocate_one(uint32_t insn, uint64_t src_pc, uint8_t* dst, uint64_t dst_pc) {
    // B / BL
    if ((insn & 0x7C000000) == 0x14000000) {
        uint32_t base = insn & 0xFC000000;
        int64_t target = (int64_t)src_pc + (sext(insn & 0x03FFFFFF, 26) << 2);
        uint32_t e = enc_b(base, target, dst_pc);
        if (!e) return false;
        write32(dst, e);
        return true;
    }
    // B.cond
    if ((insn & 0xFF000010) == 0x54000000) {
        int64_t target = (int64_t)src_pc + (sext((insn >> 5) & 0x7FFFF, 19) << 2);
        int64_t off = (target - (int64_t)dst_pc) >> 2;
        if (off < -(1 << 18) || off >= (1 << 18)) return false;
        write32(dst, (insn & 0xFF00001F) | (((uint32_t)off & 0x7FFFF) << 5));
        return true;
    }
    // CBZ / CBNZ
    if ((insn & 0x7E000000) == 0x34000000) {
        int64_t target = (int64_t)src_pc + (sext((insn >> 5) & 0x7FFFF, 19) << 2);
        int64_t off = (target - (int64_t)dst_pc) >> 2;
        if (off < -(1 << 18) || off >= (1 << 18)) return false;
        write32(dst, (insn & 0xFF00001F) | (((uint32_t)off & 0x7FFFF) << 5));
        return true;
    }
    // TBZ / TBNZ
    if ((insn & 0x7E000000) == 0x36000000) {
        int64_t target = (int64_t)src_pc + (sext((insn >> 5) & 0x3FFF, 14) << 2);
        int64_t off = (target - (int64_t)dst_pc) >> 2;
        if (off < -(1 << 13) || off >= (1 << 13)) return false;
        write32(dst, (insn & 0xFFF8001F) | (((uint32_t)off & 0x3FFF) << 5));
        return true;
    }
    // ADR / ADRP
    if ((insn & 0x1F000000) == 0x10000000) {
        int64_t imm = sext(((insn >> 29) & 0x3) | (((insn >> 5) & 0x7FFFF) << 2), 21);
        int64_t target;
        if (insn & 0x80000000) { // ADRP
            target = ((int64_t)src_pc & ~0xFFFLL) + (imm << 12);
            int64_t delta = target - ((int64_t)dst_pc & ~0xFFFLL);
            uint32_t immlo = ((uint32_t)delta >> 12) & 0x3;
            uint32_t immhi = ((uint32_t)delta >> 14) & 0x7FFFF;
            write32(dst, (insn & 0x9F00001F) | (immlo << 29) | (immhi << 5));
            return true;
        } else { // ADR
            target = (int64_t)src_pc + imm;
            int64_t delta = target - (int64_t)dst_pc;
            if (delta < -(1 << 20) || delta >= (1 << 20)) return false;
            uint32_t immlo = ((uint32_t)delta & 0x3);
            uint32_t immhi = ((uint32_t)delta >> 2) & 0x7FFFF;
            write32(dst, (insn & 0x9F00001F) | (immlo << 29) | (immhi << 5));
            return true;
        }
    }
    // LDR literal (w/x), LDRSW literal, PRFM literal
    if ((insn & 0x3B000000) == 0x18000000 ||
        (insn & 0x3B000000) == 0x58000000 ||
        (insn & 0x3B000000) == 0x98000000 ||
        (insn & 0x3B000000) == 0xD8000000) {
        int64_t target = (int64_t)src_pc + (sext((insn >> 5) & 0x7FFFF, 19) << 2);
        int64_t off = (target - (int64_t)dst_pc) >> 2;
        if (off < -(1 << 18) || off >= (1 << 18)) return false;
        write32(dst, (insn & 0xFF00001F) | (((uint32_t)off & 0x7FFFF) << 5));
        return true;
    }
    // everything else: copy as-is
    write32(dst, insn);
    return true;
}

static size_t page_size() {
    static const size_t size = static_cast<size_t>(getpagesize());
    return size;
}

static uint64_t page_floor(uint64_t address) {
    return address & ~(static_cast<uint64_t>(page_size()) - 1);
}

static uint64_t page_ceil(uint64_t address) {
    return page_floor(address + page_size() - 1);
}

static size_t trampoline_map_size() {
    return page_size();
}

// Find a free page near `target` (within +-100MB), preferring the closest.
static void* alloc_near_page(uint64_t target) {
    const uint64_t RANGE = 100ull * 1024 * 1024;
    uint64_t lo = (target > RANGE) ? (target - RANGE) : 0x10000;
    uint64_t hi = target + RANGE;

    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return nullptr;
    char line[512];
    struct Range { uint64_t s, e; };
    static Range ranges[4096];
    int n = 0;
    while (fgets(line, sizeof(line), f) && n < 4096) {
        uint64_t s, e;
        if (sscanf(line, "%lx-%lx", &s, &e) != 2) continue;
        if (e <= lo || s >= hi) continue;
        ranges[n].s = s; ranges[n].e = e; n++;
    }
    fclose(f);
    // sort by start
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            if (ranges[j].s < ranges[i].s) { Range t = ranges[i]; ranges[i] = ranges[j]; ranges[j] = t; }

    // Find a page-aligned gap closest to target.
    const size_t map_size = trampoline_map_size();
    uint64_t best = 0;
    uint64_t best_dist = UINT64_MAX;
    uint64_t cur = page_ceil(lo);
    for (int i = 0; i < n; i++) {
        if (ranges[i].s > cur && ranges[i].s - cur >= map_size) {
            uint64_t mid = cur + (ranges[i].s - cur) / 2;
            uint64_t d = mid > target ? mid - target : target - mid;
            if (d < best_dist) { best_dist = d; best = cur; }
        }
        if (ranges[i].e > cur) cur = page_ceil(ranges[i].e);
    }
    if (hi > cur && hi - cur >= map_size) {
        uint64_t mid = cur + (hi - cur) / 2;
        uint64_t d = mid > target ? mid - target : target - mid;
        if (d < best_dist) { best_dist = d; best = cur; }
    }
    if (!best) return nullptr;

    void* p = mmap((void*)best, map_size, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) return nullptr;
    return p;
}

// Rewrite a single 32-bit instruction at an arbitrary address (used to
// patch unconditional branches inside game functions).
void patch_write_u32(void* addr, uint32_t insn) {
    const uint64_t page = page_floor(reinterpret_cast<uint64_t>(addr));
    const size_t length = page_ceil(reinterpret_cast<uint64_t>(addr) + sizeof(insn)) - page;
    if (mprotect((void*)page, length, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGE("patch: mprotect failed for %p", addr);
        return;
    }
    write32(addr, insn);
    __builtin___clear_cache((char*)addr, (char*)addr + 4);
    mprotect((void*)page, length, PROT_READ | PROT_EXEC);
    LOGI("patch: wrote %08x @ %p", insn, addr);
}

void* hook_install(void* target, void* handler) {
    return hook_publish(target, handler, nullptr);
}

// Each hook owns 16 bytes for the veneer and 8 for the trampoline.
// Keep slots cache-line aligned. Published slots live for the process lifetime.
// The next slot is committed only after a successful installation.
namespace {
constexpr size_t slot_size = 64;
constexpr size_t trampoline_offset = 32;
static_assert(trampoline_offset >= 16 && trampoline_offset + 8 <= slot_size);
struct HookPage {
    uint8_t* base;
    size_t used;
    uint8_t* candidate(uint64_t target) const {
        if (!base || used + slot_size > trampoline_map_size()) return nullptr;
        auto* slot = base + used;
        if (!enc_b(0x14000000, uint64_t(slot), target) ||
            !enc_b(0x14000000, target + 4, uint64_t(slot + trampoline_offset + 4)))
            return nullptr;
        return slot;
    }
};
std::mutex install_lock;
HookPage pages[64]{};

HookPage* reserve_page(uint64_t target) {
    HookPage* empty = nullptr;
    for (auto& page : pages) {
        if (page.candidate(target)) return &page;
        if (!page.base && !empty) empty = &page;
    }
    if (!empty) return nullptr;
    empty->base = static_cast<uint8_t*>(alloc_near_page(target));
    if (!empty->base) return nullptr;
    if (!empty->candidate(target)) {
        munmap(empty->base, trampoline_map_size());
        empty->base = nullptr;
        return nullptr;
    }
    LOGI("hook: shared page %p (%zu slots)", empty->base, trampoline_map_size()/slot_size);
    return empty;
}
}

void* hook_publish(void* target, void* handler, void* original_slot) {
    if (!target || !handler || (uintptr_t(target) & 3)) return nullptr;
    uint64_t t = (uint64_t)target;

    std::lock_guard<std::mutex> lock(install_lock);
    auto* pool = reserve_page(t);
    auto* np = pool ? pool->candidate(t) : nullptr;
    if (!np) { LOGE("hook: no near page for %p", target); return nullptr; }

    // veneer at np+0: LDR X16,#8 ; BR X16 ; .quad handler
    write32(np, 0x58000050);                 // ldr x16, #8
    write32((uint8_t*)np + 4, 0xD61F0200);   // br x16
    write64((uint8_t*)np + 8, (uint64_t)handler);
    __builtin___clear_cache((char*)np, (char*)np + 16);

    uint8_t* tramp = np + trampoline_offset;
    uint32_t insn0 = read32(target);

    const uint64_t page = page_floor(t);
    const size_t length = page_ceil(t + 4) - page;

    if (mprotect((void*)page, length, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGE("hook: mprotect failed %p", (void*)page);
        return nullptr;
    }

    // Unity may already be running. Publish the original before redirecting
    // execution, and change only one aligned instruction on the live page.
    uint32_t jump = enc_b(0x14000000, uint64_t(np), t);
    uint32_t back = enc_b(0x14000000, t + 4, uint64_t(tramp + 4));
    if (!jump || !back || (t & 3) ||
        !relocate_one(insn0, t, tramp, uint64_t(tramp))) {
        mprotect((void*)page, length, PROT_READ | PROT_EXEC);
        return nullptr;
    }
    write32(tramp + 4, back);
    __builtin___clear_cache((char*)tramp, (char*)tramp + 8);
    pool->used += slot_size;
    if (original_slot) memcpy(original_slot, &tramp, sizeof(tramp));
    __atomic_store_n(static_cast<uint32_t*>(target), jump, __ATOMIC_RELEASE);
    __builtin___clear_cache((char*)target, (char*)target + 4);
    mprotect((void*)page, length, PROT_READ | PROT_EXEC);
    LOGI("hook: installed %p -> %p", target, handler);
    return tramp;
}

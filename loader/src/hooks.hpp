#pragma once
#include <stdint.h>
#include <stddef.h>

// AArch64 live hooks replace one instruction. Use hook_bind for callbacks
// that need the original immediately, including the first concurrent call.
void* hook_publish(void* target, void* handler, void* original_slot);
template<class Fn>
bool hook_bind(Fn& original, void* target, void* handler) {
    static_assert(sizeof(Fn) == sizeof(void*));
    return hook_publish(target, handler, &original) != nullptr;
}

// Returns trampoline (callable original) or nullptr on failure.
// On failure, reason is logged.
void* hook_install(void* target, void* handler);
bool  hook_uninstall(void* target, void* trampoline);

// Rewrite a single 32-bit instruction at an arbitrary address (used to
// patch unconditional branches inside game functions).
void patch_write_u32(void* addr, uint32_t insn);

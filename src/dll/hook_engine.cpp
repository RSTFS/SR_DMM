// hook_engine.cpp —— 后端适配实现
#include "hook_engine.h"
#include "dm_patch.h"
#include "../core/dm_diag.h"
#if DMM_HOOK_BACKEND == 2
#include <safetyhook.hpp>
#include <expected>
#include <utility>
#endif

#if DMM_HOOK_BACKEND == 1
#include "mhook/MinHook.h"
#endif

namespace hookeng {

#if DMM_HOOK_BACKEND == 1
static bool s_init = false;
static bool EnsureInit() {
    if (s_init) return true;
    MH_STATUS st = MH_Initialize();
    if (st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED) { s_init = true; return true; }
    diag::DLOGE("D051a", "MinHook \u521d\u59cb\u5316\u5931\u8d25 %d", (int)st);
    return false;
}
bool Install(unsigned long rva, void* hookFn, void** tramp) {
    if (!EnsureInit()) return false;
    BYTE* t = (BYTE*)patch::RvaToPtrDbg(rva);
    if (!t) return false;
    LPVOID orig = nullptr;
    MH_STATUS st = MH_CreateHook((LPVOID)t, hookFn, &orig);
    if (st != MH_OK) { diag::DLOGE("D051a", "MH_CreateHook %d", (int)st); return false; }
    st = MH_EnableHook((LPVOID)t);
    if (st != MH_OK) { diag::DLOGE("D051a", "MH_EnableHook %d", (int)st); return false; }
    *tramp = orig;
    return true;
}
bool Remove(unsigned long rva) {
    BYTE* t = (BYTE*)patch::RvaToPtrDbg(rva);
    if (!t) return false;
    return MH_RemoveHook((LPVOID)t) == MH_OK;
}
void RemoveAll() { if (s_init) MH_DisableHook(MH_ALL_HOOKS); }
const char* BackendName() { return "MinHook"; }

#elif DMM_HOOK_BACKEND == 2
// SafetyHook 后端（C++23 + Zydis）
struct SHRec { unsigned long rva; safetyhook::InlineHook hook; bool used; };
static SHRec s_sh[32];
static int   s_shN = 0;

bool Install(unsigned long rva, void* hookFn, void** tramp) {
    for (int i = 0; i < s_shN; ++i)
        if (s_sh[i].rva == rva && s_sh[i].used) { *tramp = (void*)s_sh[i].hook.trampoline().address(); return true; }
    BYTE* t = (BYTE*)patch::RvaToPtrDbg(rva);
    if (!t) { diag::DLOGE("D051b", "SafetyHook: RvaToPtr null rva=0x%X", rva); return false; }
    auto r = safetyhook::InlineHook::create((void*)t, hookFn);
    if (!r) { diag::DLOGE("D051b", "SafetyHook create \u5931\u8d25 rva=0x%X", rva); return false; }
    if (s_shN < 32) { s_sh[s_shN].rva = rva; s_sh[s_shN].hook = std::move(*r); s_sh[s_shN].used = true; ++s_shN; }
    *tramp = (void*)s_sh[s_shN-1].hook.trampoline().address();
    diag::DLOGI("D051b", "SafetyHook \u5df2\u5b89\u88c5 rva=0x%X tramp=%08X", rva, (unsigned)*tramp);
    return true;
}
bool Remove(unsigned long rva) {
    for (int i = 0; i < s_shN; ++i)
        if (s_sh[i].rva == rva && s_sh[i].used) { s_sh[i].hook = {}; s_sh[i].used = false; return true; }
    return false;
}
void RemoveAll() { for (int i = 0; i < s_shN; ++i) if (s_sh[i].used) { s_sh[i].hook = {}; s_sh[i].used = false; } }
const char* BackendName() { return "SafetyHook"; }

#else
bool Install(unsigned long rva, void* hookFn, void** tramp) {
    return patch::InstallDetourRaw(rva, hookFn, tramp);
}
bool Remove(unsigned long rva) { return patch::RestoreRva((DWORD)rva); }
void RemoveAll() { patch::RestoreAll(); }
const char* BackendName() { return "RawDetour"; }
#endif

} // namespace hookeng

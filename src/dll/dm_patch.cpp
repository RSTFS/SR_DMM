// dm_patch.cpp - 代码段内联补丁（NOP/JMP/强制返回）
#include "dm_patch.h"
#include "mhook/MinHook.h"
#include "../core/dm_offsets_generated.h"
#include <string.h>

int LdLength32(const unsigned char* c, int max);

namespace patch {

struct Entry { DWORD rva; BYTE old[16]; BYTE len; bool used; };
static Entry g_e[32];
static int   g_n = 0;

static BYTE* RvaToPtr(DWORD rva) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return nullptr;
    return (BYTE*)ga + (rva - 0x10000000);   // ImageBase 0x10000000
}

bool WriteRva(DWORD rva, const void* bytes, int len) {
    BYTE* p = RvaToPtr(rva);
    if (!p || len <= 0 || len > 16) return false;
    DWORD oldProt = 0;
    if (!VirtualProtect(p, len, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    bool tracked = false;
    for (int i = 0; i < g_n; ++i) if (g_e[i].rva == rva) { tracked = true; break; }
    if (!tracked && g_n < 32) {
        g_e[g_n].rva = rva; g_e[g_n].len = (BYTE)len; g_e[g_n].used = true;
        memcpy(g_e[g_n].old, p, len);
        ++g_n;
    }
    memcpy(p, bytes, len);
    FlushInstructionCache(GetCurrentProcess(), p, len);
    VirtualProtect(p, len, oldProt, &oldProt);
    return true;
}

bool RestoreRva(DWORD rva) {
    BYTE* p = nullptr;
    for (int i = 0; i < g_n; ++i) {
        if (!g_e[i].used || g_e[i].rva != rva) continue;
    p = RvaToPtr(rva);
        if (!p) return false;
        DWORD oldProt = 0;
        if (!VirtualProtect(p, g_e[i].len, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
        memcpy(p, g_e[i].old, g_e[i].len);
        FlushInstructionCache(GetCurrentProcess(), p, g_e[i].len);
        VirtualProtect(p, g_e[i].len, oldProt, &oldProt);
        g_e[i].used = false;
        return true;
    }
    return false;
}

void RestoreAll() {
    for (int i = 0; i < g_n; ++i) if (g_e[i].used) RestoreRva(g_e[i].rva);
}

bool ForceTrue(DWORD rva) {
    const BYTE code[] = { 0xB0, 0x01, 0xC3 };   // mov al,1 ; ret
    return WriteRva(rva, code, sizeof(code));
}

bool ForceReturn(DWORD rva) {
    const BYTE code[] = { 0xC3 };
    return WriteRva(rva, code, sizeof(code));
}

bool InstallDetour(DWORD rva, void* hookFn, int copyLen, void** tramp) {
    static bool inited = false;
    if (!inited) { if (MH_Initialize() != MH_OK) return false; inited = true; }
    BYTE* target = RvaToPtr(rva);
    if (!target) return false;
    // 记录原始字节，便于全量还原
    if (g_n < 32) {
        g_e[g_n].rva = rva; g_e[g_n].len = 8; g_e[g_n].used = true;
        memcpy(g_e[g_n].old, target, 8); ++g_n;
    }
    LPVOID orig = nullptr;
    if (MH_CreateHook((LPVOID)target, hookFn, &orig) != MH_OK) return false;
    if (MH_EnableHook((LPVOID)target) != MH_OK) return false;
    *tramp = orig;
    (void)copyLen;   // MinHook 自行做指令长度分析
    return true;
}

} // namespace patch

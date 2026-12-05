// dm_patch.cpp - 代码段内联补丁（NOP/JMP/强制返回）
#include "dm_patch.h"
#include "../core/dm_diag.h"
#include <tlhelp32.h>
#include "mhook/MinHook.h"
#include "../core/dm_offsets_generated.h"
#include <string.h>

int LdLength32(const unsigned char* c, int max);

namespace patch {

static void diag_MhLog(const char* what, int code) {
    diag::DLOGE("D048c", "%s code=%d", what, code);
}



struct Entry { DWORD rva; BYTE old[16]; BYTE len; bool used; };
static Entry g_e[32];
static int   g_n = 0;

// GameAssembly.dll 带 DYNAMICBASE（实测 DllCharacteristics=0x140），
// 加载基址几乎不会是首选 0x10000000。必须用「实际基址 + (rva - PE ImageBase)」，
// 否则所有 hook / 补丁都会算到错误地址，MH_CreateHook 触碰非法内存 → 静默失败。
static BYTE* RvaToPtr(DWORD rva) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return nullptr;
    // dump 的 RVA 是「相对镜像基址」的偏移（例：RVA 0x16B87E0 / VA 0x116B87E0，
    // 且 VA = ImageBase(0x10000000) + RVA）。因此进程内地址 = 实际模块基址 + RVA。
    // 注意：不能再减 ImageBase —— 之前两版都多减了一次，算到 0x016B87E0 这种
    // 未映射地址，MH_CreateHook 直接 AV（0xC0000005）。
    return (BYTE*)ga + rva;
}

// 供诊断：报告实际基址与首选基址的差值
void* RvaToPtrDbg(unsigned long rva) { return (void*)RvaToPtr((DWORD)rva); }

unsigned long ModuleSlide() {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return 0;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)ga;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)((BYTE*)ga + dos->e_lfanew);
    return (DWORD)ga - nt->OptionalHeader.ImageBase;
}

static bool ProtectMem(void* addr, size_t size, DWORD newProt, DWORD* oldProt);

bool WriteRva(DWORD rva, const void* bytes, int len) {
    BYTE* p = RvaToPtr(rva);
    if (!p || len <= 0 || len > 16) return false;
    DWORD oldProt = 0;
    if (!ProtectMem(p, len, PAGE_EXECUTE_READWRITE, &oldProt)) {
        diag_MhLog("WriteRva ProtectMem", (int)GetLastError());
        return false;
    }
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

// 改内存保护：VirtualProtect 在 il2cpp 镜像段上会返回 87(ERROR_INVALID_PARAMETER)，
// 改用 ntdll!NtProtectVirtualMemory（内核路径，对镜像段同样有效）。
// 改内存保护（多策略）：代码段实测 MEM_MAPPED(0x40000) + PAGE_EXECUTE_READ(0x20)，
// 直接要 EXECUTE_READWRITE 会被拒(0xC0000045)。文件映射视图必须用 WRITECOPY 语义。
typedef long (__stdcall *PFN_NtProtect)(void*, void**, unsigned long*, unsigned long, unsigned long*);

static PFN_NtProtect GetNtProtect() {
    static PFN_NtProtect p = nullptr;
    if (!p) {
        HMODULE nt = GetModuleHandleA("ntdll.dll");
        if (nt) p = (PFN_NtProtect)GetProcAddress(nt, "NtProtectVirtualMemory");
    }
    return p;
}

static bool ProtectMem(void* addr, size_t size, DWORD newProt, DWORD* oldProt) {
    DWORD op = 0;
    MEMORY_BASIC_INFORMATION mbi; ZeroMemory(&mbi, sizeof(mbi));
    VirtualQuery(addr, &mbi, sizeof(mbi));
    DWORD tries[3]; int tn = 0;
    tries[tn++] = newProt;
    if (newProt != PAGE_EXECUTE_WRITECOPY) tries[tn++] = PAGE_EXECUTE_WRITECOPY;
    tries[tn++] = PAGE_EXECUTE_READWRITE;
    for (int i = 0; i < tn; ++i) {
        DWORD prot = tries[i];
        if (VirtualProtect(addr, size, prot, &op)) {
            if (oldProt) *oldProt = op;
            diag::DLOGI("D048d", "VP ok prot=0x%X type=0x%X orig=0x%X", prot, (unsigned)mbi.Type, (unsigned)mbi.Protect);
            return true;
        }
        DWORD e = GetLastError();
        PFN_NtProtect pNt = GetNtProtect();
        if (pNt) {
            void* base = addr; unsigned long sz = (unsigned long)size, np = prot, o2 = 0;
            long st = pNt(GetCurrentProcess(), &base, &sz, np, &o2);
            if (st == 0) {
                if (oldProt) *oldProt = (DWORD)o2;
                diag::DLOGI("D048d", "Nt ok prot=0x%X type=0x%X orig=0x%X", prot, (unsigned)mbi.Type, (unsigned)mbi.Protect);
                return true;
            }
            diag::DLOGI("D048d", "prot=0x%X VP=%d NT=0x%X type=0x%X orig=0x%X", prot, (int)e, (unsigned)st, (unsigned)mbi.Type, (unsigned)mbi.Protect);
        }
    }
    return false;
}
// 自实现内联 detour（不依赖 MinHook 的全局钩子表）：
// 绕过 ALREADY_CREATED 问题，且幂等——若目标首字节已是我们的 E9 且指向同一 hookFn，
// 直接把已保存的 trampoline 返回。
static struct { DWORD rva; void* tramp; void* hook; } g_raw[32];
static int g_rawN = 0;

// 打补丁期间挂起其它线程，保证写入原子性（借鉴 SlimDetours）
static int SuspendAllOthers(HANDLE* out, int cap) {
    int n = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 te; te.dwSize = sizeof(te);
    DWORD pid = GetCurrentProcessId(), self = GetCurrentThreadId();
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
            HANDLE h = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
            if (h && SuspendThread(h) != (DWORD)-1 && n < cap) out[n++] = h;
            else if (h) CloseHandle(h);
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
    return n;
}
static void ResumeAll(HANDLE* h, int n) {
    for (int i = 0; i < n; ++i) { ResumeThread(h[i]); CloseHandle(h[i]); }
}

bool ProtectMemEx(void* addr, size_t size, DWORD newProt, DWORD* oldProt) {
    return ProtectMem(addr, size, newProt, oldProt);
}

bool InstallDetourRaw(DWORD rva, void* hookFn, void** tramp) {
    BYTE* target = RvaToPtr(rva);
    if (!target) { diag_MhLog("Raw: RvaToPtr null", 0); return false; }

    // 诊断：目标页的实际状态/保护，判断是否被内核守护
    {
        MEMORY_BASIC_INFORMATION mbi;
        ZeroMemory(&mbi, sizeof(mbi));
        if (VirtualQuery(target, &mbi, sizeof(mbi))) {
            diag::DLOGI("D048d", "page addr=%08X state=0x%X protect=0x%X type=0x%X",
                        (unsigned)target, (unsigned)mbi.State, (unsigned)mbi.Protect, (unsigned)mbi.Type);
        }
    }

    for (int i = 0; i < g_rawN; ++i) {
        if (g_raw[i].rva == rva) {
            *tramp = g_raw[i].tramp;
            diag::DLOGI("D048c", "Raw \u5df2\u5b89\u88c5\u8fc7 rva=0x%X tramp=%08X", rva, (unsigned)g_raw[i].tramp);
            return true;
        }
    }

    // 计算需要整体搬迁的指令长度（>=5 字节）
    int need = 0;
    while (need < 5) {
        int l = LdLength32(target + need, 16);
        if (l <= 0) { diag_MhLog("Raw: LdLength32 fail", need); return false; }
        need += l;
        if (need > 24) { diag_MhLog("Raw: too many bytes", need); return false; }
    }

    BYTE* tr = (BYTE*)VirtualAlloc(nullptr, need + 8, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tr) { diag_MhLog("Raw: VirtualAlloc", (int)GetLastError()); return false; }
    memcpy(tr, target, need);
    tr[need] = 0xE9;
    *(DWORD*)(tr + need + 1) = (DWORD)(target + need) - (DWORD)(tr + need + 5);

    HANDLE ths[256]; int tn = SuspendAllOthers(ths, 256);
    DWORD oldProt = 0;
    if (!ProtectMem(target, need, PAGE_EXECUTE_READWRITE, &oldProt)) {
        diag_MhLog("Raw: ProtectMem", (int)GetLastError());
        ResumeAll(ths, tn);
        VirtualFree(tr, 0, MEM_RELEASE);
        return false;
    }
    target[0] = 0xE9;
    *(DWORD*)(target + 1) = (DWORD)hookFn - (DWORD)(target + 5);
    for (int i = 5; i < need; ++i) target[i] = 0x90;
    FlushInstructionCache(GetCurrentProcess(), target, need);
    VirtualProtect(target, need, oldProt, &oldProt);

    if (g_rawN < 32) { g_raw[g_rawN].rva = rva; g_raw[g_rawN].tramp = tr; g_raw[g_rawN].hook = hookFn; ++g_rawN; }
    *tramp = tr;
    diag::DLOGI("D048c", "Raw \u5b89\u88c5\u6210\u529f rva=0x%X need=%d tramp=%08X", rva, need, (unsigned)tr);
    return true;
}

// hook 注册表：同一 RVA 只创建一次，重复调用复用已有 trampoline。
// 关键：DLL 被 PIN 在游戏进程内，GUI 反复开关不会卸载 DLL，MinHook 的钩子表
// 会跨 GUI 会话保留；不加注册表就会拿到 MH_ERROR_ALREADY_CREATED(3) 且丢失 orig。
static struct { DWORD rva; void* orig; } g_hooks[32];
static int g_hookN = 0;

bool InstallDetour(DWORD rva, void* hookFn, int copyLen, void** tramp) {
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        diag_MhLog("MH_Initialize", (int)st); return false;
    }
    BYTE* target = RvaToPtr(rva);
    if (!target) { diag_MhLog("RvaToPtr null", 0); return false; }

    // 已注册过：直接启用并复用 orig
    for (int i = 0; i < g_hookN; ++i) {
        if (g_hooks[i].rva == rva) {
            st = MH_EnableHook((LPVOID)target);
            if (st != MH_OK && st != MH_ERROR_ENABLED) { diag_MhLog("MH_EnableHook(reuse)", (int)st); return false; }
            *tramp = g_hooks[i].orig;
            return true;
        }
    }

    if (g_n < 32) {
        g_e[g_n].rva = rva; g_e[g_n].len = 8; g_e[g_n].used = true;
        memcpy(g_e[g_n].old, target, 8); ++g_n;
    }
    LPVOID orig = nullptr;
    st = MH_CreateHook((LPVOID)target, hookFn, &orig);
    if (st == MH_ERROR_ALREADY_CREATED) {
        // 本进程内此前已建过（旧 DLL 实例遗留）：无法取回 orig，只能报错
        diag_MhLog("MH_CreateHook ALREADY_CREATED(\u65e0orig)", (int)st); return false;
    }
    if (st != MH_OK) { diag_MhLog("MH_CreateHook", (int)st); return false; }
    st = MH_EnableHook((LPVOID)target);
    if (st != MH_OK) { diag_MhLog("MH_EnableHook", (int)st); return false; }
    if (g_hookN < 32) { g_hooks[g_hookN].rva = rva; g_hooks[g_hookN].orig = orig; ++g_hookN; }
    *tramp = orig;
    (void)copyLen;
    return true;
}

} // namespace patch

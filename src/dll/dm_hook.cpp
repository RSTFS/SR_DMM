// dm_hook.cpp - IAT-level network hooks (ws2_32 capture + BRMS resolve observation)
#include "dm_hook.h"
#include "dm_bridge.h"
#include "../core/dm_diag.h"
#include <stdio.h>
#include <string.h>
#include <intrin.h>
#include <tlhelp32.h>

// ---------------------------------------------------------------------------
// 网络钩子（IAT 级）：BRMS 上报拦截 + 游戏收发观测
// 不写 trampoline：直接改目标模块导入表，原指针保存后透传
// ---------------------------------------------------------------------------
typedef UINT_PTR DmmSocket;
struct DmmWSABuf { ULONG len; char* buf; };

typedef int (WINAPI* PFN_send)(DmmSocket, const char*, int, int);
typedef int (WINAPI* PFN_sendto)(DmmSocket, const char*, int, int, const void*, int);
typedef int (WINAPI* PFN_WSASend)(DmmSocket, DmmWSABuf*, ULONG, ULONG*, ULONG, void*, void*);
typedef int (WINAPI* PFN_WSASendTo)(DmmSocket, DmmWSABuf*, ULONG, ULONG*, ULONG, const void*, int, void*, void*);
typedef int (WINAPI* PFN_recv)(DmmSocket, char*, int, int);
typedef int (WINAPI* PFN_recvfrom)(DmmSocket, char*, int, int, void*, int*);
typedef int (WINAPI* PFN_WSARecvFrom)(DmmSocket, DmmWSABuf*, ULONG, ULONG*, ULONG*, void*, int*, void*, void*);
typedef int (WINAPI* PFN_WSARecv)(DmmSocket, DmmWSABuf*, ULONG, ULONG*, ULONG*, void*, void*);

static PFN_send     g_o_send = nullptr;
static PFN_sendto   g_o_sendto = nullptr;
static PFN_WSASend  g_o_WSASend = nullptr;
static PFN_WSASendTo g_o_WSASendTo = nullptr;
static PFN_recv     g_o_recv = nullptr;
static PFN_sendto   g_o_sendto2 = nullptr;
static PFN_recvfrom g_o_recvfrom = nullptr;
static PFN_WSARecvFrom g_o_WSARecvFrom = nullptr;
static PFN_WSASendTo g_o_WSASendTo2 = nullptr;
static PFN_WSARecv  g_o_WSARecv = nullptr;
// 真实函数统一从 ws2_32 导出解析：避免不同模块从不同 DLL(wsock32/mswsock) 导入时调错
static HMODULE g_ws2 = nullptr;
static int     g_ws2Ready = 0;

static void EnsureWs2() {
    if (g_ws2Ready) return;
    g_ws2 = LoadLibraryA("ws2_32.dll");
    if (g_ws2) {
        g_o_send      = (PFN_send)GetProcAddress(g_ws2, "send");
        g_o_sendto    = (PFN_sendto)GetProcAddress(g_ws2, "sendto");
        g_o_WSASend   = (PFN_WSASend)GetProcAddress(g_ws2, "WSASend");
        g_o_WSASendTo = (PFN_WSASendTo)GetProcAddress(g_ws2, "WSASendTo");
        g_o_recv      = (PFN_recv)GetProcAddress(g_ws2, "recv");
        g_o_recvfrom  = (PFN_recvfrom)GetProcAddress(g_ws2, "recvfrom");
        g_o_WSARecv   = (PFN_WSARecv)GetProcAddress(g_ws2, "WSARecv");
    }
    g_ws2Ready = 1;
}

volatile long g_blockReport = 0;    // 1 = 丢弃 BRMS 出站包
static volatile long g_outHits = 0, g_inHits = 0;
volatile long g_netLog = 1;
static unsigned g_outPkts = 0, g_inPkts = 0;
static unsigned long long g_outBytes = 0, g_inBytes = 0;
void NetStats(unsigned* op, unsigned long long* ob, unsigned* ip, unsigned long long* ib) {
    if (op) *op = g_outPkts; if (ob) *ob = g_outBytes;
    if (ip) *ip = g_inPkts; if (ib) *ib = g_inBytes;
}         // 是否记录（默认开）

// 判断调用方是否是 BRMS（只拦它的出站包，别动游戏自己的流量）
static bool CallerIsBrms() {
    void* ra = _ReturnAddress();
    HMODULE m = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)ra, &m)) return false;
    char path[MAX_PATH] = { 0 };
    GetModuleFileNameA(m, path, MAX_PATH);
    const char* name = strrchr(path, 92);
    name = name ? name + 1 : path;
    return _stricmp(name, "brms.dll") == 0;
}

static void HexHead(const char* p, int n, char* out, int cap) {
    int w = 0;
    for (int i = 0; i < n && i < 8 && w + 3 < cap; ++i)
        w += _snprintf_s(out + w, cap - w, _TRUNCATE, "%02X ", (unsigned char)p[i]);
    out[w] = 0;
}

static int WINAPI Hook_send(DmmSocket s, const char* buf, int len, int flags) {
    EnsureWs2();
    InterlockedIncrement(&g_outHits);
    if (len > 0) { ++g_outPkts; g_outBytes += (unsigned long long)len; }
    if (g_netLog && (g_outHits <= 5 || g_outHits % 40 == 0)) {
        char hx[40]; HexHead(buf, len, hx, sizeof(hx));
        BridgeLog("OUT send %d B [%s]", len, hx);
    }
    if (g_blockReport && CallerIsBrms()) return len;
    return g_o_send ? g_o_send(s, buf, len, flags) : -1;
}

static int WINAPI Hook_WSASend(DmmSocket s, DmmWSABuf* b, ULONG n, ULONG* sent,
                               ULONG fl, void* ov, void* fn) {
    InterlockedIncrement(&g_outHits);
    if (g_netLog && (g_outHits <= 5 || g_outHits % 40 == 0)) {
        ULONG total = 0;
        for (ULONG i = 0; i < n; ++i) total += b[i].len;
        char hx[40]; HexHead(b[0].buf, (int)b[0].len, hx, sizeof(hx));
        BridgeLog("OUT wsasend %u B [%s]", total, hx);
    }
    if (g_blockReport && CallerIsBrms()) {
        if (ov == nullptr) {                       // 同步调用：可直接伪装成功
            ULONG total = 0;
            for (ULONG i = 0; i < n; ++i) total += b[i].len;
            if (sent) *sent = total;
            return 0;
        }
        // overlapped：不透传也不伪造完成事件，避免调用方等 IOCP 卡死
        BridgeLog("WARN overlapped WSASend 放行（拦截模式仅支持同步发送）");
    }
    return g_o_WSASend ? g_o_WSASend(s, b, n, sent, fl, ov, fn) : -1;
}

static int WINAPI Hook_sendto(DmmSocket s, const char* buf, int len, int fl, const void* to, int tolen) {
    EnsureWs2();
    InterlockedIncrement(&g_outHits);
    if (g_netLog && (g_outHits <= 5 || g_outHits % 40 == 0)) {
        char hx[40]; HexHead(buf, len, hx, sizeof(hx));
        BridgeLog("OUT sendto %d B [%s]", len, hx);
    }
    return g_o_sendto2 ? g_o_sendto2(s, buf, len, fl, to, tolen) : -1;
}

static int WINAPI Hook_WSASendTo(DmmSocket s, DmmWSABuf* b, ULONG n, ULONG* sent, ULONG fl,
                                 const void* to, int tolen, void* ov, void* fn) {
    EnsureWs2();
    InterlockedIncrement(&g_outHits);
    if (g_netLog && (g_outHits <= 5 || g_outHits % 40 == 0)) {
        ULONG total = 0;
        for (ULONG i = 0; i < n; ++i) total += b[i].len;
        char hx[40]; HexHead(b[0].buf, (int)b[0].len, hx, sizeof(hx));
        BridgeLog("OUT wsasendto %u B [%s]", total, hx);
    }
    return g_o_WSASendTo2 ? g_o_WSASendTo2(s, b, n, sent, fl, to, tolen, ov, fn) : -1;
}

static int WINAPI Hook_recvfrom(DmmSocket s, char* buf, int len, int fl, void* from, int* fromlen) {
    EnsureWs2();
    int r = g_o_recvfrom ? g_o_recvfrom(s, buf, len, fl, from, fromlen) : -1;
    InterlockedIncrement(&g_inHits);
    if (r > 0) { ++g_inPkts; g_inBytes += (unsigned long long)r; }
    if (g_netLog && r > 0 && (g_inHits <= 5 || g_inHits % 60 == 0)) {
        char hx[40]; HexHead(buf, r, hx, sizeof(hx));
        BridgeLog("IN  recvfrom %d B [%s]", r, hx);
    }
    return r;
}

static int WINAPI Hook_recv(DmmSocket s, char* buf, int len, int flags) {
    EnsureWs2();
    int r = g_o_recv ? g_o_recv(s, buf, len, flags) : -1;
    InterlockedIncrement(&g_inHits);
    if (g_netLog && r > 0 && (g_inHits <= 5 || g_inHits % 60 == 0)) {
        char hx[40]; HexHead(buf, r, hx, sizeof(hx));
        BridgeLog("IN  recv %d B [%s]", r, hx);
    }
    return r;
}

static int WINAPI Hook_WSARecv(DmmSocket s, DmmWSABuf* b, ULONG n, ULONG* got,
                               ULONG* fl, void* ov, void* fn) {
    EnsureWs2();
    int r = g_o_WSARecv ? g_o_WSARecv(s, b, n, got, fl, ov, fn) : -1;
    InterlockedIncrement(&g_inHits);
    if (g_netLog && got && *got && (g_inHits <= 5 || g_inHits % 60 == 0))
        BridgeLog("IN  wsarecv %u B", *got);
    return r;
}

// 在模块导入表里替换函数

// Track patched IAT slots so they can be restored on shutdown.
struct IatSlot { void** slot; void* orig; };
static IatSlot g_iatSlots[64];
static int g_iatCount = 0;

void RestoreIatHooks() {
    for (int i = 0; i < g_iatCount; ++i) {
        if (!g_iatSlots[i].slot) continue;
        __try { *g_iatSlots[i].slot = g_iatSlots[i].orig; } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    g_iatCount = 0;
}

int PatchIatOf(HMODULE mod, const char* dll, const char* fn, void* hook, void** orig) {
    DWORD base = (DWORD)(uintptr_t)mod;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    DWORD impRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!impRva) return 0;
    int patched = 0;
    IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + impRva);
    for (; imp->Name; ++imp) {
        const char* dn = (const char*)(base + imp->Name);
        if (_stricmp(dn, dll) != 0) continue;
        IMAGE_THUNK_DATA* th = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        IMAGE_THUNK_DATA* iat = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; th->u1.AddressOfData; ++th, ++iat) {
            if (th->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
            IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + th->u1.AddressOfData);
            if (strcmp((const char*)ibn->Name, fn) != 0) continue;
            DWORD old = 0;
            if (!VirtualProtect(&iat->u1.Function, 4, PAGE_READWRITE, &old)) continue;
            if (orig && !*orig) *orig = (void*)(uintptr_t)iat->u1.Function;
            // remember slot so shutdown can restore it (dangling hook == crash on exit)
            if (g_iatCount < 64) { g_iatSlots[g_iatCount].slot = (void**)&iat->u1.Function; g_iatSlots[g_iatCount].orig = (void*)(uintptr_t)iat->u1.Function; ++g_iatCount; }
            iat->u1.Function = (DWORD)(uintptr_t)hook;
            VirtualProtect(&iat->u1.Function, 4, old, &old);
            ++patched;
        }
    }
    return patched;
}

static void PatchModule(HMODULE m, int* total) {
    if (!m) return;
    const char* dlls[] = { "WS2_32.dll", "ws2_32.dll", "WSOCK32.dll", "wsock32.dll", "MSWSOCK.dll", "mswsock.dll" };
    for (int i = 0; i < 6; ++i) {
        *total += PatchIatOf(m, dlls[i], "send",       (void*)Hook_send,       (void**)&g_o_send);
        *total += PatchIatOf(m, dlls[i], "WSASend",    (void*)Hook_WSASend,    (void**)&g_o_WSASend);
        *total += PatchIatOf(m, dlls[i], "recv",       (void*)Hook_recv,       (void**)&g_o_recv);
        *total += PatchIatOf(m, dlls[i], "WSARecv",    (void*)Hook_WSARecv,    (void**)&g_o_WSARecv);
        *total += PatchIatOf(m, dlls[i], "sendto",     (void*)Hook_sendto,     (void**)&g_o_sendto2);
        *total += PatchIatOf(m, dlls[i], "WSASendTo",  (void*)Hook_WSASendTo,  (void**)&g_o_WSASendTo2);
        *total += PatchIatOf(m, dlls[i], "recvfrom",   (void*)Hook_recvfrom,   (void**)&g_o_recvfrom);
    }
}

#if 0  // legacy net hooks (unused)
void InstallNetHooks() {
    int total = 0, mods = 0;

    // 1) 先扫已知重点模块
    const char* named[] = { "BRMS.dll", "brms.dll", "GameAssembly.dll", "UnityPlayer.dll" };
    for (int i = 0; i < 4; ++i) {
        HMODULE m = GetModuleHandleA(named[i]);
        if (m) { PatchModule(m, &total); ++mods; }
    }
    PatchModule(GetModuleHandleA(nullptr), &total); ++mods;

    // 2) 再扫全部已加载模块（动态解析/延迟加载的情况只有这样才能覆盖）
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W me = { sizeof(me) };
        if (Module32FirstW(snap, &me)) {
            do { PatchModule((HMODULE)me.modBaseAddr, &total); ++mods; } while (Module32NextW(snap, &me));
        }
        CloseHandle(snap);
    }

    diag::DLOGI("D072", "网络钩子安装 %d 处，扫描 %d 个模块", total, mods);
    if (total) BridgeLog("OK 网络钩子 %d 处（%d 模块）", total, mods);
    else       BridgeLog("ERR 全部模块都没有 ws2_32/wsock32 导入（走动态解析）");
}

// ---------------------------------------------------------------------------
// 探测 BRMS 的运行时导入表（内存里已解密，静态文件是密文）
// 只读，不改任何字节；用于判定"拦截上报"该挂在哪一层
// ---------------------------------------------------------------------------
void ProbeBrmsImports() {
    HMODULE brms = GetModuleHandleA("BRMS.dll");
    if (!brms) brms = GetModuleHandleA("brms.dll");
    if (!brms) { BridgeLog("ERR BRMS 未加载"); return; }

    DWORD base = (DWORD)(uintptr_t)brms;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) { BridgeLog("ERR BRMS 头异常"); return; }
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    DWORD impRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!impRva) { BridgeLog("ERR BRMS 无导入表"); return; }

    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\brms_imports.txt", OutDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") != 0 || !f) return;

    int dllCount = 0, fnCount = 0;
    const char* want[] = { "EncryptMessage", "InitializeSecurityContextW", "AcquireCredentialsHandleW",
                           "getaddrinfo", "connect", "send", "WSASend", "LoadLibraryA", "LoadLibraryW",
                           "InternetOpenW", "WinHttpSendRequest" };
    int wantHit[11] = { 0 };

    __try {
        IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + impRva);
        for (; imp->Name; ++imp) {
            const char* dll = (const char*)(base + imp->Name);
            if (!dll || (DWORD)dll < base) break;
            fprintf(f, "\n[%s]\n", dll);
            ++dllCount;
            IMAGE_THUNK_DATA* th = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
            for (; th->u1.AddressOfData; ++th) {
                if (th->u1.Ordinal & IMAGE_ORDINAL_FLAG) { fprintf(f, "  #%d\n", (int)(th->u1.Ordinal & 0xFFFF)); continue; }
                IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + th->u1.AddressOfData);
                const char* fn = (const char*)ibn->Name;
                if ((DWORD)fn < base) break;
                fprintf(f, "  %s\n", fn);
                ++fnCount;
                for (int k = 0; k < 11; ++k)
                    if (strcmp(fn, want[k]) == 0) wantHit[k] = 1;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fprintf(f, "\n[异常] 读取导入表失败\n");
    }
    fclose(f);
    diag::DLOGI("D074", "BRMS 导入: %d 个 DLL, %d 个函数 -> %s", dllCount, fnCount, path);

    // 结论汇总到顶栏
    BridgeLog("BRMS 导入 %d 库 %d 函数", dllCount, fnCount);
    const char* label[11] = { "EncryptMessage(schannel)", "InitSecContext", "AcquireCred",
                             "getaddrinfo", "connect", "send", "WSASend",
                             "LoadLibraryA", "LoadLibraryW", "InternetOpenW", "WinHttp" };
    for (int k = 0; k < 11; ++k)
        if (wantHit[k]) BridgeLog("  命中: %s", label[k]);
}

// ---------------------------------------------------------------------------
// BRMS 动态解析拦截
// 证据：brms_imports.txt 显示 BRMS 只静态导入 kernel32!LoadLibraryA，
//       网络/加密 API 全部 GetProcAddress 动态取 -> IAT 钩 ws2_32 根本无效
// 做法：钩 BRMS 自己的 LoadLibraryA/W 与 GetProcAddress（这两个是静态导入的）
// ---------------------------------------------------------------------------
typedef HMODULE (WINAPI* PFN_LLA)(LPCSTR);
typedef HMODULE (WINAPI* PFN_LLW)(LPCWSTR);
typedef FARPROC (WINAPI* PFN_GPA)(HMODULE, LPCSTR);

static PFN_LLA g_o_LLA = nullptr;
static PFN_LLW g_o_LLW = nullptr;
static PFN_GPA g_o_GPA = nullptr;
static volatile long g_resolveHits = 0;

static const char* kWhitelist[] = {
    "send", "sendto", "WSASend", "WSASendTo", "recv", "recvfrom", "WSARecv",
    "getaddrinfo", "GetAddrInfoW", "connect", "WSAConnect", "WSAIoctl",
    "EncryptMessage", "InitializeSecurityContextW", "InitializeSecurityContextA",
};
static const int kWhiteN = sizeof(kWhitelist) / sizeof(kWhitelist[0]);

static FARPROC WINAPI Hook_GetProcAddress(HMODULE mod, LPCSTR name) {
    FARPROC r = g_o_GPA ? g_o_GPA(mod, name) : nullptr;
    if (!name) return r;
    for (int i = 0; i < kWhiteN; ++i) {
        if (strcmp(name, kWhitelist[i]) == 0) {
            InterlockedIncrement(&g_resolveHits);
            if (g_resolveHits <= 20)
                BridgeLog("BRMS 解析: %s -> %08X", name, (DWORD)(uintptr_t)r);
            break;
        }
    }
    return r;
}

static HMODULE WINAPI Hook_LoadLibraryA(LPCSTR path) {
    HMODULE m = g_o_LLA ? g_o_LLA(path) : nullptr;
    if (path && (g_resolveHits < 20))
        BridgeLog("BRMS 加载: %s", path);
    return m;
}

static HMODULE WINAPI Hook_LoadLibraryW(LPCWSTR path) {
    HMODULE m = g_o_LLW ? g_o_LLW(path) : nullptr;
    if (path && (g_resolveHits < 20)) {
        char b[128] = { 0 };
        WideCharToMultiByte(CP_ACP, 0, path, -1, b, 127, nullptr, nullptr);
        BridgeLog("BRMS 加载: %s", b);
    }
    return m;
}

void InstallBrmsResolveHooks() {
    HMODULE brms = GetModuleHandleA("BRMS.dll");
    if (!brms) brms = GetModuleHandleA("brms.dll");
    if (!brms) { BridgeLog("ERR BRMS 未加载"); return; }
    int n = 0;
    n += PatchIatOf(brms, "kernel32.dll", "LoadLibraryA",   (void*)Hook_LoadLibraryA, (void**)&g_o_LLA);
    n += PatchIatOf(brms, "KERNEL32.dll", "LoadLibraryA",   (void*)Hook_LoadLibraryA, (void**)&g_o_LLA);
    n += PatchIatOf(brms, "kernel32.dll", "LoadLibraryW",   (void*)Hook_LoadLibraryW, (void**)&g_o_LLW);
    n += PatchIatOf(brms, "KERNEL32.dll", "LoadLibraryW",   (void*)Hook_LoadLibraryW, (void**)&g_o_LLW);
    n += PatchIatOf(brms, "kernel32.dll", "GetProcAddress", (void*)Hook_GetProcAddress, (void**)&g_o_GPA);
    n += PatchIatOf(brms, "KERNEL32.dll", "GetProcAddress", (void*)Hook_GetProcAddress, (void**)&g_o_GPA);
    diag::DLOGI("D075", "BRMS 动态解析钩子 %d 处", n);
    BridgeLog(n ? "OK 已钩住 BRMS 的 LoadLibrary/GetProcAddress" : "ERR BRMS 解析钩子未挂上");
}
#endif

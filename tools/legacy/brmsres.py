import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

block = r'''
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

static void InstallBrmsResolveHooks() {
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
    diag::DLOGI("D250", "BRMS 动态解析钩子 %d 处", n);
    BridgeLog(n ? "OK 已钩住 BRMS 的 LoadLibrary/GetProcAddress" : "ERR BRMS 解析钩子未挂上");
}

'''
c = c.replace("static DWORD WINAPI Worker(LPVOID) {", block + "static DWORD WINAPI Worker(LPVOID) {")

# 挂载：与网络钩子同一个开关
c = c.replace('''        __try { InstallNetHooks(); } __except (EXCEPTION_EXECUTE_HANDLER) {''',
'''        __try { InstallBrmsResolveHooks(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        __try { InstallNetHooks(); } __except (EXCEPTION_EXECUTE_HANDLER) {''')
io.open(p, 'w', encoding='utf-8').write(c)
print("brms resolve hooks added")

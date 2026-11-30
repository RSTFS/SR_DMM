import io

# ---------- ① + ②：钩子实现 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()

# 统一从 ws2_32 导出解析真实函数（消除"全局单例 origin"问题）
c = c.replace("static PFN_send     g_o_send = nullptr;",
'''// 真实函数统一从 ws2_32 导出解析：避免不同模块从不同 DLL(wsock32/mswsock) 导入时调错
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

static PFN_send     g_o_send = nullptr;''')

# Hook_send：首次调用前确保 origin 就绪
c = c.replace("static int WINAPI Hook_send(DmmSocket s, const char* buf, int len, int flags) {\n    InterlockedIncrement(&g_outHits);",
              "static int WINAPI Hook_send(DmmSocket s, const char* buf, int len, int flags) {\n    EnsureWs2();\n    InterlockedIncrement(&g_outHits);")

# Hook_WSASend：overlapped 时只记录、不丢弃（避免挂起调用方）
c = c.replace('''    if (g_blockReport && CallerIsBrms()) {
        ULONG total = 0;
        for (ULONG i = 0; i < n; ++i) total += b[i].len;
        if (sent) *sent = total;
        return 0;
    }
    return g_o_WSASend ? g_o_WSASend(s, b, n, sent, fl, ov, fn) : -1;''',
'''    if (g_blockReport && CallerIsBrms()) {
        if (ov == nullptr) {                       // 同步调用：可直接伪装成功
            ULONG total = 0;
            for (ULONG i = 0; i < n; ++i) total += b[i].len;
            if (sent) *sent = total;
            return 0;
        }
        // overlapped：不透传也不伪造完成事件，避免调用方等 IOCP 卡死
        BridgeLog("WARN overlapped WSASend 放行（拦截模式仅支持同步发送）");
    }
    return g_o_WSASend ? g_o_WSASend(s, b, n, sent, fl, ov, fn) : -1;''')

# 其余钩子首次调用也 EnsureWs2
for fn in ("Hook_sendto", "Hook_WSASendTo", "Hook_recv", "Hook_recvfrom", "Hook_WSARecv"):
    c = c.replace("static int WINAPI %s(" % fn, "static int WINAPI %s(" % fn)
    idx = c.index("static int WINAPI %s(" % fn)
    brace = c.index("{", idx) + 1
    c = c[:brace] + "\n    EnsureWs2();" + c[brace:]
io.open(p1, 'w', encoding='utf-8').write(c)
print("hooks hardened")

# ---------- ③ GUI: 自动提升 SeDebugPrivilege ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p2, encoding='utf-8').read()
if "EnableDebugPrivilege" not in g:
    g = g.replace("static DWORD FindGamePid() {",
'''// 提升 SeDebugPrivilege（失败不致命，只是 OpenProcess 可能被拒）
static void EnableDebugPrivilege() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {
        Log("SeDebugPrivilege: OpenProcessToken 失败 %lu", GetLastError());
        return;
    }
    LUID luid;
    if (!LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &luid)) { CloseHandle(tok); return; }
    TOKEN_PRIVILEGES tp = {};
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    BOOL ok = AdjustTokenPrivileges(tok, FALSE, &tp, sizeof(tp), nullptr, nullptr);
    DWORD err = GetLastError();
    CloseHandle(tok);
    Log("SeDebugPrivilege: ok=%d err=%lu", ok, err);
}

static DWORD FindGamePid() {''')
    g = g.replace("    InitLog();\n", "    InitLog();\n    EnableDebugPrivilege();\n", 1)
    io.open(p2, 'w', encoding='utf-8').write(g)
    print("SeDebugPrivilege added")

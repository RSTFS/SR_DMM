import io

# ---------- 1) 窗口查找加固 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()

c = c.replace('''static BOOL CALLBACK EnumWndProc(HWND h, LPARAM lp) {
    FindWndCtx* ctx = (FindWndCtx*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == ctx->pid && IsWindowVisible(h) && GetWindow(h, GW_OWNER) == nullptr) {
        RECT r; GetClientRect(h, &r);
        if (r.right - r.left > 200 && r.bottom - r.top > 150) { ctx->hwnd = h; return FALSE; }
    }
    return TRUE;
}''',
'''static BOOL CALLBACK EnumWndProc(HWND h, LPARAM lp) {
    FindWndCtx* ctx = (FindWndCtx*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != ctx->pid) return TRUE;
    // Unity 主窗口类名固定；找不到就退回"最大可见顶层窗口"
    char cls[64] = { 0 };
    GetClassNameA(h, cls, sizeof(cls) - 1);
    if (strcmp(cls, "UnityWndClass") == 0) { ctx->hwnd = h; return FALSE; }
    RECT r; GetWindowRect(h, &r);
    int w = r.right - r.left, hh = r.bottom - r.top;
    if (IsWindowVisible(h) && w > 200 && hh > 150) {
        if (!ctx->hwnd || w * hh > ctx->area) { ctx->hwnd = h; ctx->area = w * hh; }
    }
    return TRUE;
}''')
c = c.replace("struct FindWndCtx { DWORD pid; HWND hwnd; };",
              "struct FindWndCtx { DWORD pid; HWND hwnd; int area; };")
c = c.replace("    FindWndCtx ctx = { GetCurrentProcessId(), nullptr };",
              "    FindWndCtx ctx = { GetCurrentProcessId(), nullptr, 0 };")
c = c.replace('''    for (int i = 0; i < 40 && !ctx.hwnd; ++i) {          // 最多等 8 秒
        EnumWindows(EnumWndProc, (LPARAM)&ctx);
        if (!ctx.hwnd) Sleep(200);
    }
    if (!ctx.hwnd) { BridgeLog("ERR 未找到游戏窗口，主线程调度不可用"); return; }''',
'''    for (int i = 0; i < 300 && !ctx.hwnd; ++i) {         // 最多等 60 秒（游戏窗口可能很晚才建）
        EnumWindows(EnumWndProc, (LPARAM)&ctx);
        if (!ctx.hwnd) Sleep(200);
    }
    if (!ctx.hwnd) {
        diag::DLOGE("D272b", "未找到游戏窗口（重试 300 次）");
        BridgeLog("ERR 未找到游戏窗口，主线程调度不可用");
        return;
    }''')

# ---------- 2) 退出握手：GUI 关闭前通知 DLL 收手 ----------
c = c.replace('''static void MainThreadWork() {
    if (!g_shm) return;''',
'''static void MainThreadWork() {
    if (!g_shm) return;
    if (g_shm->cmd.quit) return;       // GUI 正在退出，不再动内存''')

c = c.replace('''    diag::DLOGI("D271", "主线程心跳 +%ld 次（总 %ld）", t - mtLastTick, t);''',
'''    diag::DLOGI("D271", "主线程心跳 +%ld 次（总 %ld）", t - mtLastTick, t);''')

# SettingsThread：响应 quit
c = c.replace('''    for (;;) {
        if (g_shm) {
            // 界面请求：导出''',
'''    for (;;) {
        if (g_shm) {
            if (g_shm->cmd.quit) {
                // GUI 退出：还原窗口、停定时器、置确认位，之后彻底不碰共享内存
                if (g_mtTimer && g_gameWnd) KillTimer(g_gameWnd, g_mtTimer);
                g_mtTimer = 0;
                if (g_origWndProc && g_gameWnd) {
                    SetWindowLongPtrW(g_gameWnd, GWLP_WNDPROC, (LONG_PTR)g_origWndProc);
                    g_origWndProc = nullptr;
                }
                InterlockedExchange(&g_mtAlive, 0);
                g_shm->dllDetached = 1;
                diag::DLOGI("D280", "收到退出请求，已还原窗口并脱离共享内存");
                return 0;
            }
            // 界面请求：导出''')
io.open(p1, 'w', encoding='utf-8').write(c)
print("window fix + detach handshake")

# ---------- 3) shm 字段 ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p2, encoding='utf-8').read()
if "dllDetached" not in s:
    s = s.replace("    volatile long mtHook;", "    volatile long mtHook;\n    volatile long quit;         // GUI 退出：请求 DLL 收手\n    volatile long dllDetached;  // DLL 确认已收手")
    s = s.replace("volatile long wantIl2cpp;", "volatile long wantIl2cpp;")
    io.open(p2, 'w', encoding='utf-8').write(s)

# ---------- 4) GUI：去文字 + 退出握手 ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
g = g.replace('const char* stage = "启动";\n            if (!(g_shm && g_shm->pid)) stage = "未连接（DLL 未注入）";\n            else if (g_shm->stage >= 5) stage = "就绪";',
              'const char* stage = "启动";\n            if (g_shm && g_shm->stage >= 5) stage = "就绪";')
g = g.replace('''    case WM_DESTROY: {
        RECT rc; GetWindowRect(h, &rc);''',
'''    case WM_DESTROY: {
        // 先让 DLL 收手（还原窗口过程、停定时器），再销毁共享内存
        if (g_shm) {
            if (g_shm->pid) {
                g_shm->cmd.quit = 1;
                for (int i = 0; i < 40 && !g_shm->dllDetached; ++i) Sleep(20);
            }
            g_shm->ready = 0;
        }
        if (g_shmView) { UnmapViewOfFile(g_shmView); g_shmView = nullptr; }
        if (g_shmMap)  { CloseHandle(g_shmMap); g_shmMap = nullptr; }
        g_shm = nullptr;
        RECT rc; GetWindowRect(h, &rc);''')
io.open(p3, 'w', encoding='utf-8').write(g)
print("gui: stage text removed + detach")

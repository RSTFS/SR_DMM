import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

block = r'''
// ---------------------------------------------------------------------------
// 主线程调度（无钩子版）：窗口子类化 + SetTimer
// 不修改任何代码段/IAT：SetWindowLongPtr 换掉游戏窗口的 WndProc，
// 再用 SetTimer 每 16ms 触发 WM_TIMER -> 回调天然运行在游戏主线程。
// 退出时还原 WndProc、KillTimer，不留痕迹。
// ---------------------------------------------------------------------------
static WNDPROC  g_origWndProc = nullptr;
static HWND     g_gameWnd = nullptr;
static UINT_PTR g_mtTimer = 0;
static volatile long g_mtAlive = 0;

struct FindWndCtx { DWORD pid; HWND hwnd; };
static BOOL CALLBACK EnumWndProc(HWND h, LPARAM lp) {
    FindWndCtx* ctx = (FindWndCtx*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == ctx->pid && IsWindowVisible(h) && GetWindow(h, GW_OWNER) == nullptr) {
        RECT r; GetClientRect(h, &r);
        if (r.right - r.left > 200 && r.bottom - r.top > 150) { ctx->hwnd = h; return FALSE; }
    }
    return TRUE;
}

static LRESULT CALLBACK MtWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TIMER && wp == g_mtTimer) {
        InterlockedIncrement(&g_mtTicks);
        __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    if (msg == WM_CLOSE || msg == WM_DESTROY) {
        // 游戏要退出：先撤掉我们的一切，避免退出卡死
        if (g_mtTimer) { KillTimer(h, g_mtTimer); g_mtTimer = 0; }
        if (g_origWndProc) { SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)g_origWndProc); g_origWndProc = nullptr; }
    }
    return g_origWndProc ? CallWindowProcW(g_origWndProc, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

static void InstallMainThreadWindow() {
    if (g_mtAlive) return;
    FindWndCtx ctx = { GetCurrentProcessId(), nullptr };
    for (int i = 0; i < 40 && !ctx.hwnd; ++i) {          // 最多等 8 秒
        EnumWindows(EnumWndProc, (LPARAM)&ctx);
        if (!ctx.hwnd) Sleep(200);
    }
    if (!ctx.hwnd) { BridgeLog("ERR 未找到游戏窗口，主线程调度不可用"); return; }

    g_gameWnd = ctx.hwnd;
    g_origWndProc = (WNDPROC)SetWindowLongPtrW(g_gameWnd, GWLP_WNDPROC, (LONG_PTR)MtWndProc);
    if (!g_origWndProc) { BridgeLog("ERR 窗口子类化失败"); return; }
    g_mtTimer = SetTimer(g_gameWnd, 0, 16, nullptr);     // 16ms ≈ 每帧一次
    if (!g_mtTimer) { BridgeLog("ERR SetTimer 失败"); return; }
    InterlockedExchange(&g_mtAlive, 1);
    diag::DLOGI("D272", "主线程调度(窗口) hwnd=%p timer=%u", g_gameWnd, (unsigned)g_mtTimer);
    BridgeLog("OK 主线程调度已就绪（窗口 WM_TIMER，无 IAT 修改）");
}

'''
c = c.replace("static DWORD WINAPI Worker(LPVOID) {", block + "static DWORD WINAPI Worker(LPVOID) {")

# 安装点：替换原来的 IAT 版本
c = c.replace("    __try { InstallMainThreadHook(); } __except (EXCEPTION_EXECUTE_HANDLER) {}",
              "    __try { InstallMainThreadWindow(); } __except (EXCEPTION_EXECUTE_HANDLER) {}")

# 写入判定：主线程可用就用主线程，否则退化
c = c.replace("        if (g_mtTicks == 0) {", "        if (g_mtAlive == 0) {")

# 节流：主线程调度下改成 16ms（每帧），不再人为压制
c = c.replace("    if (now - g_lastApply < 120) return;",
              "    DWORD interval = (g_mtAlive ? 16 : 120);   // 主线程每帧写；后台兜底才节流\n    if (now - g_lastApply < interval) return;")
io.open(p, 'w', encoding='utf-8').write(c)
print("wndproc dispatcher installed; throttle adaptive")

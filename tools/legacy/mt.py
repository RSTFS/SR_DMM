import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

block = r'''
// ---------------------------------------------------------------------------
// 主线程调度：把"写游戏内存"从 Worker 线程搬到游戏主线程执行
// 原理：游戏每帧调用 PeekMessageW 泵消息，钩住它即可在主线程每帧执行一次
// 好处：1) 避免跨线程写入被同帧覆盖  2) 避免 Unity 线程亲和性问题
// ---------------------------------------------------------------------------
typedef BOOL (WINAPI* PFN_PeekMessageW)(LPMSG, HWND, UINT, UINT, UINT);

static PFN_PeekMessageW g_oPeekMessage = nullptr;
static volatile long g_mtTicks = 0;      // 主线程回调次数
static volatile long g_mtWrites = 0;     // 主线程实际执行的功能写入次数

static void ApplyFeatures(const DmmCmd& cmd);   // 前置声明

static void MainThreadWork() {
    if (!g_shm) return;
    DmmCmd cmd = BridgePoll();
    ApplyFeatures(cmd);
}

static BOOL WINAPI Hook_PeekMessageW(LPMSG msg, HWND hwnd, UINT mn, UINT mx, UINT rm) {
    InterlockedIncrement(&g_mtTicks);
    __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return g_oPeekMessage ? g_oPeekMessage(msg, hwnd, mn, mx, rm) : FALSE;
}

static void InstallMainThreadHook() {
    int n = 0;
    HMODULE targets[3] = { GetModuleHandleA(nullptr),
                           GetModuleHandleA("UnityPlayer.dll"),
                           GetModuleHandleA("GameAssembly.dll") };
    for (int i = 0; i < 3; ++i) {
        if (!targets[i]) continue;
        n += PatchIatOf(targets[i], "user32.dll", "PeekMessageW", (void*)Hook_PeekMessageW, (void**)&g_oPeekMessage);
        n += PatchIatOf(targets[i], "USER32.dll", "PeekMessageW", (void*)Hook_PeekMessageW, (void**)&g_oPeekMessage);
    }
    diag::DLOGI("D270", "主线程钩子 %d 处", n);
    BridgeLog(n ? "OK 主线程调度已挂接（PeekMessageW）" : "ERR 主线程钩子未挂上（功能将退化为后台线程写入）");
}

'''
c = c.replace("static DWORD WINAPI Worker(LPVOID) {", block + "static DWORD WINAPI Worker(LPVOID) {")

# Worker：不再直接 ApplyFeatures，改由主线程执行；但保留兜底
c = c.replace('''        DmmCmd cmd = BridgePoll();
        ApplyFeatures(cmd);''',
'''        // 正常由主线程钩子执行写入；若主线程没跑起来，退化为后台写入
        if (g_mtTicks == 0) {
            DmmCmd cmd = BridgePoll();
            ApplyFeatures(cmd);
        }''')

# 安装：与网络钩子同点位（GameAssembly 就绪后），但不受 nethook 开关限制
c = c.replace('''    // 默认不挂 IAT 钩子：改 .idata 是可被扫描的特征，只在用户显式开启时装
    if (g_shm && g_shm->cmd.netHook) {''',
'''    __try { InstallMainThreadHook(); } __except (EXCEPTION_EXECUTE_HANDLER) {}

    // 默认不挂 IAT 钩子：改 .idata 是可被扫描的特征，只在用户显式开启时装
    if (g_shm && g_shm->cmd.netHook) {''')

# 定期汇报主线程心跳，便于确认钩子生效
c = c.replace("        if (rbNow - g_rbLastReport > 5000) {",
'''        {
            static DWORD mtLast = 0;
            static long mtLastTick = 0;
            if (rbNow - mtLast > 10000) {
                long t = g_mtTicks;
                diag::DLOGI("D271", "主线程心跳 +%ld 次（总 %ld）", t - mtLastTick, t);
                if (t == mtLastTick && g_shm && g_shm->ready)
                    BridgeLog("WARN 主线程钩子未触发（写入退化为后台线程）");
                mtLastTick = t; mtLast = rbNow;
            }
        }
        if (rbNow - g_rbLastReport > 5000) {''')
io.open(p, 'w', encoding='utf-8').write(c)
print("main-thread dispatcher added")

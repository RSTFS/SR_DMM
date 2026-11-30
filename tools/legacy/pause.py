import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

# 1) RAII 暂停守卫：任何提前 return 都会自动解除暂停
if "struct PauseGuard" not in c:
    c = c.replace("static volatile long g_mtAlive = 0;     // 主线程调度是否已就绪",
'''static volatile long g_mtAlive = 0;     // 主线程调度是否已就绪

// 自检/校准期间暂停写入用。之前手工置位，任何提前 return 都会把暂停永久留下，
// 导致之后所有功能"静默失效"（这是功能全无效的真正原因之一）。
struct PauseGuard {
    PauseGuard()  { InterlockedExchange(&g_paused, 1); }
    ~PauseGuard() { InterlockedExchange(&g_paused, 0); }
};''')

c = c.replace('''static void SelfTestFeatures(bool writeTest) {
    InterlockedExchange(&g_paused, 1);            // 暂停主循环，避免抢写
    DWORD self = ptrmode::Inst();''',
'''static void SelfTestFeatures(bool writeTest) {
    PauseGuard pg;                                 // 自动复位
    DWORD self = ptrmode::Inst();''')
c = c.replace('''static void AutoCalibrate() {
    InterlockedExchange(&g_paused, 1);
    DWORD inst = ptrmode::Inst();''',
'''static void AutoCalibrate() {
    PauseGuard pg;
    DWORD inst = ptrmode::Inst();''')
c = c.replace('''    BridgeLog("自检完成：可写 %d 个，失败 %d 个", ok, bad);
    InterlockedExchange(&g_paused, 0);
}''', '''    BridgeLog("自检完成：可写 %d 个，失败 %d 个", ok, bad);
}''')
c = c.replace('''    g_offsetsOk = false;                 // 触发用新偏移重新自检
    InterlockedExchange(&g_paused, 0);''', '''    g_offsetsOk = false;                 // 触发用新偏移重新自检''')

# 2) 暂停时明确提示（每 5 秒一次）
c = c.replace('''    if (g_paused) return;''',
'''    if (g_paused) {
        static DWORD pLast = 0;
        DWORD pNow = GetTickCount();
        if (pNow - pLast > 5000) { pLast = pNow; BridgeLog("WARN 功能写入被暂停（自检/校准未结束）"); }
        return;
    }''')

# 3) 主线程调度改回已验证可用的 IAT 钩子（窗口 WM_TIMER 实测不触发）
c = c.replace("    __try { InstallMainThreadWindow(); } __except (EXCEPTION_EXECUTE_HANDLER) {}",
'''    __try { InstallMainThreadHook(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { InstallMainThreadWindow(); } __except (EXCEPTION_EXECUTE_HANDLER) {}   // 仅用于退出清理''')

# 窗口子类化不再依赖 WM_TIMER 干活，只保留清理；心跳以 IAT 为准
c = c.replace('''    if (msg == WM_TIMER && wp == g_mtTimer) {
        InterlockedIncrement(&g_mtTicks);
        __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }''',
'''    if (msg == WM_TIMER && wp == g_mtTimer) {
        __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }''')

# 4) 心跳：只要任意一条通道在跑就算活
c = c.replace('''                if (t == mtLastTick && g_shm && g_shm->ready)
                    BridgeLog("WARN 主线程钩子未触发（写入退化为后台线程）");''',
'''                if (t == mtLastTick && g_shm && g_shm->ready)
                    BridgeLog("WARN 主线程钩子未触发（写入退化为后台线程）");
                if (t > mtLastTick) InterlockedExchange(&g_mtAlive, 1);''')
io.open(p, 'w', encoding='utf-8').write(c)
print("pause guard + IAT hook restored")

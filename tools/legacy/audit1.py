import io

p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

# ---- 1) 日志环形缓冲线程安全 ----
c = c.replace('''static void BridgeLog(const char* fmt, ...) {
    if (!g_shm) return;
    char body[160];
    va_list ap; va_start(ap, fmt); _vsnprintf(body, sizeof(body) - 1, fmt, ap); va_end(ap);
    uint32_t i = g_shm->logCount++;
    strncpy_s(g_shm->log[i % 48], sizeof(g_shm->log[0]), body, _TRUNCATE);
}''',
'''static void BridgeLog(const char* fmt, ...) {
    if (!g_shm) return;
    char body[160];
    va_list ap; va_start(ap, fmt); _vsnprintf(body, sizeof(body) - 1, fmt, ap); va_end(ap);
    body[sizeof(body) - 1] = 0;
    // 原子取槽位：两个线程（Worker / SettingsThread）都会写日志，非原子自增会互相覆盖
    uint32_t i = (uint32_t)InterlockedIncrement((volatile LONG*)&g_shm->logCount) - 1;
    char* slot = g_shm->log[i % 48];
    memset(slot, 0, sizeof(g_shm->log[0]));
    strncpy_s(slot, sizeof(g_shm->log[0]), body, _TRUNCATE);
}''')

# ---- 2) 自检期间暂停主循环写入（避免两线程抢同一批字段） ----
c = c.replace("static volatile long g_writeTrace = 0;",
              "static volatile long g_paused = 0;      // 1 = 暂停功能写入（自检/校准时）\nstatic volatile long g_writeTrace = 0;")

c = c.replace('''static void SelfTestFeatures(bool writeTest) {
    DWORD self = ptrmode::Inst();''',
'''static void SelfTestFeatures(bool writeTest) {
    InterlockedExchange(&g_paused, 1);            // 暂停主循环，避免抢写
    DWORD self = ptrmode::Inst();''')
c = c.replace('''    BridgeLog("自检完成：可写 %d 个，失败 %d 个", ok, bad);
}''',
'''    BridgeLog("自检完成：可写 %d 个，失败 %d 个", ok, bad);
    InterlockedExchange(&g_paused, 0);
}''')

c = c.replace('''static void AutoCalibrate() {
    DWORD inst = ptrmode::Inst();''',
'''static void AutoCalibrate() {
    InterlockedExchange(&g_paused, 1);
    DWORD inst = ptrmode::Inst();''')
c = c.replace('''    g_offsetsOk = false;                 // 触发用新偏移重新自检''',
'''    g_offsetsOk = false;                 // 触发用新偏移重新自检
    InterlockedExchange(&g_paused, 0);''')

# ---- 3) ApplyFeatures 尊重暂停标志 ----
c = c.replace('''    DWORD self = ptrmode::Inst();
    if (!self || !g_offsetsOk) return;''',
'''    if (g_paused) return;
    DWORD self = ptrmode::Inst();
    if (!self || !g_offsetsOk) return;''')
io.open(p, 'w', encoding='utf-8').write(c)
print("audit fixes applied")

# ---- 4) GUI: 日志读取用原子值，避免半截 ----
p2 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p2, encoding='utf-8').read()
if "InterlockedCompareExchange" not in g:
    g = g.replace("    uint32_t n = g_shm->logCount;",
                  "    uint32_t n = (uint32_t)InterlockedCompareExchange((volatile LONG*)&g_shm->logCount, 0, 0);")
io.open(p2, 'w', encoding='utf-8').write(g)
print("gui log read atomic")

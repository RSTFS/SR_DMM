import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()

if "WatchdogTick" not in g:
    g = g.replace("static void EnableDebugPrivilege()", '''// 看门狗：游戏进程消失即复位状态（避免假"已注入"与残留数据）
static DWORD g_wdAt = 0;
static void WatchdogTick() {
    DWORD now = GetTickCount();
    if (now - g_wdAt < 1000) return;
    g_wdAt = now;
    if (!g_injPid) return;
    if (FindGamePid() == 0) {
        g_injPid = 0;
        if (g_shm) { g_shm->ready = 0; g_shm->keysOk = 0; g_shm->pid = 0; g_shm->stage = 0; }
        PushNote("游戏已退出，状态已复位", 1);
        wcscpy(g_toast, L"游戏已退出，状态已复位");
        g_toastUntil = GetTickCount() + 3000;
        Log("watchdog: game exited, state reset");
    }
}

static void EnableDebugPrivilege()''')
    g = g.replace("        if (g_cfgDirty && GetTickCount() - g_cfgDirtyAt > 300) SaveConfigNow();",
                  "        WatchdogTick();\n        if (g_cfgDirty && GetTickCount() - g_cfgDirtyAt > 300) SaveConfigNow();")
    io.open(p, 'w', encoding='utf-8').write(g)
    print("watchdog added")

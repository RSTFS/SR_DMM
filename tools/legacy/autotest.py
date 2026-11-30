import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()

if "AutoSelfTest" not in g:
    helper = r'''
// ---------------------------------------------------------------------------
// 自动自测：不需要人工点界面，自己启动游戏→注入→开启功能→采样→出报告
// 用法：SR_DMM.exe --auto
// ---------------------------------------------------------------------------
static void WriteAutoReport(const char* body) {
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\autotest.txt", RunDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") == 0 && f) { fputs(body, f); fclose(f); }
}

static DWORD WINAPI AutoSelfTest(LPVOID) {
    char rep[4096] = { 0 };
    int w = 0;
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE, "=== SR_DMM 自动自测 ===\n");

    if (!g_shm) { WriteAutoReport("ERR 共享内存未建立\n"); PostQuitMessage(0); return 0; }

    // 1) 启动并注入
    LaunchAndInject();
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE, "inject_pid=%lu\n", (unsigned)g_injPid);

    // 2) 等就绪
    int waited = 0;
    while (waited < 90000 && (!g_shm->ready || g_shm->stage < 5)) { Sleep(500); waited += 500; }
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE,
                     "ready=%u stage=%u waited=%dms keysOk=%u inst=%08X\n",
                     (unsigned)g_shm->ready, (unsigned)g_shm->stage, waited,
                     (unsigned)g_shm->keysOk, (unsigned)g_shm->selfAddr);
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE,
                     "speed_before=%.3f life=%.3f/%.3f\n",
                     g_shm->selfSpeed, g_shm->selfLife, g_shm->selfMaxLife);

    // 3) 直接写 shm 开启"移动速度"，绕过界面
    g_shm->cmd.on[0] = 1;
    g_shm->cmd.val[0] = 150;
    InterlockedIncrement(&g_shm->cmd.seq);
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE, "cmd.on[0]=1 val[0]=150 seq=%ld\n", g_shm->cmd.seq);

    // 4) 采样 20 秒
    for (int i = 0; i < 20; ++i) {
        Sleep(1000);
        w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE,
                         "t=%2ds speed=%.3f(base=%.3f) mt=%ld paused=%ld\n",
                         i + 1, g_shm->selfSpeed, g_shm->baseSpeed, g_shm->frame, g_shm->stage);
        if (w > (int)sizeof(rep) - 256) break;
    }

    // 5) 关闭功能
    g_shm->cmd.on[0] = 0;
    InterlockedIncrement(&g_shm->cmd.seq);
    Sleep(1000);
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE, "speed_after=%.3f\n", g_shm->selfSpeed);
    WriteAutoReport(rep);
    if (g_injPid) { HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, g_injPid); if (h) { TerminateProcess(h, 0); CloseHandle(h); } }
    PostQuitMessage(0);
    return 0;
}

'''
    g = g.replace("int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {", helper + "int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {")
    # 入口处理 --auto
    g = g.replace("    AttachShm();",
'''    AttachShm();
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv && argc > 1 && wcscmp(argv[1], L"--auto") == 0) {
            CreateThread(nullptr, 0, AutoSelfTest, nullptr, 0, nullptr);
        }
        if (argv) LocalFree(argv);
    }''')
    io.open(p, 'w', encoding='utf-8').write(g)
    print("auto self-test added")

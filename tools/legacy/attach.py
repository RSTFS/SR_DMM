import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()

if "AlreadyRunningAttach" not in g:
    g = g.replace("static void LaunchAndInject() {",
'''// 游戏已经在跑（4399 登录后）时：直接注入现有进程，不新建进程
static bool AlreadyRunningAttach() {
    DWORD pid = FindGamePid();
    if (!pid) return false;
    Log("检测到游戏已在运行 pid=%lu，直接注入", pid);

    wchar_t dll[MAX_PATH] = { 0 };
    _snwprintf_s(dll, _countof(dll) - 1, L"%s\\\\%s", RunDirW(), L"SR_DMM.dll");
    for (int k = 0; k < 40; ++k) {
        HANDLE h = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                               PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (h) {
            bool ok = RemoteInject(h, dll);
            CloseHandle(h);
            if (ok) {
                g_injPid = pid;
                Log("attach inject ok pid=%lu try=%d", pid, k);
                wcscpy(g_toast, L"已注入（现有进程）"); g_toastUntil = GetTickCount() + 2500;
                PushNote("已注入（现有进程）", 1);
                return true;
            }
        }
        Sleep(120);
    }
    Log("attach inject failed pid=%lu", pid);
    return false;
}

static void LaunchAndInject() {''')

    # 入口先尝试附着
    g = g.replace('''static void LaunchAndInject() {
    if (g_injPid) { wcscpy(g_toast, L"已注入"); g_toastUntil = GetTickCount() + 2000; return; }''',
'''static void LaunchAndInject() {
    if (g_injPid) { wcscpy(g_toast, L"已注入"); g_toastUntil = GetTickCount() + 2000; return; }
    if (AlreadyRunningAttach()) return;      // 游戏已在运行 -> 直接注入''')
    io.open(p, 'w', encoding='utf-8').write(g)
    print("attach-to-running added")

import io

# ---------- A) 删除 targetMode 死代码 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()
a = c.index("    DWORD targets[16]; int tn = 0;")
b = c.index("    if (!tn) return;", a)
c = c[:a] + "    DWORD targets[1] = { self }; int tn = 1;\n" + c[b+len("    if (!tn) return;"):]
io.open(p1, 'w', encoding='utf-8').write(c)
print("targetMode branches removed")

p2 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p2, encoding='utf-8').read()
s = s.replace("    volatile long targetMode;      // 0=我 1=全体\n", "")
io.open(p2, 'w', encoding='utf-8').write(s)
print("targetMode field removed")

# ---------- B) CREATE_SUSPENDED 注入 ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()

# LaunchAndInject：改为挂起创建 → 注入 → 恢复
g = g.replace('''    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi = { 0 };
    if (!CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, 0, nullptr, cwd, &si, &pi)) { Log("launch fail %lu", GetLastError()); return; }''',
'''    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi = { 0 };
    // 挂起创建：主线程不跑，反作弊用户态模块还没初始化，注入成功率高得多
    if (!CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, cwd, &si, &pi)) {
        Log("launch(suspended) fail %lu", GetLastError());
        return;
    }
    Log("suspended create ok pid=%lu", pi.dwProcessId);''')

g = g.replace('''    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    DWORD pid = 0;
    for (int i = 0; i < 100 && !pid; ++i) { pid = FindGamePid(); if (!pid) Sleep(50); }
    if (!pid) { Log("pid not found"); return; }''',
'''    DWORD pid = pi.dwProcessId;
    Log("pid=%lu", pid);''')

# 注入循环：先挂起态注入，成功后 resume
g = g.replace('''    for (int k = 0; k < 40; ++k) {
        HANDLE h = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                               PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (h) {
            bool ok = RemoteInject(h, dll);
            CloseHandle(h);
            if (ok && g_ev && WaitForSingleObject(g_ev, 1500) == WAIT_OBJECT_0) {
                g_injPid = pid; Log("inject ok pid=%lu try=%d", pid, k);
                wcscpy(g_toast, L"注入成功"); g_toastUntil = GetTickCount() + 2500; PushNote("注入成功", 1);
                return;
            }
        }
        Sleep(100);
    }
    Log("inject failed");''',
'''    // 1) 挂起态注入（3 次尝试）
    for (int k = 0; k < 3; ++k) {
        HANDLE h = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                               PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (h) {
            bool ok = RemoteInject(h, dll);
            CloseHandle(h);
            if (ok) {
                ResumeThread(pi.hThread);
                if (g_ev && WaitForSingleObject(g_ev, 2500) == WAIT_OBJECT_0) {
                    g_injPid = pid;
                    Log("inject ok (suspended) pid=%lu try=%d", pid, k);
                    wcscpy(g_toast, L"注入成功（挂起注入）"); g_toastUntil = GetTickCount() + 2500;
                    PushNote("注入成功（挂起注入）", 1);
                    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
                    return;
                }
                Log("suspended inject: 无握手，转为运行后注入");
            }
        }
        Sleep(150);
    }
    ResumeThread(pi.hThread);           // 兜底：先让游戏跑起来
    CloseHandle(pi.hThread);

    // 2) 运行后抢注（原有路径）
    for (int k = 0; k < 40; ++k) {
        HANDLE h = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                               PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (h) {
            bool ok = RemoteInject(h, dll);
            CloseHandle(h);
            if (ok && g_ev && WaitForSingleObject(g_ev, 1500) == WAIT_OBJECT_0) {
                g_injPid = pid; Log("inject ok pid=%lu try=%d", pid, k);
                wcscpy(g_toast, L"注入成功"); g_toastUntil = GetTickCount() + 2500; PushNote("注入成功", 1);
                CloseHandle(pi.hProcess);
                return;
            }
        }
        Sleep(100);
    }
    CloseHandle(pi.hProcess);
    Log("inject failed");''')
io.open(p3, 'w', encoding='utf-8').write(g)
print("suspended injection implemented")

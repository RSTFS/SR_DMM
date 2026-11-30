import io

# ---------- DLL: 抖动在阈值之后（去抖才生效）+ 抖动后重新限幅 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()
c = c.replace('''    float jitter = 1.0f + ((float)(rand() % 41) - 20.0f) / 1000.0f;
    v *= jitter;
    if (last > 0.0f) {
        float diff = v - last;
        if (diff >= -0.005f * v && diff <= 0.005f * v) return -1.0f;   // 变化太小，不写
    }
    return v;''',
'''    // 先用"未抖动值"判断是否需要写（否则抖动恒大于阈值，去抖形同虚设）
    if (last > 0.0f) {
        float diff = v - last;
        if (diff >= -0.02f * v && diff <= 0.02f * v) return -1.0f;
    }
    // 写之前加抖动，并在抖动后重新限幅，避免越界
    float jitter = 1.0f + ((float)(rand() % 41) - 20.0f) / 1000.0f;
    v *= jitter;
    if (v < d.lo) v = d.lo;
    if (v > d.hi) v = d.hi;
    return v;''')
io.open(p1, 'w', encoding='utf-8').write(c)
print("jitter/threshold fixed")

# ---------- GUI: 全部还原时同步清 shm on[] ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p2, encoding='utf-8').read()
g = g.replace('''                for (int i = 0; i < FEAT_N; ++i) { g_on[i] = false; g_val[i] = g_feat[i].def; }
                if (g_shm) { g_shm->cmd.restoreAll = 1; InterlockedIncrement(&g_shm->cmd.seq); }''',
'''                for (int i = 0; i < FEAT_N; ++i) { g_on[i] = false; g_val[i] = g_feat[i].def; }
                if (g_shm) {
                    for (int i = 0; i < F_COUNT; ++i) g_shm->cmd.on[i] = 0;   // 与本地状态同步，避免分叉
                    g_shm->cmd.restoreAll = 1;
                    InterlockedIncrement(&g_shm->cmd.seq);
                }''')

# ---------- GUI: 注入器回收残留 + 修正 STILL_ACTIVE 判定 ----------
g = g.replace('''    WaitForSingleObject(th, 3000);
    DWORD code = 0; GetExitCodeThread(th, &code); CloseHandle(th);
    Log("LoadLibraryA -> 0x%X", code);
    return code != 0;''',
'''    WaitForSingleObject(th, 3000);
    DWORD code = 0; GetExitCodeThread(th, &code); CloseHandle(th);
    Log("LoadLibraryA -> 0x%X", code);
    if (code == 0 || code == STILL_ACTIVE) {          // 0=失败，259=线程未结束（超时）
        VirtualFreeEx(proc, mem, 0, MEM_RELEASE);     // 回收本次分配，避免 40 次残留
        return false;
    }
    VirtualFreeEx(proc, mem, 0, MEM_RELEASE);
    return true;''')
io.open(p2, 'w', encoding='utf-8').write(g)
print("gui restoreAll + injector fixed")

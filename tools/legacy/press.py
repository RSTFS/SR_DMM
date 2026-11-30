import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

# 1) 全局节流 400ms -> 每功能 120ms，并统计读回是否被游戏改回
c = c.replace('''    DWORD now = GetTickCount();
    if (now - g_lastApply < 400) return;      // 写入节流
    g_lastApply = now;''',
'''    DWORD now = GetTickCount();
    // 每 120ms 一轮：对被游戏重算的字段形成"持续压制"，同时统计被改回次数
    if (now - g_lastApply < 120) return;
    g_lastApply = now;''')

# 2) 读回统计（不阻断、不关闭，只计数并在 5 秒汇总一次）
if "g_rbTotal" not in c:
    c = c.replace("static int   g_failCount[F_COUNT] = { 0 };",
'''static int   g_failCount[F_COUNT] = { 0 };
static long  g_rbTotal[F_COUNT] = { 0 };     // 写入次数
static long  g_rbRevert[F_COUNT] = { 0 };    // 读回发现被游戏改回的次数
static DWORD g_rbLastReport = 0;''')

c = c.replace('''        if (g_writeTrace && g_traceCount < 20) {''',
'''        // 读回统计
        {
            static float dummy;
            (void)dummy;
            float chk = ReadFeature(d, self);
            ++g_rbTotal[d.id];
            if ((chk > v ? chk - v : v - chk) > (v * 0.05f + 0.001f)) ++g_rbRevert[d.id];
        }
        if (g_writeTrace && g_traceCount < 20) {''')

# 3) 每 5 秒汇总一次统计到日志
c = c.replace("        float life = ptrmode::Life(), mx = ptrmode::MaxLife();",
'''        if (now - g_rbLastReport > 5000) {
            g_rbLastReport = now;
            for (int i = 0; i < FD_N; ++i) {
                if (g_rbTotal[g_fd[i].id] && g_rbRevert[g_fd[i].id])
                    diag::DLOGI("D260", "功能%d 写入 %ld 次，被改回 %ld 次",
                                g_fd[i].id, g_rbTotal[g_fd[i].id], g_rbRevert[g_fd[i].id]);
            }
        }
        float life = ptrmode::Life(), mx = ptrmode::MaxLife();''')
io.open(p, 'w', encoding='utf-8').write(c)
print("fast rewrite + readback stats")

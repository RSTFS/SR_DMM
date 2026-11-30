import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

if "D265" not in c:
    c = c.replace('''        if (rbNow - g_rbLastReport > 5000) {''',
'''        {
            static DWORD cmdLast = 0;
            if (rbNow - cmdLast > 5000) {
                cmdLast = rbNow;
                char on[128] = { 0 }, val[256] = { 0 };
                int w1 = 0, w2 = 0;
                for (int i = 0; i < F_COUNT && i < 8; ++i) {
                    w1 += _snprintf_s(on + w1, sizeof(on) - w1, _TRUNCATE, "%ld", g_shm->cmd.on[i]);
                    w2 += _snprintf_s(val + w2, sizeof(val) - w2, _TRUNCATE, "%ld ", g_shm->cmd.val[i]);
                }
                diag::DLOGI("D265", "cmd.on=[%s] val=[%s] seq=%ld mt=%ld paused=%ld",
                            on, val, g_shm->cmd.seq, g_mtAlive, g_paused);
            }
        }
        if (rbNow - g_rbLastReport > 5000) {''')
    io.open(p, 'w', encoding='utf-8').write(c)
    print("cmd diagnostic added")

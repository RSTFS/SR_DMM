import io

# ---------- P0-1: restoreAll 处理后清零；GUI 同步清 on[]
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()
c = c.replace('''    if (cmd.restoreAll) {
        for (int i = 0; i < FD_N; ++i) {
            const FeatureDesc& d = g_fd[i];
            if (!g_captured[d.id]) continue;
            ApplyOn(d, self, g_base[d.id]);''',
'''    if (cmd.restoreAll) {
        for (int i = 0; i < FD_N; ++i) {
            const FeatureDesc& d = g_fd[i];
            if (!g_captured[d.id]) continue;
            ApplyOn(d, self, g_base[d.id]);''')
# 在处理 restoreAll 的分支末尾清除标志
c = c.replace('''            WriteFeature(d, self, g_base[d.id]);
            g_captured[d.id] = false;
            g_lastWritten[d.id] = 0;
        }
        return;
    }''',
'''            WriteFeature(d, self, g_base[d.id]);
            g_captured[d.id] = false;
            g_lastWritten[d.id] = 0;
            g_failCount[d.id] = 0;
        }
        if (g_shm) { g_shm->cmd.restoreAll = 0; for (int i = 0; i < F_COUNT; ++i) g_shm->cmd.on[i] = 0; }
        return;
    }''')

# ---------- P0-2: 自检用运行期偏移 ----------
c = c.replace('''    struct { const char* name; DWORD off; } chk[] = {
        { "MovementProperties", PC_OFF_MOVE },
        { "ViewProperties",     PC_OFF_VIEW },
        { "BattleProperties",   PC_OFF_BATTLE },
        { "TalentProperties",   PC_OFF_TALENT },
    };''',
'''    struct { const char* name; DWORD off; } chk[] = {
        { "MovementProperties", ptrmode::GetMoveOff()   },
        { "ViewProperties",     ptrmode::GetViewOff()   },
        { "BattleProperties",   ptrmode::GetBattleOff() },
        { "TalentProperties",   ptrmode::GetTalentOff() },
    };''')
c = c.replace('    diag::DLOGI("D202", "偏移自检通过 (0x%X/0x%X/0x%X/0x%X)",\n                PC_OFF_MOVE, PC_OFF_VIEW, PC_OFF_BATTLE, PC_OFF_TALENT);',
              '    diag::DLOGI("D202", "偏移自检通过 (0x%X/0x%X/0x%X/0x%X)",\n                ptrmode::GetMoveOff(), ptrmode::GetViewOff(), ptrmode::GetBattleOff(), ptrmode::GetTalentOff());')

# ---------- P1-5: 版本不匹配拒绝连接 ----------
c = c.replace('''    if (g_shm->magic != DMM_SHM_MAGIC) {''',
'''    if (g_shm->magic == DMM_SHM_MAGIC && g_shm->version != DMM_SHM_VER) {
        diag::DLOGE("D009", "共享内存版本不匹配: DLL=%u GUI=%u", DMM_SHM_VER, g_shm->version);
        return false;
    }
    if (g_shm->magic != DMM_SHM_MAGIC) {''')

# ---------- P1-6: 关闭模块名伪装（避免 msvcrt 冲突） ----------
c = c.replace('SpoofModuleName(L"msvcrt.dll")', 'SpoofModuleName(L"wldap32.dll")')
io.open(p1, 'w', encoding='utf-8').write(c)
print("P0-1/P0-2/P1-5/P1-6 fixed")

p2 = "D:/RS_TFS/AA/SR_DMM/src/core/dm_enc.h"
e = io.open(p2, encoding='utf-8').read()
e = e.replace("#define DM_HIDE_NAME 1", "#define DM_HIDE_NAME 0")   # 默认关闭伪装
io.open(p2, 'w', encoding='utf-8').write(e)
print("spoof disabled by default")

# ---------- P1-2: 精确类名匹配 + klass 缓存 ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.cpp"
d = io.open(p3, encoding='utf-8').read()
d = d.replace('''static bool ClassNameContains(DWORD klass, const char* want) {
    if (!Readable(klass, 0x60)) return false;
    char nm[96] = { 0 };
    if (!ReadStr(Rd(klass + 8), nm, 96)) return false;
    return strstr(nm, want) != nullptr;
}''',
'''static bool ClassNameEquals(DWORD klass, const char* want) {
    if (!Readable(klass, 0x60)) return false;
    char nm[96] = { 0 };
    if (!ReadStr(Rd(klass + 8), nm, 96)) return false;
    return strcmp(nm, want) == 0;
}

// 缓存首个命中的 klass，后续扫描只做 4 字节比较（快 100 倍）
static DWORD g_cachedKlass = 0;''')
d = d.replace('''                    DWORD k = *(DWORD*)p;
                    if (k < 0x1000000 || k >= 0x7FFF0000) continue;
                    if (k % 4) continue;
                    __try {
                        if (!ClassNameContains(k, "PlayerController")) continue;''',
'''                    DWORD k = *(DWORD*)p;
                    if (k < 0x1000000 || k >= 0x7FFF0000) continue;
                    if (k & 3) continue;
                    if (g_cachedKlass && k != g_cachedKlass) continue;
                    __try {
                        if (!ClassNameEquals(k, "PlayerController")) continue;
                        g_cachedKlass = k;''')
io.open(p3, 'w', encoding='utf-8').write(d)
print("P1-2 fixed + klass cache")

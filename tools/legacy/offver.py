import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()

# 读取偏移时校验版本，旧版本（错误值）直接丢弃
g = g.replace('''    // 校准偏移（0 = 未校准）
    g_offMove   = GetPrivateProfileIntA("offsets", "move",   0, path);''',
'''    // 偏移持久化版本：v2 起 life/max 固定为 0x10/0x18（v1 存过 0x8/0x10，作废）
    int offVer = GetPrivateProfileIntA("offsets", "ver", 1, path);
    if (offVer < 2) {
        g_offMove = g_offBattle = g_offLife = g_offMax = 0;
        Log("offsets: 旧版本数据已作废（ver=%d）", offVer);
    } else {
    g_offMove   = GetPrivateProfileIntA("offsets", "move",   0, path);''')
g = g.replace('''    g_offMax    = GetPrivateProfileIntA("offsets", "maxlife",0, path);''',
'''    g_offMax    = GetPrivateProfileIntA("offsets", "maxlife",0, path);
    }''')
# 保存时写 ver=2
g = g.replace('''    _snprintf_s(ob, sizeof(ob), _TRUNCATE, "%d", g_offMax);    WritePrivateProfileStringA("offsets", "maxlife",ob, tmp);''',
'''    _snprintf_s(ob, sizeof(ob), _TRUNCATE, "%d", g_offMax);    WritePrivateProfileStringA("offsets", "maxlife",ob, tmp);
    WritePrivateProfileStringA("offsets", "ver", "2", tmp);''')
io.open(p, 'w', encoding='utf-8').write(g)
print("offset versioning added")

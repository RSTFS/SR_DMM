import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

old_start = c.index("static void DumpIl2cppMethods() {")
old_end = c.index("static DWORD WINAPI Worker(LPVOID) {", old_start)
new = r'''static void DumpIl2cppMethods() {
    int n = il2::Init();
    BridgeLog("il2cpp API %d/11", n);
    if (!il2::Ready()) { BridgeLog("ERR il2cpp 不完整"); return; }

    const char* classes[][2] = {
        { "", "PlayerController" },
        { "", "MovementProperties" },
        { "", "ViewProperties" },
        { "", "BattleProperties" },
        { "", "TalentProperties" },
        { "", "KeyFactory" },
    };
    int done = 0;
    char path[MAX_PATH];
    static char setters[8192];

    for (int i = 0; i < 6; ++i) {
        void* k = il2::FindClass(classes[i][0], classes[i][1]);
        if (!k) { BridgeLog("  %s: 未找到", classes[i][1]); continue; }
        _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\sig_%s.txt", OutDir(), classes[i][1]);
        int cnt = il2::DumpMethodsFull(k, path);
        setters[0] = 0;
        int sc = il2::FindFloatSetters(k, setters, sizeof(setters));
        BridgeLog("  %s: %d 方法, %d 个 float-setter", classes[i][1], cnt, sc);
        if (sc) BridgeLog("    %s", setters);
        ++done;
    }
    BridgeLog(done ? "OK 签名导出完成（sig_*.txt）" : "ERR 未找到任何目标类");
}

'''
c = c[:old_start] + new + c[old_end:]
io.open(p, 'w', encoding='utf-8').write(c)
print("handler rewritten")

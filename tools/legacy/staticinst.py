import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_meta.cpp"
d = io.open(p, encoding='utf-8').read()

if "TryStaticInst" not in d:
    d = d.replace("bool Init() {", r'''
// 优先用 PlayerController 的静态字段 Inst（偏移 0x2C，权威 dump 已核对）
// 好处：立刻拿到游戏自己认为的"当前玩家"，不用堆扫描
static DWORD TryStaticInst() {
    if (!g_pcClass) return 0;
    DWORD sf = 0;
    __try { sf = *(DWORD*)((DWORD)g_pcClass + 0x5C); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!sf) { diag::DLOGE("M008", "static_fields 为空"); return 0; }
    DWORD inst = 0;
    __try { inst = *(DWORD*)(sf + 0x2C); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!inst) { diag::DLOGE("M009", "Inst 静态字段为空"); return 0; }
    DWORD k = Rd32(inst);
    if (k != (DWORD)g_pcClass) {
        diag::DLOGE("M010", "Inst=%08X klass=%08X 与 PlayerController=%08X 不符，改用扫描",
                    inst, k, (DWORD)g_pcClass);
        return 0;
    }
    diag::DLOGI("M011", "Inst(静态)=%08X 校验通过", inst);
    return inst;
}

bool Init() {''')

    d = d.replace('''    g_self = g_localFlagOff ? FindLocalPlayer() : 0;
    if (!g_self) { g_self = FindInstanceByKlass(g_pcClass); diag::DLOGE("M007", "退回任意实例 %08X", g_self); }''',
'''    g_self = TryStaticInst();                       // 先用静态 Inst
    if (!g_self && g_localFlagOff) g_self = FindLocalPlayer();
    if (!g_self) { g_self = FindInstanceByKlass(g_pcClass); diag::DLOGE("M007", "退回任意实例 %08X", g_self); }''')
    io.open(p, 'w', encoding='utf-8').write(d)
    print("static Inst path added")

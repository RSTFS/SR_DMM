import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

if "FieldWatch" not in c:
    c = c.replace("static DWORD WINAPI Worker(LPVOID) {", r'''
// ---------------------------------------------------------------------------
// 字段变化监视：每 400ms 采样 Movement/Battle 的若干字段，
// 只有变化超过 5% 才记录（谁跟着人物动，一眼可见）
// ---------------------------------------------------------------------------
static void FieldWatch() {
    static float last[16] = { 0 };
    static bool  inited = false;
    DWORD pc = ptrmode::Inst();
    if (!pc) return;

    struct S { DWORD slot; DWORD off; };
    static const S tabs[16] = {
        {0x9C,0x08},{0x9C,0x10},{0x9C,0x18},{0x9C,0x20},
        {0x9C,0x28},{0x9C,0x30},{0x9C,0x38},{0x9C,0x40},
        {0xA0,0x08},{0xA0,0x10},{0xA0,0x18},{0xA0,0x20},
        {0xA4,0x10},{0xA4,0x18},{0xA8,0x08},{0xA8,0x30},
    };
    for (int i = 0; i < 16; ++i) {
        float v = ptrmode::GetFieldOn(pc, tabs[i].slot, tabs[i].off);
        if (!inited) { last[i] = v; continue; }
        float d = v - last[i];
        if (d < 0) d = -d;
        float ref = (last[i] < 0 ? -last[i] : last[i]);
        if (ref > 0.0001f && d > ref * 0.05f) {
            diag::DLOGI("D277", "变化 slot=0x%X off=0x%02X  %.3f -> %.3f",
                        tabs[i].slot, tabs[i].off, last[i], v);
            last[i] = v;
        }
    }
    inited = true;
}

static DWORD WINAPI Worker(LPVOID) {''')

    c = c.replace('''        // 自动扫描：进入对局后逐个候选推进（每 6 秒一个）''',
'''        // 字段变化监视（每 400ms 采样，只记录变化）
        {
            static DWORD fwLast = 0;
            if (rbNow - fwLast > 400) { fwLast = rbNow; __try { FieldWatch(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
        }
        // 自动扫描：进入对局后逐个候选推进（每 6 秒一个）''')
    io.open(p, 'w', encoding='utf-8').write(c)
    print("field watcher added")

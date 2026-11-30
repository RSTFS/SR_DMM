import io

# 1) dm_meta: 本地玩家定位
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_meta.cpp"
d = io.open(p1, encoding='utf-8').read()
d = d.replace("bool Init() {", r'''
// 用 m_IsLocalPlayer 挑出"自己"，而不是堆里随便一个 PlayerController
static DWORD g_localFlagOff = 0;

static bool IsLocalAt(DWORD obj) {
    if (!g_localFlagOff) return false;
    uint8_t raw = Rd8(obj + g_localFlagOff);
    uint8_t key = Rd8(obj + g_localFlagOff + 1);
    uint8_t v = (uint8_t)(raw ^ key);
    if (v == 0x80) return true;                 // EncBool 约定
    if (raw && !key) return raw != 0;           // 明文 bool
    return false;
}

static DWORD FindLocalPlayer() {
    DWORD target = (DWORD)g_pcClass, addr = 0x00010000, limit = 0x7FFF0000;
    MEMORY_BASIC_INFORMATION mbi;
    int scanned = 0, locals = 0;
    while (addr < limit) {
        if (!VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi))) break;
        DWORD base = (DWORD)(uintptr_t)mbi.BaseAddress, size = (DWORD)mbi.RegionSize;
        bool ok = (mbi.State == MEM_COMMIT) &&
                  ((mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) != 0) &&
                  size >= 0x1000 && size <= 0x4000000;
        if (ok) {
            __try {
                for (DWORD q = base; q + 8 < base + size; q += 4) {
                    if (*(DWORD*)q != target) continue;
                    ++scanned;
                    if (IsLocalAt(q)) { ++locals; diag::DLOGI("M005", "本地玩家候选 %08X", q); return q; }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        DWORD next = base + size;
        if (next <= addr) break;
        addr = next;
    }
    diag::DLOGE("M006", "未找到本地玩家（扫描实例 %d 个）", scanned);
    return 0;
}

bool Init() {''')

d = d.replace('''    g_self = FindInstanceByKlass(g_pcClass);''',
'''    g_localFlagOff = FieldOffset("PlayerController", "m_IsLocalPlayer", nullptr);
    diag::DLOGI("M004", "m_IsLocalPlayer 偏移=0x%X", g_localFlagOff);
    g_self = g_localFlagOff ? FindLocalPlayer() : 0;
    if (!g_self) { g_self = FindInstanceByKlass(g_pcClass); diag::DLOGE("M007", "退回任意实例 %08X", g_self); }''')
io.open(p1, 'w', encoding='utf-8').write(d)
print("local player selection added")

# 2) ptrmode: 允许外部指定实例
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.h"
h = io.open(p2, encoding='utf-8').read()
if "ForceInst" not in h:
    h = h.replace("DWORD Inst();", "DWORD Inst();\nvoid  ForceInst(DWORD obj);")
    io.open(p2, 'w', encoding='utf-8').write(h)

p3 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.cpp"
c = io.open(p3, encoding='utf-8').read()
if "ForceInst" not in c:
    c = c.replace("DWORD Inst() {", "void ForceInst(DWORD obj) { g_inst = obj; }\n\nDWORD Inst() {")
    io.open(p3, 'w', encoding='utf-8').write(c)

# 3) Worker 里用 meta 结果覆盖实例
p4 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
w = io.open(p4, encoding='utf-8').read()
w = w.replace('#include "dm_il2cpp.h"', '#include "dm_il2cpp.h"\n#include "dm_meta.h"')
if "meta::Init()" not in w:
    w = w.replace('''    if (!ptrmode::InitInst()) {''',
'''    if (meta::Init()) {
        DWORD lp = meta::Self();
        if (lp) { ptrmode::ForceInst(lp); BridgeLog("已锁定本地玩家 %08X", lp); }
    }
    if (!ptrmode::InitInst()) {''')
io.open(p4, 'w', encoding='utf-8').write(w)
print("worker wired")

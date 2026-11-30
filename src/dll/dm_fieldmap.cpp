#include "dm_fieldmap.h"
#include "dm_il2cpp.h"
#include "dm_ptr.h"          // 复用 ptrmode 的密钥环，不再维护第二份
#include "../core/dm_diag.h"
#include <stdio.h>
#include <string.h>

namespace meta {

static void* g_pcClass = nullptr;          // PlayerController
static DWORD g_self    = 0;
static DWORD g_maxKey  = 0;                // 加密浮点索引上限（0 表示不加密）
static DWORD g_keysPtr = 0;                // 密钥数组内联地址
static volatile long g_initBusy = 0;       // 防止并发 / 重入
static DWORD g_lastTry = 0;                // 上次尝试时间（3s 退避）
static int   g_tries   = 0;                // 尝试次数（超过上限就彻底放弃，避免刷日志）

static bool Ensure();                      // 懒初始化（定义在下方）

static bool Rd(DWORD a, void* dst, int n) {
    __try { memcpy(dst, (void*)a, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static DWORD Rd32(DWORD a) { DWORD v = 0; Rd(a, &v, 4); return v; }
static uint8_t Rd8(DWORD a) { uint8_t v = 0; Rd(a, &v, 1); return v; }

static bool Readable(DWORD a, int n) {
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery((LPCVOID)a, &m, sizeof(m))) return false;
    if (m.State != MEM_COMMIT) return false;
    if (m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return ((DWORD)m.RegionSize >= (DWORD)n);
}

bool Ready() { return g_pcClass && g_self && ValidSelf(); }
DWORD Self() { return g_self; }
bool ValidSelf() { return g_self && Readable(g_self, 0x200) && Rd32(g_self) == (DWORD)g_pcClass; }

// 扫描堆：只比较 klass 指针是否等于目标类，命中即可（比字符串匹配快得多）
static DWORD FindInstanceByKlass(void* klass) {
    DWORD target = (DWORD)klass;
    DWORD addr = 0x00010000, limit = 0x7FFF0000, found = 0;
    MEMORY_BASIC_INFORMATION mbi;
    while (addr < limit && !found) {
        if (!VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi))) break;
        DWORD base = (DWORD)(uintptr_t)mbi.BaseAddress, size = (DWORD)mbi.RegionSize;
        bool ok = (mbi.State == MEM_COMMIT) &&
                  ((mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) != 0) &&
                  size >= 0x1000 && size <= 0x4000000;
        if (ok) {
            __try {
                for (DWORD q = base; q + 8 < base + size; q += 4) {
                    if (*(DWORD*)q == target) {
                        DWORD cand = q;
                        DWORD k2 = Rd32(cand);
                        if (k2 == target) { found = cand; break; }   // 对象首字段就是 klass
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        DWORD next = base + size;
        if (next <= addr) break;
        addr = next;
    }
    return found;
}

// 加密浮点：{ raw(u32)@0, idx(u8)@4 }，dec = raw ^ keys[idx]
float ReadF(DWORD obj, DWORD off) {
    if (!obj || !Readable(obj + off, 8)) return 0.0f;
    DWORD raw = Rd32(obj + off);
    uint8_t idx = Rd8(obj + off + 4);
    float plain = 0.0f; memcpy(&plain, &raw, 4);
    if (g_maxKey == 0 || !g_keysPtr || idx >= g_maxKey) return plain;

    DWORD key = Rd32(g_keysPtr + (DWORD)idx * 4);
    DWORD d = raw ^ key;
    float dec = 0.0f; memcpy(&dec, &d, 4);
    // 明文合理而解密不合理 -> 按明文理解；反之按解密
    bool plainOk = (plain > -1e6f && plain < 1e6f) && (plain == 0.0f || (plain > 1e-6f || plain < -1e-6f));
    bool decOk   = (dec   > -1e6f && dec   < 1e6f) && (dec   == 0.0f || (dec   > 1e-6f || dec   < -1e-6f));
    if (decOk && !plainOk) return dec;
    if (plainOk && !decOk) return plain;
    if (decOk && plainOk)  return dec;      // 两者都合理时优先解密值（该游戏字段为 EncFloat）
    return plain;
}

bool WriteF(DWORD obj, DWORD off, float v) {
    if (!obj || !Readable(obj + off, 8)) return false;
    DWORD raw = Rd32(obj + off);
    uint8_t idx = Rd8(obj + off + 4);
    float plain = 0.0f; memcpy(&plain, &raw, 4);

    // 判定该字段是加密还是明文：若解密后与"当前语义值"更接近则为加密
    bool encrypted = false;
    if (g_maxKey && g_keysPtr && idx < g_maxKey) {
        DWORD key = Rd32(g_keysPtr + (DWORD)idx * 4);
        DWORD d = raw ^ key;
        float dec = 0.0f; memcpy(&dec, &d, 4);
        if (dec > -1e6f && dec < 1e6f) encrypted = true;
    }
    DWORD bits = 0; memcpy(&bits, &v, 4);
    DWORD out = bits;
    if (encrypted) {
        DWORD key = Rd32(g_keysPtr + (DWORD)idx * 4);
        out = bits ^ key;
    }
    __try { *(DWORD*)(obj + off) = out; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 在类的字段表里查找：名字包含 substr 且类型名包含 typeName
DWORD FieldOffset(const char* className, const char* nameSubstr, const char* typeName) {
    if (!il2::Ready()) { if (!Ensure()) return 0; }   // 首次调用自动补做 il2cpp 初始化
    void* k = il2::FindClass("", className);
    if (!k) return 0;
    void* iter = nullptr;
    DWORD hit = 0;
    __try {
        for (;;) {
            void* f = nullptr;
            if (!il2::NextField(k, &iter, &f)) break;
            const char* nm = il2::FieldName(f);
            const char* tp = il2::FieldTypeName(f);
            if (!nm) continue;
            bool nameOk = !nameSubstr || !*nameSubstr || strstr(nm, nameSubstr);
            bool typeOk = !typeName || !*typeName || (tp && strstr(tp, typeName));
            if (nameOk && typeOk) { hit = (DWORD)il2::FieldOffsetRaw(f); break; }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return hit;
}

// 在 PlayerController 里找"类型为 typeName 的字段"，即子对象槽位
DWORD SlotOffset(const char* typeName) {
    if (!g_pcClass && !Ensure()) return 0;
    if (!g_pcClass) return 0;
    void* iter = nullptr;
    DWORD hit = 0;
    __try {
        for (;;) {
            void* f = nullptr;
            if (!il2::NextField(g_pcClass, &iter, &f)) break;
            const char* tp = il2::FieldTypeName(f);
            if (tp && strstr(tp, typeName)) { hit = (DWORD)il2::FieldOffsetRaw(f); break; }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return hit;
}

int DumpFields(const char* className, const char* outPath) {
    if (!il2::Ready()) { if (!Ensure()) return 0; }
    void* k = il2::FindClass("", className);
    if (!k) return 0;
    return il2::DumpFieldsFull(k, outPath);
}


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

bool Init(bool deep) {
    if (!il2::Init() || !il2::Ready()) { diag::DLOGE("M001", "il2cpp 不可用"); return false; }
    g_pcClass = il2::FindClass("", "PlayerController");
    if (!g_pcClass) { diag::DLOGE("M002", "未找到 PlayerController"); return false; }

    g_localFlagOff = FieldOffset("PlayerController", "m_IsLocalPlayer", nullptr);
    diag::DLOGI("M004", "m_IsLocalPlayer 偏移=0x%X", g_localFlagOff);
    g_self = TryStaticInst();                       // 先用静态 Inst（便宜）
    if (!g_self && deep && g_localFlagOff) g_self = FindLocalPlayer();   // 堆扫描很贵，只有 deep 才做
    if (!g_self && deep) { g_self = FindInstanceByKlass(g_pcClass); diag::DLOGE("M007", "退回任意实例 %08X", g_self); }
    diag::DLOGI("M003", "PlayerController=%p 实例=%08X", diag::MaskAddr(g_pcClass), g_self);

    // 密钥环：直接复用 ptrmode 从 KeyFactory 解析出来的那一份，
    // 避免第二套 g_maxKey/g_keysPtr 与真值脱节（旧实现在这里是空壳，等于永远拿不到密钥）
    g_keysPtr = ptrmode::KeysPtr();
    g_maxKey  = (DWORD)ptrmode::MaxIdx();
    diag::DLOGI("M012", "密钥环复用 ptrmode: keys=%08X maxIdx=%u", g_keysPtr, g_maxKey);

    return g_pcClass != nullptr;                    // 只要类解析成功就能按名查字段
}

// 懒初始化：调用方不必关心时序，3 秒退避、最多 10 次
static bool Ensure() {
    if (g_pcClass) return true;
    if (g_tries >= 10) return false;
    DWORD now = GetTickCount();
    if (g_lastTry && now - g_lastTry < 3000) return false;
    if (InterlockedCompareExchange(&g_initBusy, 1, 0) != 0) return false;
    g_lastTry = now;
    ++g_tries;
    bool ok = Init(false);
    InterlockedExchange(&g_initBusy, 0);
    if (!ok && g_tries >= 10) diag::DLOGE("M013", "meta 初始化放弃（连续 %d 次失败）", g_tries);
    return ok;
}

} // namespace meta

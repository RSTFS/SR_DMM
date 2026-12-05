#include "dm_journal.h"
#include "dm_patch.h"
#include "../core/dm_diag.h"

namespace journal {

static const int kCap = 1024;
static Entry g_e[kCap];
static int   g_n = 0;
static unsigned g_nextId = 1;
static volatile long g_gen = 0;

void SetGeneration(int gen) { InterlockedExchange(&g_gen, gen); }
int  Generation() { return (int)InterlockedCompareExchange(&g_gen, 0, 0); }

static bool ReadAt(DWORD addr, DWORD* out) {
    if (!addr) return false;
    __try { *out = *(DWORD*)addr; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

unsigned Record(int ownerFeature, Kind kind, DWORD target, DWORD original, DWORD expected, const char* note) {
    if (!target) return 0;
    // 建议嬉约：同一目标尚未还原时，不重复登记，只更新预期值
    for (int i = 0; i < g_n; ++i) {
        if (g_e[i].state == S_APPLIED && g_e[i].target == target && g_e[i].kind == kind) {
            if (expected != kAnyValue) g_e[i].expected = expected;
            return g_e[i].id;
        }
    }
    if (g_n >= kCap) {
        static bool once = false;
        if (!once) { once = true; diag::DLOGE("D077", "\u8d26\u672c\u5df2\u6ee1 (%d)\uff0c\u540e\u7eed\u4fee\u6539\u65e0\u6cd5\u767b\u8bb0", kCap); }
        return 0;
    }
    Entry& e = g_e[g_n];
    e.id = g_nextId++;
    e.ownerFeature = ownerFeature;
    e.kind = kind;
    e.target = target;
    e.original = original;
    e.expected = expected;
    e.state = S_APPLIED;
    e.gen = Generation();
    e.note = note;
    ++g_n;
    return e.id;
}

unsigned RecordAuto(int ownerFeature, Kind kind, DWORD target, DWORD expected, const char* note) {
    DWORD orig = 0;
    if (!ReadAt(target, &orig)) return 0;
    return Record(ownerFeature, kind, target, orig, expected, note);
}

int Count(State s) {
    int c = 0;
    for (int i = 0; i < g_n; ++i) if (g_e[i].state == s) ++c;
    return c;
}

int Total() { return g_n; }

int RestoreAll() {
    int ok = 0, conflict = 0, gone = 0, failed = 0;
    // 逆序：后改的先还，避免依赖倒挂
    for (int i = g_n - 1; i >= 0; --i) {
        Entry& e = g_e[i];
        if (e.state != S_APPLIED) continue;

        // 字段类：对象代次变了就不碰旧地址
        if (e.kind == K_FIELD && e.gen != Generation()) {
            e.state = S_TARGET_GONE; ++gone; continue;
        }

        DWORD cur = 0;
        if (!ReadAt(e.target, &cur)) { e.state = S_TARGET_GONE; ++gone; continue; }

        // 当前值既不是我方写入值、也不是原值 → 有第三方改过，不覆盖
        if (e.expected != kAnyValue && cur != e.expected && cur != e.original) {
            e.state = S_CONFLICT; ++conflict;
            diag::DLOGE("D077", "\u8d26\u672c #%u \u5730\u5740 %08X \u5f53\u524d\u503c %08X \u65e2\u975e\u539f\u503c %08X \u4e5f\u975e\u9884\u671f %08X\uff0c\u8df3\u8fc7",
                        e.id, e.target, cur, e.original, e.expected);
            continue;
        }
        if (cur == e.original) { e.state = S_RESTORED; ++ok; continue; }  // 已被别人改回

        e.state = S_RESTORING;
        DWORD oldProt = 0;
        bool wrote = false;
        if (patch::ProtectMemEx((void*)e.target, 4, PAGE_READWRITE, &oldProt)) {
            __try { *(DWORD*)e.target = e.original; wrote = true; }
            __except (EXCEPTION_EXECUTE_HANDLER) { wrote = false; }
            FlushInstructionCache(GetCurrentProcess(), (void*)e.target, 4);
        }
        if (wrote) { e.state = S_RESTORED; ++ok; }
        else       { e.state = S_FAILED;   ++failed; }
    }

    diag::DLOGI("D077", "\u8d26\u672c\u8fd8\u539f\uff1a\u6210\u529f %d\uff0c\u51b2\u7a81 %d\uff0c\u76ee\u6807\u6d88\u5931 %d\uff0c\u5931\u8d25 %d\uff08\u5171 %d \u6761\uff09",
                ok, conflict, gone, failed, g_n);
    return ok;
}

void Report() {
    int applied = Count(S_APPLIED);
    if (applied == 0 && g_n == 0) return;
    diag::DLOGI("D077", "\u8d26\u672c\u72b6\u6001\uff1a\u5f85\u8fd8\u539f %d / \u603b\u8bb0\u5f55 %d\uff08\u4ee3\u6b21 %d\uff09", applied, g_n, Generation());
}

void Clear() { g_n = 0; }

} // namespace journal

#include "dm_hooktab.h"
#include "dm_il2cpp.h"
#include "dm_patch.h"
#include "../core/dm_diag.h"
#include <stdio.h>
#include <string.h>

namespace hooktab {

static bool IsInstalled(const Def& d) { return d.tramp && *d.tramp != nullptr; }

bool Ensure(Def* defs, int n, const char* tag, bool on) {
    for (int i = 0; i < n; ++i) {
        Def& d = defs[i];
        if (!d.tag || strcmp(d.tag, tag) != 0) continue;
        if (!on) return true;                 // 关闭时不主动卸载（避免中途恢复引发崩溃）
        if (IsInstalled(d)) return true;
        void* slot = nullptr;
        void* orig = nullptr;
        slot = il2::HookMethodAnyPointer(d.cls, d.method, d.argc, d.stub, &orig);
        if (!slot || !orig) {
            static bool warned = false;
            if (!warned) { warned = true; diag::DLOGE("D056", "hook[%s] %s.%s \u5b89\u88c5\u5931\u8d25", d.tag, d.cls, d.method); }
            return false;
        }
        *d.tramp = orig;
        if (d.slotOut) *d.slotOut = (DWORD)slot;
        diag::DLOGI("D056", "hook[%s] %s.%s/%d \u5df2\u5b89\u88c5 slot=%08X", d.tag, d.cls, d.method, d.argc, (unsigned)slot);
        return true;
    }
    return false;
}

void Disable(Def* defs, int n) {
    for (int i = 0; i < n; ++i) {
        Def& d = defs[i];
        if (!IsInstalled(d)) continue;
        if (d.slotOut && *d.slotOut) {
            DWORD o1 = 0;
            // 还原成 trampoline 即"恢复原函数"
            if (patch::ProtectMemEx((void*)*d.slotOut, 4, PAGE_READWRITE, &o1)) {
                __try { *(void**)*d.slotOut = *d.tramp; } __except (EXCEPTION_EXECUTE_HANDLER) {}
            }
        }
        *d.tramp = nullptr;
    }
    diag::DLOGI("D056", "hook \u5168\u90e8\u5df2\u6062\u590d");
}

void LogCounters(Def* defs, int n) {
    static DWORD last = 0;
    DWORD now = GetTickCount();
    if (now - last < 5000) return;
    last = now;
    char buf[256] = { 0 };
    for (int i = 0; i < n; ++i) {
        if (!defs[i].hits) continue;
        char one[48];
        _snprintf_s(one, sizeof(one), _TRUNCATE, "%s=%ld ", defs[i].tag, *defs[i].hits);
        strcat_s(buf, sizeof(buf), one);
    }
    diag::DLOGI("D055", "hook \u547d\u4e2d  %s", buf);
}

} // namespace hooktab

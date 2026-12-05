// dm_feature_io.cpp - 功能字段读写（密文/明文两条链路）
#include "dm_feature.h"
#include "dm_ptr.h"
#include "../core/dm_diag.h"
#include "dm_ptr_internal.h"
#include "dm_journal.h"

// \u5b50\u5bf9\u8c61\u5408\u6cd5\u6027\uff1a\u975e\u7a7a\u3001\u53ef\u8bfb\u3001\u4e14\u5b83\u7684\u7c7b\u6307\u9488\u770b\u8d77\u6765\u662f\u771f\u7684\u7c7b
// \uff08\u91cd\u5efa/\u91ca\u653e\u540e\u7684\u5b50\u5bf9\u8c61\u4f1a\u62ff\u5230\u5783\u573e\u6307\u9488\uff0c\u76f4\u63a5\u5199\u5fc5\u5d29\uff09
static bool SubObjectOk(DWORD sub, DWORD need) {
    if (!sub || sub < 0x10000) return false;
    if (!ptrmode::Readable(sub, need)) return false;
    DWORD k = 0;
    __try { k = *(DWORD*)sub; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (k < 0x10000) return false;
    if (!ptrmode::Readable(k, 0x20)) return false;
    return true;
}


float FeatureRead(const FeatureDesc& d, DWORD pc) {
    if (d.objSlot == 0 || !pc) return 0.0f;
    float v = 0.0f;
    __try {
        DWORD sub = ptrmode::ReadPtr(pc + d.objSlot);
        if (!SubObjectOk(sub, d.fieldOff + 8)) return 0.0f;
        v = IsPlain(d.kind) ? ptrmode::ReadPlainF(sub + d.fieldOff)
                            : ptrmode::GetFieldOn(pc, d.objSlot, d.fieldOff);
    } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0.0f; }
    return v;
}


bool FeatureWrite(const FeatureDesc& d, DWORD pc, float target, bool allowed) {
    if (!allowed || d.objSlot == 0 || !pc) return false;
    bool ok = false;
    DWORD addr = 0, before = 0, after = 0;
    __try {
        DWORD sub = ptrmode::ReadPtr(pc + d.objSlot);
        if (!SubObjectOk(sub, d.fieldOff + 8)) return false;
        addr = sub + d.fieldOff;
        __try { before = *(DWORD*)addr; } __except (EXCEPTION_EXECUTE_HANDLER) { before = 0; }
        if (IsPlain(d.kind)) ok = ptrmode::WritePlainF(addr, target);
        else                 ok = ptrmode::SetFieldOn(pc, d.objSlot, d.fieldOff, target);
    } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    // 建议：字段写入也记账，expected 取写后回读的原始字节
    if (ok && addr) {
        __try { after = *(DWORD*)addr; } __except (EXCEPTION_EXECUTE_HANDLER) { after = 0; }
        if (after) journal::Record(-1, journal::K_FIELD, addr, before, after, "field");
    }
    return ok;
}

float FeatureValue(const FeatureDesc& d, float base, float want) {
    float w = want;
    if (w < d.lo) w = d.lo;
    if (w > d.hi) w = d.hi;
    return IsPct(d.kind) ? base * (w / 100.0f) : w;
}

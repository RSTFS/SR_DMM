// dm_feature_io.cpp - 功能字段读写（密文/明文两条链路）
#include "dm_feature.h"
#include "dm_ptr.h"
#include "../core/dm_diag.h"

float FeatureRead(const FeatureDesc& d, DWORD pc) {
    if (d.objSlot == 0 || !pc) return 0.0f;
    if (IsPlain(d.kind)) {
        DWORD sub = ptrmode::ReadPtr(pc + d.objSlot);
        return sub ? ptrmode::ReadPlainF(sub + d.fieldOff) : 0.0f;
    }
    return ptrmode::GetFieldOn(pc, d.objSlot, d.fieldOff);
}

bool FeatureWrite(const FeatureDesc& d, DWORD pc, float target, bool allowed) {
    if (!allowed || d.objSlot == 0 || !pc) return false;
    if (IsPlain(d.kind)) {
        DWORD sub = ptrmode::ReadPtr(pc + d.objSlot);
        return sub && ptrmode::WritePlainF(sub + d.fieldOff, target);
    }
    return ptrmode::SetFieldOn(pc, d.objSlot, d.fieldOff, target);
}

float FeatureValue(const FeatureDesc& d, float base, float want) {
    float w = want;
    if (w < d.lo) w = d.lo;
    if (w > d.hi) w = d.hi;
    return IsPct(d.kind) ? base * (w / 100.0f) : w;
}

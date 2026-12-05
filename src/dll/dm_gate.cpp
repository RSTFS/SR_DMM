#include "dm_gate.h"
#include "dm_ptr.h"
#include "dm_bridge.h"
#include "dm_feature.h"
#include "../core/dm_diag.h"

extern volatile long g_exiting;

namespace gate {

State Evaluate() {
    Input in;
    in.stopping  = (g_stopping != 0);
    in.exiting   = (g_exiting != 0);
    in.readOnly  = (g_readOnly != 0) || ptrmode::ReadOnly();
    in.paused    = (g_paused != 0);
    in.keysOk    = (ptrmode::MaxIdx() != 0) && (ptrmode::KeysPtr() != 0);
    in.instance  = ptrmode::Inst();
    in.offsetsOk = g_offsetsOk;
    in.keyMax    = ptrmode::MaxIdx();
    return EvaluateFrom(in);
}

void Heartbeat(const State& s, uint32_t intervalMs) {
    static uint32_t lastTick = 0;
    static long lastSnap = -2;
    uint32_t now = GetTickCount();
    long snap = (long)s.reason * 1000000L + (long)(s.in.instance & 0xFFFFF);
    bool changed = (snap != lastSnap);
    if (!changed && (now - lastTick) < intervalMs) return;
    lastTick = now;
    lastSnap = snap;
    diag::DLOGI("D061", "门=%s 实例=%08X 偏移=%d 密钥=%u 只读=%d 暂停=%d 停止=%d",
                ReasonName(s.reason), s.in.instance, (int)s.in.offsetsOk,
                (unsigned)s.in.keyMax, (int)s.in.readOnly, (int)s.in.paused, (int)s.in.stopping);
}

} // namespace gate

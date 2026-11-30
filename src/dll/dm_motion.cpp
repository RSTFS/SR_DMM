#include "dm_motion.h"
#include "dm_il2cpp.h"
#include "dm_fieldmap.h"
#include "../core/dm_diag.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

namespace move {

static void* g_tfClass   = nullptr;    // UnityEngine.Transform
static void* g_v3Class   = nullptr;    // UnityEngine.Vector3
static void* g_mGetTrans = nullptr;    // Component.get_transform
static void* g_mGetPos   = nullptr;    // Transform.get_position
static void* g_mSetPos   = nullptr;    // Transform.set_position
static DWORD g_pc        = 0;
static DWORD g_tf        = 0;          // 缓存的 Transform 指针
static float g_last[3]   = { 0, 0, 0 };
static float g_extra[3]  = { 0, 0, 0 };   // 上一帧自己外推出去的量，下一帧要先扣掉
static bool  g_hasLast   = false;

bool Ready() { return g_mGetPos && g_mSetPos && g_mGetTrans && g_pc; }

// Vector3 是值类型：runtime_invoke 返回的是装箱对象，x/y/z 在 +0x08/+0x0C/+0x10
static bool ReadVec3(void* boxed, float* out) {
    if (!boxed) return false;
    __try {
        DWORD b = (DWORD)boxed;
        float x = *(float*)(b + 0x08);
        float y = *(float*)(b + 0x0C);
        float z = *(float*)(b + 0x10);
        if (!(x > -1e7f && x < 1e7f) || !(y > -1e7f && y < 1e7f) || !(z > -1e7f && z < 1e7f)) return false;
        out[0] = x; out[1] = y; out[2] = z;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 构造装箱 Vector3
static void* MakeVec3(float x, float y, float z) {
    if (!g_v3Class) return nullptr;
    void* obj = il2::ObjectNew(g_v3Class);
    if (!obj) return nullptr;
    __try {
        *(float*)((DWORD)obj + 0x08) = x;
        *(float*)((DWORD)obj + 0x0C) = y;
        *(float*)((DWORD)obj + 0x10) = z;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return obj;
}

bool Init(DWORD pcObject) {
    g_pc = pcObject;
    g_tfClass = il2::FindClass("UnityEngine", "Transform");
    g_v3Class = il2::FindClass("UnityEngine", "Vector3");
    void* compClass = il2::FindClass("UnityEngine", "Component");
    if (!g_tfClass || !g_v3Class || !compClass) {
        diag::DLOGE("P001", "Transform/Vector3/Component 未找到 tf=%p v3=%p comp=%p",
                    diag::MaskAddr(g_tfClass), diag::MaskAddr(g_v3Class), diag::MaskAddr(compClass));
        return false;
    }
    g_mGetTrans = il2::FindMethod(compClass, "get_transform", 0);
    g_mGetPos   = il2::FindMethod(g_tfClass, "get_position", 0);
    g_mSetPos   = il2::FindMethod(g_tfClass, "set_position", 1);
    diag::DLOGI("P002", "Transform 方法: get_transform=%p get_position=%p set_position=%p",
                diag::MaskAddr(g_mGetTrans), diag::MaskAddr(g_mGetPos), diag::MaskAddr(g_mSetPos));
    return Ready();
}

bool GetPos(float* xyz) {
    if (!Ready() || !g_pc) return false;
    char err[64] = { 0 };
    if (!g_tf) {
        void* t = il2::Invoke(g_mGetTrans, (void*)g_pc, nullptr, err, sizeof(err));
        if (!t) { diag::DLOGE("P003", "get_transform 失败 %s", err); return false; }
        g_tf = (DWORD)t;
    }
    void* boxed = il2::Invoke(g_mGetPos, (void*)g_tf, nullptr, err, sizeof(err));
    if (!boxed) { diag::DLOGE("P004", "get_position 失败 %s", err); g_tf = 0; return false; }
    return ReadVec3(boxed, xyz);
}

bool SetPos(float x, float y, float z) {
    if (!Ready() || !g_tf) return false;
    void* v = MakeVec3(x, y, z);
    if (!v) return false;
    void* args[1] = { v };
    char err[64] = { 0 };
    void* r = il2::Invoke(g_mSetPos, (void*)g_tf, args, err, sizeof(err));
    (void)r;
    return err[0] == 0;
}

void Reset() { g_hasLast = false; g_tf = 0; g_extra[0] = g_extra[1] = g_extra[2] = 0.0f; }

bool Tick(float factorPercent) {
    if (!Ready()) return false;
    float cur[3];
    if (!GetPos(cur)) return false;

    // 先扣掉上一帧"自己额外推出去"的那一段，恢复成游戏真实位置。
    // 不扣的话 dx 会包含上次外推量，形成 dx_n = v + (f-1)*dx_{n-1} 的正反馈，
    // 稳态变成 v/(2-f)：150% 实际约 200%，200% 直接发散。
    cur[0] -= g_extra[0]; cur[1] -= g_extra[1]; cur[2] -= g_extra[2];
    g_extra[0] = g_extra[1] = g_extra[2] = 0.0f;

    if (!g_hasLast) { memcpy(g_last, cur, sizeof(cur)); g_hasLast = true; return false; }

    float dx = cur[0] - g_last[0], dy = cur[1] - g_last[1], dz = cur[2] - g_last[2];
    float dist2 = dx * dx + dz * dz;                 // 只看水平位移（跳跃时 y 单独处理）
    float f = factorPercent / 100.0f;
    if (f < 1.0f) f = 1.0f;

    bool moved = false;
    if (dist2 > 0.0004f && dist2 < 25.0f) {          // 过滤掉瞬移/抖动
        float extraX = dx * (f - 1.0f);
        float extraZ = dz * (f - 1.0f);
        if ((extraX * extraX + extraZ * extraZ) > 1e-8f) {
            if (SetPos(cur[0] + extraX, cur[1], cur[2] + extraZ)) {
                g_extra[0] = extraX; g_extra[1] = 0.0f; g_extra[2] = extraZ;
                moved = true;
            }
        }
    }
    memcpy(g_last, cur, sizeof(cur));                // 记录真实位置，不含本次外推
    return moved;
}

} // namespace move

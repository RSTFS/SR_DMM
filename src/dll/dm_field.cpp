// dm_field.cpp - 字段读写：三件套解析 + 单字段 EncFloat/EncBool 访问器。
// 偏移全部来自 dm::off 或可覆盖全局，本文件不再出现裸十六进制偏移。
#include "dm_ptr.h"
#include "dm_ptr_internal.h"

namespace ptrmode {

bool Props(DWORD& mv, DWORD& vw, DWORD& bt) {
    mv = Rd(g_inst + PC_MOVE);
    vw = Rd(g_inst + PC_VIEW);
    bt = Rd(g_inst + PC_BATTLE);
    return mv && vw && bt;
}

float Life()    { if (!g_inst) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(b, dm::sz::BATTLE) ? DecF(b + OFF_LIFE) : 0.0f; }
float MaxLife() { if (!g_inst) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(b, dm::sz::BATTLE) ? DecF(b + OFF_MAXLIFE) : 0.0f; }
float Speed()   { if (!g_inst) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(m, dm::sz::MOVE_HEAD) ? DecF(m + MOV_SPEED) : 0.0f; }
float Fog()     { if (!g_inst) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(v, dm::sz::VIEW) ? DecF(v + VIEW_FOG) : 0.0f; }

float SpeedResult() {
    if (!g_inst) return 0.0f;
    DWORD m = Rd(g_inst + PC_MOVE);
    return Readable(m, dm::sz::MOVE) ? DecF(m + (DWORD)dm::off::MOV_SPEED) : 0.0f;
}

bool SetSpeed(float x) { if (!g_inst) return false; DWORD m, v, b; Props(m, v, b); return Readable(m, dm::sz::MOVE_HEAD) && EncF(m + MOV_SPEED, x); }
bool SetFog(float x)   { if (!g_inst) return false; DWORD m, v, b; Props(m, v, b); return Readable(v, dm::sz::VIEW) && EncF(v + VIEW_FOG, x); }
bool SetLife(float x)  { if (!g_inst) return false; DWORD m, v, b; Props(m, v, b); return Readable(b, dm::sz::BATTLE) && EncF(b + OFF_LIFE, x); }


// ---- 扩展读写（第 2 批功能）----
static bool HasAll() { return g_inst != 0 && g_keys != 0 && g_maxIdx != 0; }

float CameraHeight() { if (!HasAll()) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(v, dm::sz::VIEW) ? DecF(v + (DWORD)dm::off::VIEW_CAMERA_HEIGHT) : 0.0f; }
float HidingDist()   { if (!HasAll()) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(v, dm::sz::VIEW) ? DecF(v + (DWORD)dm::off::VIEW_HIDING_DISTANCE) : 0.0f; }

bool SetCameraHeight(float x) { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(v, dm::sz::VIEW) && EncF(v + (DWORD)dm::off::VIEW_CAMERA_HEIGHT, x); }
bool SetHidingDist(float x)   { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(v, dm::sz::VIEW) && EncF(v + (DWORD)dm::off::VIEW_HIDING_DISTANCE, x); }
bool SetSpeedUp(float x)      { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(m, dm::sz::MOVE) && EncF(m + (DWORD)dm::off::MOV_SPEED_UP, x); }
bool SetRotation(float x)     { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(m, dm::sz::MOVE) && EncF(m + (DWORD)dm::off::MOV_ROTATION, x); }
bool SetJumpVelocity(float x) { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(m, dm::sz::MOVE) && EncF(m + (DWORD)dm::off::MOV_JUMP_VELOCITY, x); }
bool SetJumpInterval(float x) { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(m, dm::sz::MOVE) && EncF(m + (DWORD)dm::off::MOV_JUMP_INTERVAL, x); }
bool SetMaxLife(float x)      { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(b, dm::sz::BATTLE) && EncF(b + OFF_MAXLIFE, x); }

float GetMaxLife2() { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(b, dm::sz::BATTLE) ? DecF(b + (DWORD)dm::off::BAT_MAX_LIFE) : 0.0f; }
float GetSpeedUp()  { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(m, dm::sz::MOVE) ? DecF(m + (DWORD)dm::off::MOV_SPEED_UP) : 0.0f; }
float GetRotation() { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(m, dm::sz::MOVE) ? DecF(m + (DWORD)dm::off::MOV_ROTATION) : 0.0f; }
float GetJumpVel()  { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(m, dm::sz::MOVE) ? DecF(m + (DWORD)dm::off::MOV_JUMP_VELOCITY) : 0.0f; }
float GetJumpIntv() { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(m, dm::sz::MOVE) ? DecF(m + (DWORD)dm::off::MOV_JUMP_INTERVAL) : 0.0f; }

// 天赋：PlayerController.m_TalentProperties @0xA8 -> door 0x8 / jailDoor 0x18 / lock 0x20 / trap? 用 0x8/0x18/0x20
bool SetTalent(int which, float x) {
    if (!HasAll()) return false;
    DWORD tal = Rd(g_inst + PC_TALENT);
    if (!Readable(tal, dm::sz::TALENT)) return false;
    DWORD off = (which == 0) ? (DWORD)dm::off::TALENT_DOOR : (which == 1 ? (DWORD)dm::off::TALENT_LOCK : (DWORD)dm::off::TALENT_JAIL_DOOR);
    return EncF(tal + off, x);
}
float GetTalent(int which) {
    if (!HasAll()) return 0.0f;
    DWORD tal = Rd(g_inst + PC_TALENT);
    if (!Readable(tal, dm::sz::TALENT)) return 0.0f;
    DWORD off = (which == 0) ? (DWORD)dm::off::TALENT_DOOR : (which == 1 ? (DWORD)dm::off::TALENT_LOCK : (DWORD)dm::off::TALENT_JAIL_DOOR);
    return DecF(tal + off);
}

// ---------------------------------------------------------------------------
// 对局内玩家枚举（静态 List<PlayerController>：+0x20 / +0x24 / +0x28）
// List 布局：_items@0x8  _size@0xC；数组：length@0xC  data@0x10
// ---------------------------------------------------------------------------
int PlayerCount() {
    if (!g_pcSlot) return 0;
    DWORD klass = Rd(g_pcSlot);
    DWORD sf = Rd(klass + SF_OFF);
    if (!Readable(sf, dm::sz::SF_LIST)) return 0;
    const DWORD cand[3] = { (DWORD)dm::off::PC_LIST_A, (DWORD)dm::off::PC_LIST_B, (DWORD)dm::off::PC_LIST_C };
    for (int i = 0; i < 3; ++i) {
        DWORD list = Rd(sf + cand[i]);
        if (!Readable(list, dm::sz::LIST)) continue;
        DWORD items = Rd(list + (DWORD)dm::off::LIST_ITEMS);
        int   size = (int)Rd(list + (DWORD)dm::off::LIST_SIZE);
        if (!Readable(items, dm::sz::LIST)) continue;
        if (size <= 0 || size > 64) continue;
        DWORD arrLen = Rd(items + ARR_LEN);
        if (arrLen < (DWORD)size) continue;
        return size;
    }
    return 0;
}

DWORD PlayerAt(int idx) {
    if (!g_pcSlot || idx < 0) return 0;
    DWORD klass = Rd(g_pcSlot);
    DWORD sf = Rd(klass + SF_OFF);
    if (!Readable(sf, dm::sz::SF_LIST)) return 0;
    const DWORD cand[3] = { (DWORD)dm::off::PC_LIST_A, (DWORD)dm::off::PC_LIST_B, (DWORD)dm::off::PC_LIST_C };
    for (int i = 0; i < 3; ++i) {
        DWORD list = Rd(sf + cand[i]);
        if (!Readable(list, dm::sz::LIST)) continue;
        DWORD items = Rd(list + (DWORD)dm::off::LIST_ITEMS);
        int   size = (int)Rd(list + (DWORD)dm::off::LIST_SIZE);
        if (!Readable(items, dm::sz::LIST) || size <= 0 || size > 64) continue;
        if (idx >= size) continue;
        DWORD p = Rd(items + ARR_DATA + idx * 4);
        if (Readable(p, dm::sz::PC)) return p;
    }
    return 0;
}

// 按对象读写（不影响 g_inst）
float LifeOf(DWORD pc)   { if (!Readable(pc, dm::sz::PC) || !g_keys) return 0.0f; DWORD b = Rd(pc + PC_BATTLE); return Readable(b, dm::sz::BATTLE) ? DecF(b + OFF_LIFE) : 0.0f; }
float MaxLifeOf(DWORD pc){ if (!Readable(pc, dm::sz::PC) || !g_keys) return 0.0f; DWORD b = Rd(pc + PC_BATTLE); return Readable(b, dm::sz::BATTLE) ? DecF(b + OFF_MAXLIFE) : 0.0f; }
float SpeedOf(DWORD pc)  { if (!Readable(pc, dm::sz::PC) || !g_keys) return 0.0f; DWORD m = Rd(pc + PC_MOVE);   return Readable(m, dm::sz::MOVE) ? DecF(m + MOV_SPEED) : 0.0f; }

bool SetSpeedOn(DWORD pc, float v) { if (!Readable(pc, dm::sz::PC)) return false; DWORD m = Rd(pc + PC_MOVE);   return Readable(m, dm::sz::MOVE) && EncF(m + MOV_SPEED, v); }
bool SetFogOn(DWORD pc, float v)   { if (!Readable(pc, dm::sz::PC)) return false; DWORD vw = Rd(pc + PC_VIEW);  return Readable(vw, dm::sz::VIEW) && EncF(vw + VIEW_FOG, v); }
bool SetJumpOn(DWORD pc, float v)  { if (!Readable(pc, dm::sz::PC)) return false; DWORD m = Rd(pc + PC_MOVE);   return Readable(m, dm::sz::MOVE) && EncF(m + (DWORD)dm::off::MOV_JUMP_VELOCITY, v); }
bool SetCamOn(DWORD pc, float v)   { if (!Readable(pc, dm::sz::PC)) return false; DWORD vw = Rd(pc + PC_VIEW);  return Readable(vw, dm::sz::VIEW) && EncF(vw + (DWORD)dm::off::VIEW_CAMERA_HEIGHT, v); }

// 取玩家自身是否本地（EncBool 在 0x201）
bool IsLocalOf(DWORD pc) {
    if (!Readable(pc, dm::sz::PC)) return false;
    uint8_t raw = RdB(pc + (DWORD)dm::off::PC_IS_LOCAL);
    uint8_t key = RdB(pc + (DWORD)dm::off::PC_IS_LOCAL + 1);
    return (uint8_t)(raw ^ key) == dm::off::ENCB_TRUE;
}

bool SetFieldOn(DWORD pc, DWORD objSlot, DWORD fieldOff, float v) {
    if (!Readable(pc, dm::sz::PC)) return false;
    DWORD obj = Rd(pc + objSlot);
    if (!Readable(obj, fieldOff + 8)) return false;
    return EncF(obj + fieldOff, v);
}
float GetFieldOn(DWORD pc, DWORD objSlot, DWORD fieldOff) {
    if (!Readable(pc, dm::sz::PC)) return 0.0f;
    DWORD obj = Rd(pc + objSlot);
    if (!Readable(obj, fieldOff + 8)) return 0.0f;
    return DecF(obj + fieldOff);
}
}

namespace ptrmode {

// 写字段：先尝试 EncFloat，失败或读回不符则按明文 float 写
bool WriteFieldAuto(DWORD addr, float v) {
    // 审查 R-05：同一次操作内只允许一种编码。
    // 先保存原始 8 字节；若加密写入后读回不符，恢复原始字节并返回失败，
    // 绝不能改写明文（那会把 EncFloat 字段彻底弄坏）。
    if (!addr) return false;
    BYTE bak[8] = { 0 };
    __try { memcpy(bak, (void*)addr, 8); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }

    if (ptrmode::EncF(addr, v)) {
        float rb = ptrmode::DecF(addr);
        float d = (rb > v ? rb - v : v - rb);
        if (d <= (v > 0 ? v * 0.02f : 0.02f) + 0.001f) return true;
    }
    // 加密路径不成立：回滚到原始字节
    __try { memcpy((void*)addr, bak, 8); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return false;
}

} // namespace ptrmode

namespace ptrmode {
bool WriteU32(DWORD addr, DWORD v) { return Wr32(addr, v); }
bool WriteU8(DWORD addr, unsigned char v) { return WrB(addr, v); }
}


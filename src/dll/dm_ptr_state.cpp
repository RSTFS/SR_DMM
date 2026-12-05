// dm_ptr_state.cpp - 运行期状态的唯一归属地：模块/实例/密钥指针、可覆盖偏移、只读闸门。
// 之前这些全局散在 dm_ptr.cpp 里，任何函数都能直接赋值；现在写入只走本文件的入口。
#include "dm_ptr.h"
#include "dm_ptr_internal.h"
#include "dm_diag.h"

namespace ptrmode {

DWORD   g_base = 0, g_size = 0, g_keys = 0, g_inst = 0, g_pcSlot = 0;
uint8_t g_maxIdx = 0;
// 唯一写闸门：布局不匹配 / 只读诊断时置 1，此后所有写入（EncF / EncBoolField）直接拒绝。
// 放在最底层，任何上层路径（功能写入、自检、扫描、探针）都绕不过去。
volatile long g_ro = 0;

// 可覆盖偏移的默认值来自 dump（dm::off），不在本文件重复写字面量。
DWORD PC_INST     = (DWORD)dm::off::PC_INST;
DWORD PC_MOVE     = (DWORD)dm::off::PC_MOVEMENT;
DWORD PC_VIEW     = (DWORD)dm::off::PC_VIEW;
DWORD PC_BATTLE   = (DWORD)dm::off::PC_BATTLE;
DWORD PC_TALENT   = (DWORD)dm::off::PC_TALENT;
DWORD OFF_LIFE    = (DWORD)dm::off::BAT_LIFE;
DWORD OFF_MAXLIFE = (DWORD)dm::off::BAT_MAX_LIFE;

// 哪些偏移被校准改过：0b000001 = PC_MOVE，依次 PC_VIEW / PC_BATTLE / PC_TALENT / OFF_LIFE / OFF_MAXLIFE
static DWORD g_offMask = 0;

DWORD Inst()    { return g_inst; }
DWORD pc_slot() { return g_pcSlot; }
void  ForceInst(DWORD obj) { g_inst = obj; }
void  set_pc_slot(DWORD slot) { g_pcSlot = slot; }
DWORD ga_class() { extern DWORD g_pcKlass; return g_pcKlass; }
void  set_class(DWORD klass) { extern DWORD g_pcKlass; g_pcKlass = klass; }
DWORD Base()    { return g_base; }
uint8_t MaxIdx(){ return g_maxIdx; }
DWORD KeysPtr() { return g_keys; }


bool Ready()    { return g_inst != 0 && g_keys != 0 && g_maxIdx != 0; }

// 偏移覆盖：唯一写入口，顺手记位图，便于诊断里判断"现在用的是 dump 默认值还是校准值"
// 彻底清空偏移覆盖（回到 dmgen 默认值）
void ClearOffsets() {
    PC_MOVE      = (DWORD)dm::off::PC_MOVEMENT;
    PC_VIEW      = (DWORD)dm::off::PC_VIEW;
    PC_BATTLE    = (DWORD)dm::off::PC_BATTLE;
    PC_TALENT    = (DWORD)dm::off::PC_TALENT;
    OFF_LIFE     = (DWORD)dm::off::BAT_LIFE;
    OFF_MAXLIFE  = (DWORD)dm::off::BAT_MAX_LIFE;
    g_offMask = 0;
    diag::DLOGI("D045e", "偏移覆盖已清空，回到默认值");
}

void SetOffsets(DWORD mv, DWORD vw, DWORD bt, DWORD tl, DWORD life, DWORD maxlf) {
    if (mv)    { PC_MOVE = mv;        g_offMask |= 0x01; }
    if (vw)    { PC_VIEW = vw;        g_offMask |= 0x02; }
    if (bt)    { PC_BATTLE = bt;      g_offMask |= 0x04; }
    if (tl)    { PC_TALENT = tl;      g_offMask |= 0x08; }
    if (life)  { OFF_LIFE = life;     g_offMask |= 0x10; }
    if (maxlf) { OFF_MAXLIFE = maxlf; g_offMask |= 0x20; }
    diag::DLOGI("D045", "偏移覆盖 mask=0x%02X mv=0x%X view=0x%X battle=0x%X talent=0x%X life=0x%X max=0x%X",
                g_offMask, PC_MOVE, PC_VIEW, PC_BATTLE, PC_TALENT, OFF_LIFE, OFF_MAXLIFE);
}

DWORD GetMoveOff()   { return PC_MOVE; }
DWORD GetViewOff()   { return PC_VIEW; }
DWORD GetBattleOff() { return PC_BATTLE; }
DWORD GetTalentOff() { return PC_TALENT; }
DWORD GetLifeOff()   { return OFF_LIFE; }
DWORD GetMaxOff()    { return OFF_MAXLIFE; }

void SetReadOnly(bool on) { InterlockedExchange(&g_ro, on ? 1 : 0); }
bool ReadOnly() { return g_ro != 0; }

// 供诊断导出：被校准覆盖的偏移位图（0 表示全部走 dump 默认值）
DWORD OffsetOverrideMask() { return g_offMask; }
}

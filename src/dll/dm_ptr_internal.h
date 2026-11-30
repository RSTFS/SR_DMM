// dm_ptr_internal.h - dm_ptr_* 这一簇内部共享的声明，不对外。
// 对外 API 仍然只在 dm_ptr.h 里；这里只放跨编译单元需要的状态与底层原语。
#pragma once
#include <windows.h>
#include <stdint.h>
#include "../core/dm_enc.h"

namespace ptrmode {

// ---- 运行期状态：唯一定义在 dm_ptr_state.cpp，其余文件只读 ----
extern DWORD   g_base, g_size, g_keys, g_inst, g_pcSlot;
extern uint8_t g_maxIdx;
extern volatile long g_ro;

// ---- 可被自动校准覆盖的偏移：唯一写入口 SetOffsets() ----
extern DWORD PC_INST, PC_MOVE, PC_VIEW, PC_BATTLE, PC_TALENT, OFF_LIFE, OFF_MAXLIFE;

// ---- il2cpp 布局别名：统一取自 dm::off，禁止再写字面量 ----
constexpr DWORD ARR_LEN   = (DWORD)dm::off::ARRAY_LENGTH;
constexpr DWORD ARR_DATA  = (DWORD)dm::off::ARRAY_DATA;
constexpr DWORD MOV_SPEED = (DWORD)dm::off::MOV_SPEED;
constexpr DWORD VIEW_FOG  = (DWORD)dm::off::VIEW_FOG_DISTANCE;

// ---- 内存原语（dm_mem.cpp）----
bool    InRange(DWORD a, DWORD n);
bool    Readable(DWORD a, DWORD n);
bool    CanRead(DWORD a, DWORD n);
bool    Writable(DWORD a, DWORD n);
bool    Wr32(DWORD a, DWORD v);
bool    WrB(DWORD a, uint8_t v);
DWORD   Rd(DWORD a);
uint8_t RdB(DWORD a);
bool    ClassNameIs(DWORD klass, const char* want);

// ---- EncFloat / EncBool 编解码（dm_mem.cpp）----
float DecF(DWORD a);
bool  EncF(DWORD a, float v);

// ---- 实例三件套（dm_field.cpp）----
bool  Props(DWORD& mv, DWORD& vw, DWORD& bt);

// ---- 类槽位发现（dm_discover.cpp）----
bool  FindSlotByName(const char* want, DWORD* outSlot);
bool  TryKnownRva(const char* want, const DWORD* rvas, int n, DWORD* outSlot);
}

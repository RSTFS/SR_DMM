#pragma once
#include <windows.h>
#include <stdint.h>

namespace ptrmode {
bool InitModule();
bool InitKeys();
bool FindPcSlot();
bool InitInst();
bool Ready();

float Life();
float MaxLife();
float Speed();
float SpeedResult();
float Fog();
bool  SetSpeed(float v);
bool  SetFog(float v);
bool  SetLife(float v);

DWORD Inst();
DWORD pc_slot();
void  set_pc_slot(DWORD slot);
bool  FindSlotByValue(DWORD value, DWORD* outSlot);   // 在可写数据段按值扫类槽位   // 当前 PlayerController 类槽位（0 = 未找到）
void  ForceInst(DWORD obj);
DWORD ga_class();
void  set_class(DWORD klass);   // 外部绑定实例（0 = 清空）
DWORD Base();
// 只读闸门：置位后 SetFieldOn / SetSpeed* / EncBoolField 等所有写入一律返回 false
void  SetReadOnly(bool on);
bool  ReadOnly();
uint8_t MaxIdx();
DWORD KeysPtr();
bool  SetCameraHeight(float v);
bool  SetHidingDist(float v);
bool  SetSpeedUp(float v);
bool  SetRotation(float v);
bool  SetJumpVelocity(float v);
bool  SetJumpInterval(float v);
bool  SetMaxLife(float v);
bool  SetTalent(int which, float v);
float GetMaxLife2();
float CameraHeight();
float HidingDist();
float GetSpeedUp();
float GetRotation();
float GetJumpVel();
float GetJumpIntv();
float GetTalent(int which);
int   PlayerCount();
DWORD PlayerAt(int idx);
float LifeOf(DWORD pc);
float MaxLifeOf(DWORD pc);
float SpeedOf(DWORD pc);
bool  SetSpeedOn(DWORD pc, float v);
bool  SetFogOn(DWORD pc, float v);
bool  SetJumpOn(DWORD pc, float v);
bool  SetCamOn(DWORD pc, float v);
bool  IsLocalOf(DWORD pc);
DWORD ReadPtr(DWORD addr);
DWORD ReadU32(DWORD addr);   // 原始 4 字节（不做解密）
unsigned char ReadU8(DWORD addr);
float DecField(DWORD addr);
float ReadPlainF(DWORD addr);          // plain float (4-byte stride)
bool  WritePlainF(DWORD addr, float v);
bool  WriteFieldAuto(DWORD addr, float v);
bool  WriteU32(DWORD addr, DWORD v);
bool  WriteU8(DWORD addr, unsigned char v);   // 自动判明/密写入
bool  DecBoolField(DWORD addr);
bool  EncBoolField(DWORD addr, bool v);
int   ScanByKeyword(const char* kw, DWORD* out, int cap);
void  ClearOffsets();
void  SetOffsets(DWORD mv, DWORD vw, DWORD bt, DWORD tl, DWORD life, DWORD maxlf);
// 哪些偏移被自动校准覆盖过（位 0..5 依次 PC_MOVE/PC_VIEW/PC_BATTLE/PC_TALENT/OFF_LIFE/OFF_MAXLIFE）
DWORD OffsetOverrideMask();
DWORD GetMoveOff();  DWORD GetViewOff();  DWORD GetBattleOff();
DWORD GetTalentOff(); DWORD GetLifeOff(); DWORD GetMaxOff();
bool  DumpClassFields(const char* className, const char* outPath);
bool  DumpInstanceChain(const char* outPath);
bool  DumpHeapInstances(const char* outPath);
bool  ProbeSubObjects(const char* outPath);
int   ScanForInstances(DWORD* out, int cap);
bool  SetFieldOn(DWORD pc, DWORD objSlot, DWORD fieldOff, float v);
float GetFieldOn(DWORD pc, DWORD objSlot, DWORD fieldOff);
}
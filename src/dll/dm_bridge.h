#pragma once
#include <windows.h>
#include "../shared/dm_shared.h"

// ---------------------------------------------------------------------------
// 共享内存桥：GUI ↔ DLL 的唯一通道。
// 原先这些都在 dm_cheat.cpp 里，任何新模块要用日志/状态都得 include 主流程文件；
// 现在独立成一层，导出、探针、钩子只依赖本头。
// ---------------------------------------------------------------------------

extern DmmShared*    g_shm;        // 映射失败时为 nullptr，所有使用者必须判空
extern volatile long g_readOnly;   // 1 = 布局/版本不匹配，只做只读诊断

bool  BridgeInit();
void  BridgeLog(const char* fmt, ...);
DmmCmd BridgePoll();               // 电平触发：每次都回读 GUI 当前状态
void  BridgePublish(float life, float maxLife, float speed, float fog,
                    float baseSpeed, float baseFog);
void  SetStage(int stage, const char* note);
const char* OutDir();              // GUI 指定目录，缺省为自身目录
const char* ExeDir();

// 脉冲命令：原子取走，避免两个线程执行同一个动作
inline long TakeFlag(volatile long* p) { return InterlockedExchange(p, 0); }

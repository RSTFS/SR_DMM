#pragma once
#include <windows.h>
#include "../shared/dm_shared.h"

// ---------------------------------------------------------------------------
// 共享内存桥：GUI ↔ DLL 的唯一通道。
// 原先这些都在 dm_entry.cpp 里，任何新模块要用日志/状态都得 include 主流程文件；
// 现在独立成一层，导出、探针、钩子只依赖本头。
// ---------------------------------------------------------------------------

extern DmmShared*    g_shm;        // 映射失败时为 nullptr，所有使用者必须判空
extern volatile long g_readOnly;
extern volatile long g_stopping;   // 1 = 退出中，钩子与写入立即返回   // 1 = 布局/版本不匹配，只做只读诊断

// 跨文件的运行期开关（原先散在 dm_entry.cpp，多模块都要读写，统一收到本层）
extern volatile long g_paused;     // 1 = 暂停功能写入（自检/校准期间）
extern volatile long g_mtEnabled;  // 主线程调度开关（设置页可关）
extern volatile long g_mtAlive;
extern volatile long g_mtTicks;    // 主线程钩子调用计数（心跳）    // 主线程调度是否已就绪

// 自检/校准期间暂停写入用。手工置位时任何提前 return 都会把暂停永久留下，
// 导致之后所有功能"静默失效"——所以一律用 RAII。
struct PauseGuard {
    PauseGuard()  { InterlockedExchange(&g_paused, 1); }
    ~PauseGuard() { InterlockedExchange(&g_paused, 0); }
};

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

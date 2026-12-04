#pragma once
#include <windows.h>
#include "../shared/dm_shared.h"

// ---------------------------------------------------------------------------
// 导出与探测：BRMS 映像 / il2cpp 元数据 / 字段表 / 运行时对象
// 全部是"一次性取证"动作，由 GUI 调试页按钮（actionId 2006/2007/2008）触发，
// 不在主循环里跑。恢复自 git HEAD 版 dm_probe，适配当前架构。
// ---------------------------------------------------------------------------
void DumpBrms();               // BRMS.dll 各节落盘 brms_dump_<pid>.bin
void DumpIl2cppMetadata();     // 扫描 0xFAB11BAF 魔数，落盘 il2cpp_meta_<pid>.dat
void DoDumpFields();           // PlayerController / LocalPlayer 字段表 + 子对象探测

// 只在 DM_DIAG 下实现（dm_probe.cpp）；这里始终声明，避免调用方被 #if 缠绕
void ProbeRuntimeObjects(DWORD pc);   // m_Body / m_SpeedForAnimator / m_PlayerForceMove
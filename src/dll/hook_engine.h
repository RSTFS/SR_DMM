#pragma once
// hook_engine.h —— hook 后端抽象层
// 目标：把"用哪个 hook 库"从业务代码里隔离出来，切换只改一个编译开关。
//   后端1 MinHook        （默认，已 vendor，无需外部依赖）
//   后端2 SafetyHook     （C++23；需要 Zydis 4.1，未 vendor 时自动禁用）
//   后端3 自研内联 detour（dm_patch::InstallDetourRaw，零依赖）
#include <windows.h>

#ifndef DMM_HOOK_BACKEND
#define DMM_HOOK_BACKEND 1   // 1=MinHook 2=SafetyHook 3=Raw
// 审查 R-03：后端 3（自研 RawDetour）成功后不恢复线程、也不做相对跳转重定位，
// 启用会让游戏其它线程永久挂起。在接入成熟反汇编实现前禁用。
#if DMM_HOOK_BACKEND == 3
#error "DMM_HOOK_BACKEND 3 (RawDetour) is disabled: thread resume + relocation not implemented"
#endif

#endif

namespace hookeng {
// 安装 detour：返回 trampoline（可跳回原函数）
bool Install(unsigned long rva, void* hookFn, void** tramp);
// 卸载指定 rva
bool Remove(unsigned long rva);
// 卸载全部
void RemoveAll();
// 当前后端名
const char* BackendName();
}

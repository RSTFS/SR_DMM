#pragma once
#include <windows.h>

// ---------------------------------------------------------------------------
// 网络钩子层：IAT 级 ws2_32 拦截 + BRMS 动态解析观测
// 从 dm_cheat.cpp 抽出。只对外暴露"安装/探测"与两个运行期开关，
// 内部钩子函数、原始函数指针、统计计数一律留在本文件。
// ---------------------------------------------------------------------------

int  PatchIatOf(HMODULE mod, const char* dll, const char* fn, void* hook, void** orig);

void InstallNetHooks();          // 扫全部模块，替换 ws2_32/wsock32 的收发函数
void InstallBrmsResolveHooks();  // 钩 BRMS 自己的 LoadLibraryA/W + GetProcAddress
void ProbeBrmsImports();         // 只读导出 BRMS 运行时导入表 -> brms_imports.txt

// 运行期开关（GUI 设置页写入，钩子里读取）
extern volatile long g_netLog;      // 1 = 记录收发
extern volatile long g_blockReport; // 1 = 丢弃 BRMS 出站包

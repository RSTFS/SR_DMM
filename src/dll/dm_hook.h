#pragma once
#include <windows.h>

// ---------------------------------------------------------------------------
// 网络钩子层：IAT 级 ws2_32 拦截 + BRMS 动态解析观测
// 从 dm_entry.cpp 抽出。只对外暴露"安装/探测"与两个运行期开关，
// 内部钩子函数、原始函数指针、统计计数一律留在本文件。
// ---------------------------------------------------------------------------

int  PatchIatOf(HMODULE mod, const char* dll, const char* fn, void* hook, void** orig);

void RestoreIatHooks();         // shutdown: write original pointers back

// 运行期开关（GUI 设置页写入，钩子里读取）
extern volatile long g_netLog;
// 网络统计（只读）：上行/下行包数与字节数
void NetStats(unsigned* op, unsigned long long* ob, unsigned* ip, unsigned long long* ib);      // 1 = 记录收发
extern volatile long g_blockReport; // 1 = 丢弃 BRMS 出站包

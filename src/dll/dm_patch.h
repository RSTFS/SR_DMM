#pragma once
#include <windows.h>
namespace patch {
// 在 RVA 处写入字节（自动 VirtualProtect + 备份），失败返回 false
bool WriteRva(DWORD rva, const void* bytes, int len);
// ASLR 滑移量（实际基址 - 首选基址），0 表示未加载
unsigned long ModuleSlide();
// 仅诊断用：RVA -> 当前进程内地址
void* RvaToPtrDbg(unsigned long rva);
// 还原某 RVA 的原始字节
bool RestoreRva(DWORD rva);
// 还原全部
void RestoreAll();
// 安装 detour：覆盖 rva 处 copyLen 个字节，跳到 hookFn；tramp 返回可跳回原函数的码址
// 把函数改成"返回 true"（mov al,1; ret）
bool ForceTrue(DWORD rva);
// 把函数改成直接返回（ret）
bool ForceReturn(DWORD rva);
bool InstallDetour(DWORD rva, void* hookFn, int copyLen, void** tramp);
// 自实现内联 detour（不依赖 MinHook）
bool InstallDetourRaw(DWORD rva, void* hookFn, void** tramp);
// 对外的保护修改（多策略：VP / WRITECOPY / NtProtect）
bool ProtectMemEx(void* addr, size_t size, DWORD newProt, DWORD* oldProt);
}

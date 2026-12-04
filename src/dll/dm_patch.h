#pragma once
#include <windows.h>
namespace patch {
// 在 RVA 处写入字节（自动 VirtualProtect + 备份），失败返回 false
bool WriteRva(DWORD rva, const void* bytes, int len);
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
}

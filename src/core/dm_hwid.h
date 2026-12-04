#pragma once
#include <windows.h>
namespace hwid {
// 复合设备指纹：MachineGuid + SMBIOS UUID + 磁盘0序列号 + C 盘卷序列号
// 输出 16 位大写十六进制（SHA-256 前 8 字节）
void MachineId(char* out, int cap);
}

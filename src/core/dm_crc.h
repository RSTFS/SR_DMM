#pragma once
// dm_crc.h - 代码段完整性校验（.text CRC32）
#include <windows.h>

namespace crc {
// 计算给定 PE 文件的 .text 段 CRC32；失败返回 0
DWORD TextCrc32(const char* path);
// 读 exe 尾部嵌入的 CRC；0xFFFFFFFF = 未嵌入
DWORD EmbeddedCrc(const char* path);
// 校验文件：尾部 Ed25519 签名 + .text CRC 均通过才返回 true
bool  VerifySigned(const char* path);
// 读取外部校验文件（内容为 16 进制 CRC），失败返回 0
DWORD ReadCrcFile(const char* path);
}

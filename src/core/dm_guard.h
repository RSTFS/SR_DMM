#pragma once
// dm_guard.h - 反调试与运行期自校验
#include <windows.h>

namespace guard {
// 是否检测到调试器（多种手段，任一命中即真）
bool DebuggerPresent();
// 记录当前模块 .text 的内存哈希作为基线
void SnapText();
// 与基线比对；true = 被修改
bool TextChanged();
// 组合检查：发现调试器或代码被改 → 返回 false
bool Healthy();
// dev.flag 必须是对 "DEV" 的 Ed25519 签名（base64），否则不算开发模式
bool DevTokenValid(const char* path);
}

#pragma once
#include <windows.h>

// 宽字符串 → UTF-8（日志与界面共用一份实现，之前 GUI / dm_diag 各抄了一份）
// 内部 4 槽轮转：同一次格式化里连续取 4 次以内安全，超过会覆盖前面的结果。
namespace dm { namespace text {

inline const char* Utf8Of(const wchar_t* w) {
    static char buf[4][MAX_PATH * 2];
    static int idx = 0;
    char* out = buf[idx = (idx + 1) & 3];
    out[0] = 0;
    if (w) WideCharToMultiByte(CP_UTF8, 0, w, -1, out, MAX_PATH * 2 - 1, nullptr, nullptr);
    return out;
}

}} // namespace dm::text

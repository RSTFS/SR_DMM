#pragma once
// dm_str.h - 编译期字符串加密：字面量在二进制里不以明文出现，用时再解出来。
// 用法：enc("SR_DMM")  返回临时对象，隐式转 const char*
// 限制：仅 ASCII；宽字符串用 encw()。
#include <stdint.h>
#include <string.h>
#include <wchar.h>

namespace dm {

template <int N>
struct EncStr {
    char buf[N];
    explicit EncStr(const char (&s)[N]) {
        for (int i = 0; i < N; ++i) buf[i] = (char)(s[i] ^ (char)(0x5A + i * 7));
    }
    const char* get() {
        for (int i = 0; i < N; ++i) buf[i] = (char)(buf[i] ^ (char)(0x5A + i * 7));
        return buf;
    }
    operator const char*() { return get(); }
};

template <int N>
struct EncWStr {
    wchar_t buf[N];
    explicit EncWStr(const wchar_t (&s)[N]) {
        for (int i = 0; i < N; ++i) buf[i] = (wchar_t)(s[i] ^ (wchar_t)(0x2D + i * 11));
    }
    const wchar_t* get() {
        for (int i = 0; i < N; ++i) buf[i] = (wchar_t)(buf[i] ^ (wchar_t)(0x2D + i * 11));
        return buf;
    }
    operator const wchar_t*() { return get(); }
};

} // namespace dm

#define enc(s)  (::dm::EncStr<sizeof(s)>(s))
#define encw(s) (::dm::EncWStr<(sizeof(s) / sizeof(wchar_t))>(s))

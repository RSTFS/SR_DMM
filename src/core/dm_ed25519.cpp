// dm_ed25519.cpp - Ed25519 验签（静态链接 vendored orlp/ed25519）
#include "dm_ed25519.h"
#include "dm_diag.h"
#include <stddef.h>

extern "C" {
// 注意：第三个参数必须是 size_t（x86 下 4 字节）。用 unsigned long long 会栈错位并崩溃。
int ed25519_verify(const unsigned char* signature, const unsigned char* message,
                   size_t message_len, const unsigned char* public_key);
}

bool ed25519_verify(const uint8_t* pk, const uint8_t* sig, const uint8_t* msg, int msgLen) {
    if (!pk || !sig || msgLen < 0) return false;
    return ::ed25519_verify(sig, msg, (size_t)msgLen, pk) != 0;
}

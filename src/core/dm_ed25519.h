#pragma once
// dm_ed25519.h - Ed25519 验签接口
// 客户端只需要这一个函数：pk/sig 各 32/64 字节，msg 为载荷字节。
// 实现放在 dm_ed25519.cpp（内置公开实现或自写），未实现时返回 false。
#include <stdint.h>

bool ed25519_verify(const uint8_t* pk, const uint8_t* sig, const uint8_t* msg, int msgLen);

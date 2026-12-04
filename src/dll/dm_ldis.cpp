// dm_ldis.cpp - 精简 x86 指令长度解码（用于安全 detour 复制完整指令）
#include <windows.h>

static const unsigned char g_1[256] = {
 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2, 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,
 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2, 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,
 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2, 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,
 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,
 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1
};

int LdLength32(const unsigned char* c, int max) {
    int d = 0, len = 0;
    bool pf = false, rex = false;
    // 前缀
    for (;;) {
        if (len >= max) return -1;
        unsigned char b = c[len];
        if (b == 0x66 || b == 0x67 || b == 0xF0 || b == 0xF2 || b == 0xF3 || b == 0x2E ||
            b == 0x36 || b == 0x3E || b == 0x26 || b == 0x64 || b == 0x65) { ++len; continue; }
        break;
    }
    unsigned char op = c[len++];
    // 双字节 opcode
    if (op == 0x0F) {
        if (len >= max) return -1;
        unsigned char op2 = c[len++];
        if (op2 >= 0x80 && op2 <= 0x8F) d += 4;       // Jcc rel32
        else if (op2 == 0xB6 || op2 == 0xB7 || op2 == 0xBE || op2 == 0xBF) { /* modrm */ }
        else if (op2 >= 0x10 && op2 <= 0x1F) { }
        else if (op2 >= 0x90 && op2 <= 0x9F) { d += (op2 == 0x9E || op2 == 0x9F) ? 0 : 0; }
    }
    // ModRM
    switch (op) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x08: case 0x09: case 0x0A: case 0x0B:
    case 0x10: case 0x11: case 0x12: case 0x13: case 0x18: case 0x19: case 0x1A: case 0x1B:
    case 0x20: case 0x21: case 0x22: case 0x23: case 0x28: case 0x29: case 0x2A: case 0x2B:
    case 0x30: case 0x31: case 0x32: case 0x33: case 0x38: case 0x39: case 0x3A: case 0x3B:
    case 0x84: case 0x85: case 0x86: case 0x87: case 0x88: case 0x89: case 0x8A: case 0x8B:
    case 0x8C: case 0x8D: case 0x8E: case 0x8F: case 0xD0: case 0xD1: case 0xD2: case 0xD3:
        pf = true; break;
    case 0xC6: pf = true; d += 1; break;
    case 0xC7: pf = true; d += 4; break;
    case 0x80: case 0x82: case 0x83: pf = true; d += 1; break;
    case 0x81: pf = true; d += 4; break;
    case 0x68: d += 4; break;
    case 0x6A: d += 1; break;
    case 0xE8: case 0xE9: d += 4; break;
    case 0xEB: d += 1; break;
    case 0xA0: case 0xA2: d += 4; break;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF: d += 4; break;
    case 0xC2: d += 2; break;
    default: if (op >= 0x40 && op <= 0x5F) { /* inc/dec/push/pop reg */ } break;
    }
    if (pf) {
        if (len >= max) return -1;
        unsigned char m = c[len++];
        int mod = m >> 6, rm = m & 7;
        if (mod != 3) {
            if (rm == 4) { if (len >= max) return -1; unsigned char sib = c[len++]; if (mod == 0 && (sib & 7) == 5) d += 4; }
            else if (mod == 0 && rm == 5) d += 4;
            if (mod == 1) d += 1;
            if (mod == 2) d += 4;
        }
    }
    len += d;
    return (len <= max) ? len : -1;
}

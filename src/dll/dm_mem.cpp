// dm_mem.cpp - 内存原语与 EncFloat / EncBool 编解码：所有读写都从这里过闸。
#include "dm_ptr.h"
#include "dm_ptr_internal.h"
#include <string.h>

namespace ptrmode {

bool InRange(DWORD a, DWORD n) { return a >= g_base && (a + n) >= a && (a + n) <= g_base + g_size; }

// Il2CppClass / Inst / 子对象都分配在 il2cpp 堆上，不在模块范围内，
// 所以只能用"页可读"判断，不能用模块区间判断。
bool Readable(DWORD a, DWORD n) {
    if (!a || !n) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((LPCVOID)a, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    DWORD end = (DWORD)mbi.BaseAddress + mbi.RegionSize;
    return (a + n) <= end;
}
bool CanRead(DWORD a, DWORD n) { return Readable(a, n); }

// 可读 ≠ 可写：PAGE_READONLY 能读但一写就 AV。过去 EncF 只判 CanRead 就裸写，
// 一旦游戏把属性页改成只读（换局/GC 重排），写入会直接在游戏进程里抛访问违例。
bool Writable(DWORD a, DWORD n) {
    if (!a || !n) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((LPCVOID)a, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    const DWORD kWrite = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (!(mbi.Protect & kWrite)) return false;
    DWORD end = (DWORD)mbi.BaseAddress + mbi.RegionSize;
    return (a + n) <= end;
}

// 所有写内存的唯一出口：先判可写，再 SEH 兜住 VirtualQuery 与写入之间的竞态
bool Wr32(DWORD a, DWORD v) {
    if (!Writable(a, 4)) return false;
    __try { *(DWORD*)a = v; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool WrB(DWORD a, uint8_t v) {
    if (!Writable(a, 1)) return false;
    __try { *(uint8_t*)a = v; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

DWORD Rd(DWORD a) {
    if (!CanRead(a, 4)) return 0;
    // VirtualQuery 与解引用之间可能被 il2cpp GC 释放，必须 SEH 兜底
    __try { return *(DWORD*)a; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
uint8_t RdB(DWORD a) {
    if (!CanRead(a, 1)) return 0;
    __try { return *(uint8_t*)a; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

bool ClassNameIs(DWORD klass, const char* want) {
    if (!Readable(klass, dm::sz::CLASS_MINI)) return false;
    DWORD namePtr = Rd(klass + (DWORD)dm::off::CLASS_NAME);
    if (!namePtr) return false;
    __try {
        const char* nm = (const char*)namePtr;
        for (int i = 0; i < 64; ++i) {
            if (!want[i]) return nm[i] == 0;
            if (nm[i] != want[i]) return false;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return false;
}

// 读指针：先判可读再解引用，失败返回 0（调用方据此判空）
DWORD ReadPtr(DWORD a) { return Readable(a, 4) ? Rd(a) : 0; }

float DecF(DWORD a) {
    DWORD raw = Rd(a);
    uint8_t idx = RdB(a + 4);
    if (!raw && !idx) return 0.0f;
    if (idx >= g_maxIdx) return 0.0f;
    DWORD key = Rd(g_keys + idx * 4);
    DWORD bits = raw ^ key;
    float f = 0.0f; memcpy(&f, &bits, 4); return f;
}
bool EncF(DWORD a, float v) {
    if (g_ro) return false;                    // 只读闸门：一处拦住全部浮点写入
    if (!CanRead(a, 8) || !g_maxIdx) return false;
    // 用"当前 idx"对应的密钥重新编码 raw，只做一次 4 字节写入：
    // 这样 (raw, idx) 永远自洽，游戏线程不会读到中间态。
    // idx 越界说明偏移解析错了：以前回落到 0 号密钥写，但 idx 字节不动，
    // 结果写进去的是引擎读不出来的值（DecF 会因 idx 越界直接返回 0）。
    // 现在直接拒绝写，宁可这次不生效，也不留下一个解不开的值。
    uint8_t idx = RdB(a + 4);
    if (idx >= g_maxIdx) return false;
    DWORD key = Rd(g_keys + idx * 4);
    DWORD bits = 0; memcpy(&bits, &v, 4);
    DWORD raw = bits ^ key;
    return Wr32(a, raw);       // 原子写（32 位对齐）+ 可写判定 + SEH
}

float DecField(DWORD a) { return Readable(a, 8) ? DecF(a) : 0.0f; }

bool DecBoolField(DWORD a) {
    if (!Readable(a, 2)) return false;
    uint8_t raw = RdB(a), key = RdB(a + 1);
    return (uint8_t)(raw ^ key) == dm::off::ENCB_TRUE;
}
bool EncBoolField(DWORD a, bool v) {
    if (g_ro) return false;                    // 同一道只读闸门
    if (!Readable(a, 2) || !Writable(a, 2)) return false;
    uint8_t key = 0;
    __try { key = ((const uint8_t*)a)[1]; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (key == 0) { key = dm::off::ENCB_DEFAULT_KEY; if (!WrB(a + 1, key)) return false; }
    return WrB(a, (uint8_t)((v ? dm::off::ENCB_TRUE : 0x00) ^ key));
}
}

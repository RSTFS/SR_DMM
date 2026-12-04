// dm_crc.cpp - .text 段 CRC32 计算
#include "dm_crc.h"
#include "dm_ed25519.h"
#include <stdio.h>
#include <string.h>

namespace crc {

static DWORD Crc32(const BYTE* p, DWORD n) {
    static DWORD tbl[256];
    static bool init = false;
    if (!init) {
        init = true;
        for (DWORD i = 0; i < 256; ++i) {
            DWORD c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            tbl[i] = c;
        }
    }
    DWORD c = 0xFFFFFFFFu;
    for (DWORD i = 0; i < n; ++i) c = tbl[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

DWORD TextCrc32(const char* path) {
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD size = GetFileSize(h, nullptr);
    if (size < 0x400 || size > 0x4000000) { CloseHandle(h); return 0; }
    BYTE* buf = (BYTE*)VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE);
    if (!buf) { CloseHandle(h); return 0; }
    DWORD got = 0;
    BOOL rd = ReadFile(h, buf, size, &got, nullptr);
    CloseHandle(h);
    if (!rd || got != size) { VirtualFree(buf, 0, MEM_RELEASE); return 0; }

    DWORD result = 0;
    __try {
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)buf;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) __leave;
        IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(buf + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) __leave;
        IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        // 覆盖 .text + .rdata（.rdata 里放着公钥字符串，不能被单独改掉）
        DWORD crc = 0xFFFFFFFFu;
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            char name[9] = { 0 };
            memcpy(name, sec[i].Name, 8);
            if (strcmp(name, ".text") != 0 && strcmp(name, ".rdata") != 0) continue;
            DWORD off = sec[i].PointerToRawData, len = sec[i].SizeOfRawData;
            if (off + len > size || len == 0) continue;
            // 逐字节延续计算（与 make_crc.py 保持一致）
            static DWORD tbl[256]; static bool init = false;
            if (!init) { init = true;
                for (DWORD k = 0; k < 256; ++k) { DWORD c = k;
                    for (int b = 0; b < 8; ++b) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                    tbl[k] = c; } }
            for (DWORD k = 0; k < len; ++k) crc = tbl[(crc ^ buf[off + k]) & 0xFF] ^ (crc >> 8);
        }
        result = crc ^ 0xFFFFFFFFu;
    } __except (EXCEPTION_EXECUTE_HANDLER) { result = 0; }
    VirtualFree(buf, 0, MEM_RELEASE);
    return result;
}

// 读自身尾部嵌入的校验值：末 8 字节 = "SRDM" + CRC32
// 没有该标记时返回 0xFFFFFFFF（表示“未嵌入”）
DWORD EmbeddedCrc(const char* path) {
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0xFFFFFFFFu;
    LARGE_INTEGER sz = { 0 };
    GetFileSizeEx(h, &sz);
    if (sz.QuadPart < 8) { CloseHandle(h); return 0xFFFFFFFFu; }
    LARGE_INTEGER pos = { 0 }; pos.QuadPart = sz.QuadPart - 8;
    SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
    BYTE tail[8] = { 0 }; DWORD got = 0;
    BOOL ok = ReadFile(h, tail, 8, &got, nullptr);
    CloseHandle(h);
    if (!ok || got != 8) return 0xFFFFFFFFu;
    if (memcmp(tail, "SRDM", 4) != 0) return 0xFFFFFFFFu;
    DWORD v = 0; memcpy(&v, tail + 4, 4);
    return v;
}

DWORD ReadCrcFile(const char* path) {
    FILE* f = nullptr;
    if (fopen_s(&f, path, "r") != 0 || !f) return 0;
    char line[64] = { 0 };
    DWORD v = 0;
    if (fgets(line, sizeof(line), f)) v = (DWORD)strtoul(line, nullptr, 16);
    fclose(f);
    return v;
}

// 固定公钥（与许可证一致），拆段存放
static const char kB64a[] = "gAI1j0S6h934YEruCw8D";
static const char kB64b[] = "Fq5nq7GuGRVo9uD7AJlIZmY=";

static int B64(const char* in, uint8_t* out, int cap) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int n = 0; unsigned buf = 0; int bits = 0;
    for (const char* p = in; *p && n < cap; ++p) {
        const char* q = strchr(tbl, *p);
        if (!q) { if (*p == '=') break; continue; }
        buf = (buf << 6) | (unsigned)(q - tbl); bits += 6;
        if (bits >= 8) { bits -= 8; out[n++] = (uint8_t)((buf >> bits) & 0xFF); }
    }
    return n;
}

// 尾部结构："SRDM" + crc32(4) + Ed25519 sig(64)，签名覆盖 crc 的 4 字节
bool VerifySigned(const char* path) {
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz = { 0 };
    GetFileSizeEx(h, &sz);
    const DWORD tailLen = 72;
    if (sz.QuadPart < tailLen) { CloseHandle(h); return false; }
    LARGE_INTEGER pos = { 0 }; pos.QuadPart = sz.QuadPart - tailLen;
    SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
    BYTE tail[72] = { 0 }; DWORD got = 0;
    BOOL ok = ReadFile(h, tail, tailLen, &got, nullptr);
    CloseHandle(h);
    if (!ok || got != tailLen) return false;
    if (memcmp(tail, "SRDM", 4) != 0) return false;

    uint8_t pk[32] = { 0 };
    char pinned[64];
    _snprintf_s(pinned, sizeof(pinned), _TRUNCATE, "%s%s", kB64a, kB64b);
    if (B64(pinned, pk, 32) != 32) return false;
    if (!ed25519_verify(pk, tail + 8, tail + 4, 4)) return false;   // 签名覆盖 4 字节 crc

    DWORD expect = 0; memcpy(&expect, tail + 4, 4);
    return TextCrc32(path) == expect;
}

} // namespace crc

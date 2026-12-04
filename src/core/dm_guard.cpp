// dm_guard.cpp - 反调试 + 运行期 .text 自校验
#include "dm_guard.h"
#include "dm_ed25519.h"
#include <stdio.h>
#include <intrin.h>

namespace guard {

static DWORD g_baseHash = 0;
static BYTE* g_textBase = nullptr;
static DWORD g_textLen = 0;

static DWORD HashRange(const BYTE* p, DWORD n) {
    DWORD c = 0xFFFFFFFFu;
    for (DWORD i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
    }
    return c ^ 0xFFFFFFFFu;
}

static void LocateText(HMODULE mod) {
    if (!mod) return;
    BYTE* base = (BYTE*)mod;
    __try {
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
        IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return;
        IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            char name[9] = { 0 };
            memcpy(name, sec[i].Name, 8);
            if (strcmp(name, ".text") == 0) {
                g_textBase = base + sec[i].VirtualAddress;
                g_textLen = sec[i].Misc.VirtualSize;
                if (g_textLen > sec[i].SizeOfRawData) g_textLen = sec[i].SizeOfRawData;
                return;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { g_textBase = nullptr; g_textLen = 0; }
}

void SnapText() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&SnapText, &self);
    LocateText(self);
    if (g_textBase && g_textLen) g_baseHash = HashRange(g_textBase, g_textLen);
}

bool TextChanged() {
    if (!g_textBase || !g_textLen || !g_baseHash) return false;
    return HashRange(g_textBase, g_textLen) != g_baseHash;
}

bool DebuggerPresent() {
    if (IsDebuggerPresent()) return true;

    BOOL remote = FALSE;
    if (CheckRemoteDebuggerPresent(GetCurrentProcess(), &remote) && remote) return true;

    // PEB->BeingDebugged / NtGlobalFlag
    __try {
        BYTE* peb = (BYTE*)__readfsdword(0x30);
        if (peb) {
            if (peb[2] != 0) return true;                       // BeingDebugged
            DWORD flags = *(DWORD*)(peb + 0x68);                 // NtGlobalFlag
            if (flags & 0x70) return true;                       // heap debug flags
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}

    // ProcessDebugPort / ProcessDebugFlags
    typedef LONG (NTAPI* FnQuery)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    if (nt) {
        FnQuery q = (FnQuery)GetProcAddress(nt, "NtQueryInformationProcess");
        if (q) {
            DWORD_PTR port = 0; ULONG ret = 0;
            if (q(GetCurrentProcess(), 7 /*ProcessDebugPort*/, &port, sizeof(port), &ret) == 0 && port) return true;
            ULONG flags = 0;
            if (q(GetCurrentProcess(), 31 /*ProcessDebugFlags*/, &flags, sizeof(flags), &ret) == 0 && flags == 0) return true;
        }
    }
    return false;
}

bool Healthy() {
    if (TextChanged()) return false;
    return !DebuggerPresent();
}

// ---- 开发令牌：对 "DEV" 的 Ed25519 签名 ----
static const char kA[] = "gAI1j0S6h934YEruCw8D";
static const char kB[] = "Fq5nq7GuGRVo9uD7AJlIZmY=";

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

bool DevTokenValid(const char* path) {
    FILE* f = nullptr;
    if (fopen_s(&f, path, "r") != 0 || !f) return false;
    char line[256] = { 0 };
    bool ok = false;
    if (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        uint8_t pk[32] = { 0 }, sig[64] = { 0 };
        char pinned[64];
        _snprintf_s(pinned, sizeof(pinned), _TRUNCATE, "%s%s", kA, kB);
        int pkn = B64(pinned, pk, 32), sgn = B64(line, sig, 64);
        if (pkn == 32 && sgn == 64 && ed25519_verify(pk, sig, (const uint8_t*)"DEV", 3)) ok = true;
    }
    fclose(f);
    return ok;
}

} // namespace guard

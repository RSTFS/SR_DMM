// dm_diag.cpp - 诊断日志实现（32 位 / 静态 CRT / 无 C++ 异常依赖）
// 目标：崩溃或卡死时，只看日志就能判定是 "偏移错" 还是 "注入过早"
#include "dm_diag.h"
#include "dm_text.h"      // dm::text::Utf8Of
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <psapi.h>
#include <share.h>
#include <intrin.h>
#pragma comment(lib, "psapi.lib")

namespace diag {

// 截断式 snprintf：CRT 的 _snprintf_s 在参数异常时 __fastfail，日志里不要用它
static int _snprintf_wrap(char* b, size_t n, int, const char* f, ...) {
    if (!b || n == 0) return -1;
    va_list ap; va_start(ap, f);
    int r = _vsnprintf(b, n - 1, f, ap);
    va_end(ap);
    b[n - 1] = 0;
    return r;
}


static FILE*  g_fp = nullptr;
static char   g_path[MAX_PATH] = { 0 };
static CRITICAL_SECTION g_cs;
static bool   g_csInit = false;
static DWORD  g_t0 = 0, g_lastPhase = 0;
static char   g_lastPhaseName[64] = "start";
static int    g_warn = 0, g_err = 0, g_checkFail = 0;

struct Rec { DWORD ms; char text[224]; };
static Rec g_ring[256];
static volatile LONG g_ringHead = 0;

static void Lock()   { if (g_csInit) EnterCriticalSection(&g_cs); }
static void Unlock() { if (g_csInit) LeaveCriticalSection(&g_cs); }

static const char* LvName(Level lv) {
    switch (lv) {
    case LV_TRACE: return "TRACE";
    case LV_INFO:  return "INFO";
    case LV_WARN:  return "WARN";
    case LV_ERR:   return "ERR";
    default:       return "FATAL";
    }
}

// ---------------------------------------------------------------------------
// 地址 -> 模块名+偏移（判定"偏移错"的关键：能看到崩在哪个模块 +0x多少）
// ---------------------------------------------------------------------------
static void AddrToModule(const void* addr, char* out, size_t cb) {
    MEMORY_BASIC_INFORMATION mbi = { 0 };
    if (!VirtualQuery(addr, &mbi, sizeof(mbi))) { _snprintf_wrap(out, cb, _TRUNCATE, "?unknown"); return; }
    char path[MAX_PATH] = { 0 };
        wchar_t wpath[MAX_PATH] = { 0 };
    if (!GetModuleFileNameA((HMODULE)mbi.AllocationBase, path, MAX_PATH)) {
        _snprintf_wrap(out, cb, _TRUNCATE, "?private@%p", MaskAddr(addr)); return;
    }
    const char* base = strrchr(path, '\\'); base = base ? base + 1 : path;
    _snprintf_wrap(out, cb, _TRUNCATE, "%s+0x%X", base,
                (DWORD)((DWORD_PTR)addr - (DWORD_PTR)mbi.AllocationBase));
}

static size_t g_logBytes = 0;

// 宽字符 -> UTF-8（日志统一 UTF-8，避免 ANSI 路径混入）；实现见 dm_text.h
static const char* W2U8Log(const wchar_t* w) { return dm::text::Utf8Of(w); }

void DumpModuleInfo() {
    HMODULE mods[512]; DWORD need = 0;
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&DumpModuleInfo, &self);
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &need)) return;
    int n = (int)(need / sizeof(HMODULE));
    DLOGI("D002", "modules=%d self=%p", n, MaskAddr(self));
    for (int i = 0; i < n && i < 24; ++i) {
        wchar_t wname[MAX_PATH] = { 0 };
        GetModuleFileNameW(mods[i], wname, MAX_PATH);
        DLOGT("D003", "  mod[%02d] base=%p %s", i, MaskAddr(mods[i]), W2U8Log(wname));
    }
}

// ---------------------------------------------------------------------------
// 栈回溯：EBP 链 + 校验（不依赖 dbghelp，32 位够用）
// ---------------------------------------------------------------------------
static void WalkStack(int maxFrames) {
    // [ebp] = 上一层 ebp, [ebp+4] = 返回地址；_AddressOfReturnAddress() 指向返回地址槽
    void** slot = (void**)_AddressOfReturnAddress();
    if (!slot) return;
    for (int i = 0; i < maxFrames; ++i) {
        if (IsBadReadPtr(slot, sizeof(void*) * 2)) break;
        void* ret = slot[0];
        if (!ret) break;
        MEMORY_BASIC_INFORMATION mbi = { 0 };
        if (!VirtualQuery(ret, &mbi, sizeof(mbi))) break;
        if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) break;
        char desc[192];
        AddrToModule(ret, desc, sizeof(desc));
        DLOGI("D802", "  frame[%02d] ret=%p  %s", i, MaskAddr(ret), desc);

        void** next = (void**)slot[-1];      // saved ebp
        if (!next || next <= slot) break;
        slot = next + 1;                      // 指向下一帧的返回地址槽
    }
}

// ---------------------------------------------------------------------------
// 崩溃处理：结构化记录 + 环形缓冲回放
// ---------------------------------------------------------------------------
static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ep) {
    if (!g_fp) return EXCEPTION_EXECUTE_HANDLER;

    EXCEPTION_RECORD* er = ep->ExceptionRecord;
    CONTEXT* ctx = ep->ContextRecord;
    char where[192];
    AddrToModule(er->ExceptionAddress, where, sizeof(where));

    Lock();
    fprintf(g_fp, "\n===== CRASH =====\n");
    fprintf(g_fp, "[CRASH] code=0x%08X flags=0x%X addr=%p (%s)\n",
            er->ExceptionCode, er->ExceptionFlags, MaskAddr(er->ExceptionAddress), where);
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2) {
        const char* op = er->ExceptionInformation[0] == 0 ? "READ" :
                         er->ExceptionInformation[0] == 1 ? "WRITE" : "EXEC";
        fprintf(g_fp, "[CRASH] access=%s target=0x%08X\n", op,
                (unsigned)er->ExceptionInformation[1]);
        fprintf(g_fp, "[CRASH] 判定: %s\n",
                er->ExceptionInformation[0] == 1
                    ? "WRITE 到只读/非法地址 -> 多半是偏移算错或对象已释放"
                    : "READ/EXEC 非法地址 -> 对象为空或 methodPointer 未还原");
    }
    if (ctx) {
        fprintf(g_fp, "[CRASH] eip=%08X esp=%08X ebp=%08X eax=%08X ebx=%08X ecx=%08X edx=%08X esi=%08X edi=%08X\n",
                ctx->Eip, ctx->Esp, ctx->Ebp, ctx->Eax, ctx->Ebx, ctx->Ecx, ctx->Edx, ctx->Esi, ctx->Edi);
    }
    fprintf(g_fp, "[CRASH] --- last %d log lines ---\n", 64);
    LONG head = g_ringHead;
    for (LONG i = (head > 64 ? head - 64 : 0); i < head; ++i)
        fprintf(g_fp, "%s\n", g_ring[i & 255].text);
    fflush(g_fp);
    Unlock();

    WalkStack(16);
    if (g_fp) { fflush(g_fp); }
    return EXCEPTION_EXECUTE_HANDLER;
}

void InstallCrashHandler() {
    SetUnhandledExceptionFilter(CrashFilter);
}

// ---------------------------------------------------------------------------
static char g_overridePath[MAX_PATH] = { 0 };

void SetPath(const char* path) {
    if (path && path[0]) {
        strncpy_s(g_overridePath, sizeof(g_overridePath), path, _TRUNCATE);
    }
}

void Init(const char* tag) {
    // 临界区必须最先建好：override 分支也要多线程写同一个 FILE*
    if (!g_csInit) { InitializeCriticalSection(&g_cs); g_csInit = true; }
    g_t0 = GetTickCount(); g_lastPhase = g_t0;
    if (g_overridePath[0]) {
        strncpy_s(g_path, sizeof(g_path), g_overridePath, _TRUNCATE);
        g_fp = _fsopen(g_path, "a", _SH_DENYNO);
        if (g_fp) {
            DLOGI("D000b", "---- dll attach pid=%lu (unified log) ----", GetCurrentProcessId());
            InstallCrashHandler();
            DumpModuleInfo();
        }
        return;
    }

    // 写在"运行目录"（对 DLL 来说就是游戏目录）
    wchar_t wdir[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, wdir, MAX_PATH);
    char dir[MAX_PATH] = { 0 };
    WideCharToMultiByte(CP_UTF8, 0, wdir, -1, dir, MAX_PATH, nullptr, nullptr);
    char* sl = strrchr(dir, 92); if (sl) *sl = 0;
    _snprintf_wrap(g_path, sizeof(g_path), _TRUNCATE, "%s\\SR_DMM-%s-%lu.log", dir, tag, GetCurrentProcessId());
    fopen_s(&g_fp, g_path, "w");
    if (!g_fp) return;

    InstallCrashHandler();
    DLOGI("D000", "=== dm_diag start pid=%lu tid=%lu ===", GetCurrentProcessId(), GetCurrentThreadId());
    DumpModuleInfo();
}

void Shutdown() {
    Report();
    Lock();
    if (g_fp) { fclose(g_fp); g_fp = nullptr; }
    Unlock();
}

const char* LogPath() { return g_path; }

void Log(Level lv, const char* code, const char* fmt, ...) {
    char body[192];
    va_list ap; va_start(ap, fmt);
    _vsnprintf_s(body, sizeof(body), _TRUNCATE, fmt, ap);
    va_end(ap);

    DWORD ms = GetTickCount() - g_t0;
    char line[256];
    const char* lvTag = (lv >= LV_ERR) ? "E" : (lv == LV_WARN ? "W" : " ");
    _snprintf_wrap(line, sizeof(line), _TRUNCATE, "%02lu:%02lu.%03lu %s %-5s %s",
                (ms / 60000) % 100, (ms / 1000) % 60, ms % 1000, lvTag, code, body);

    Lock();
    LONG i = InterlockedIncrement(&g_ringHead) - 1;
    g_ring[i & 255].ms = ms;
    strncpy_s(g_ring[i & 255].text, sizeof(g_ring[i & 255].text), line, _TRUNCATE);
    if (lv == LV_WARN) g_warn++;
    if (lv >= LV_ERR) g_err++;
    if (g_fp) { fputs(line, g_fp); fputc('\n', g_fp); fflush(g_fp); }  // 每条立即落盘
    Unlock();
}

void Phase(const char* name) {
    DWORD now = GetTickCount();
    DLOGI("D001", "phase -> %-16s (prev=%-14s took %lu ms)", name, g_lastPhaseName, now - g_lastPhase);
    strncpy_s(g_lastPhaseName, sizeof(g_lastPhaseName), name, _TRUNCATE);
    g_lastPhase = now;
}

void Check(const char* code, bool ok, const char* fmt, ...) {
    char body[160];
    va_list ap; va_start(ap, fmt);
    _vsnprintf_s(body, sizeof(body), _TRUNCATE, fmt, ap);
    va_end(ap);
    if (!ok) g_checkFail++;
    Log(ok ? LV_INFO : LV_ERR, code, "%s | %s", ok ? "PASS" : "FAIL", body);
}

void DumpBytes(const char* code, const void* addr, int n) {
    const unsigned char* p = (const unsigned char*)addr;
    char hex[3 * 32 + 1] = { 0 };
    for (int i = 0; i < n && i < 32; ++i)
        _snprintf_wrap(hex + i * 3, sizeof(hex) - i * 3, _TRUNCATE, "%02X ", p[i]);
    DLOGI(code, "%p: %s", MaskAddr(addr), hex);
}

bool WaitFor(const char* name, const char* code, int timeoutMs,
             bool (*pred)(void* ctx), void* ctx) {
    DWORD start = GetTickCount();
    int tick = 0;
    while (GetTickCount() - start < (DWORD)timeoutMs) {
        if (pred(ctx)) {
            DLOGI(code, "READY %s after %lu ms", name, GetTickCount() - start);
            return true;
        }
        if ((tick++ % 50) == 0)
            DLOGT("D010", "waiting %-18s %lu ms", name, GetTickCount() - start);
        Sleep(20);
    }
    DLOGE(code, "TIMEOUT %s (%d ms) -> 注入过早 或 场景未加载", name, timeoutMs);
    return false;
}

void Report() {
    if (!g_fp) return;
    DLOGI("D900", "=== summary warn=%d err=%d checkFail=%d ===", g_warn, g_err, g_checkFail);
    DLOGI("D901", "verdict: %s",
          g_checkFail ? "有 FAIL 项 -> 偏移/版本问题，见对应 Dxxx"
                      : (g_err ? "有 ERR 无 FAIL -> 多为超时/时序（注入过早）" : "全部通过"));
}

// 打包：日志 + 环境信息，一次性回传
void MakeDiagPackage() {
    char dir[MAX_PATH] = { 0 }, cmd[1024], zip[MAX_PATH];
    GetModuleFileNameA(nullptr, dir, MAX_PATH);
    char* sl = strrchr(dir, 92); if (sl) *sl = 0;
    _snprintf_wrap(zip, sizeof(zip), _TRUNCATE, "%s\\dm_diag_%lu.zip", dir, GetCurrentProcessId());
    _snprintf_wrap(cmd, sizeof(cmd), _TRUNCATE,
                "powershell -NoProfile -Command \"Compress-Archive -Force -Path '%s' -DestinationPath '%s'\"",
                g_path, zip);
    WinExec(cmd, SW_HIDE);
    DLOGI("D910", "package -> %s", zip);
}

} // namespace diag

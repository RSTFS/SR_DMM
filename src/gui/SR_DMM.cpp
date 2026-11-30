// SR_DMM.cpp - ImGui (Win32 + D3D9) 界面
#define _WIN32_WINNT 0x0601
#define WINVER 0x0601
#include <windows.h>
#include <windowsx.h>
#include <d3d9.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <share.h>
#include <string.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx9.h"
#include "../shared/dm_shared.h"
#include "../core/dm_text.h"    // dm::text::Utf8Of（与 dm_diag 共用一份宽转 UTF-8）
#include "../core/dm_build.h"   // DMM_VERSION_STR / DMM_BUILD_TIME
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "dwmapi.lib")
#include <dwmapi.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static LPDIRECT3D9        g_d3d = nullptr;
static LPDIRECT3DDEVICE9  g_dev = nullptr;
static D3DPRESENT_PARAMETERS g_pp = {};
static HWND               g_hwnd = nullptr;
static bool               g_reset = false;

static DmmShared* g_shm = nullptr; static HANDLE g_map = nullptr;
static DWORD g_injPid = 0;
static char  g_logPath[MAX_PATH]; static FILE* g_logFp = nullptr;
static wchar_t g_toast[128] = { 0 }; static DWORD g_toastUntil = 0;
static void PushNote(const char* text, int level);
static DWORD g_dumpReqAt = 0; static const char* g_dumpReqName = nullptr;

// ---------------- 基础 ----------------
static const char* RunDir() {
    static char d[MAX_PATH] = { 0 };
    if (d[0]) return d;
    char tmp[MAX_PATH] = { 0 };
    GetModuleFileNameA(nullptr, tmp, MAX_PATH);
    char* s = strrchr(tmp, '\\'); if (s) *s = 0;
    // 规范化，去掉 "." / ".." 片段（否则 ShellExecute 打不开）
    if (!GetFullPathNameA(tmp, MAX_PATH, d, nullptr)) strncpy_s(d, tmp, _TRUNCATE);
    size_t n = strlen(d);
    while (n > 3 && (d[n-1] == '\\' || d[n-1] == '/')) d[--n] = 0;
    return d;
}
static void InitLog() {
    _snprintf(g_logPath, sizeof(g_logPath) - 1, "%s\\SR_DMM.log", RunDir());
    g_logFp = _fsopen(g_logPath, "wb", _SH_DENYNO);
    if (!g_logFp) return;
    fwrite("\xEF\xBB\xBF", 1, 3, g_logFp);      // UTF-8 BOM：让记事本等正确识别编码
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_logFp, "==== SR_DMM %04d-%02d-%02d %02d:%02d:%02d pid=%lu ====\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId());
    fflush(g_logFp);
}
static void Log(const char* fmt, ...) {
    if (!g_logFp) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_logFp, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(g_logFp, fmt, ap); va_end(ap);
    fputc('\n', g_logFp); fflush(g_logFp);
}

// ---------------- 游戏 / 注入 ----------------
static bool FindGameExe(wchar_t* out, int cap) {
    const wchar_t* c[] = {
        L"D:\\EF\\4399逃跑吧！少年\\game1\\dmmdzz.exe",
        L"D:\\4399逃跑吧！少年\\game1\\dmmdzz.exe",
        L"C:\\4399逃跑吧！少年\\game1\\dmmdzz.exe",
    };
    for (int i = 0; i < 3; ++i)
        if (GetFileAttributesW(c[i]) != INVALID_FILE_ATTRIBUTES) { wcsncpy(out, c[i], cap - 1); out[cap - 1] = 0; return true; }
    return false;
}
// 提升 SeDebugPrivilege（失败不致命，只是 OpenProcess 可能被拒）
static DWORD FindGamePid();

// 看门狗：游戏进程消失即复位状态（避免假"已注入"与残留数据）
static DWORD g_wdAt = 0;
static void WatchdogTick() {
    DWORD now = GetTickCount();
    if (now - g_wdAt < 1000) return;
    g_wdAt = now;
    if (!g_injPid) return;
    if (FindGamePid() == 0) {
        g_injPid = 0;
        if (g_shm) { g_shm->ready = 0; g_shm->keysOk = 0; g_shm->pid = 0; g_shm->stage = 0; }
        PushNote("游戏已退出，状态已复位", 1);
        wcscpy(g_toast, L"游戏已退出，状态已复位");
        g_toastUntil = GetTickCount() + 3000;
        Log("watchdog: game exited, state reset");
    }
}

static void EnableDebugPrivilege() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {
        Log("SeDebugPrivilege: OpenProcessToken 失败 %lu", GetLastError());
        return;
    }
    LUID luid;
    if (!LookupPrivilegeValueA(nullptr, SE_DEBUG_NAME, &luid)) { CloseHandle(tok); return; }
    TOKEN_PRIVILEGES tp = {};
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    BOOL ok = AdjustTokenPrivileges(tok, FALSE, &tp, sizeof(tp), nullptr, nullptr);
    DWORD err = GetLastError();
    CloseHandle(tok);
    Log("SeDebugPrivilege: ok=%d err=%lu", ok, err);
}

static DWORD FindGamePid() {
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (s == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe = { sizeof(pe) }; DWORD pid = 0;
    if (Process32FirstW(s, &pe)) do {
        if (_wcsicmp(pe.szExeFile, L"dmmdzz.exe") == 0) { pid = pe.th32ProcessID; break; }
    } while (Process32NextW(s, &pe));
    CloseHandle(s); return pid;
}
static HANDLE g_ev = nullptr;
static bool RemoteInject(HANDLE proc, const char* dll) {
    SIZE_T n = strlen(dll) + 1;
    void* mem = VirtualAllocEx(proc, nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem) { Log("VirtualAllocEx err=%lu", GetLastError()); return false; }
    WriteProcessMemory(proc, mem, dll, n, nullptr);
    FARPROC fn = GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA");
    HANDLE th = CreateRemoteThread(proc, nullptr, 0, (LPTHREAD_START_ROUTINE)fn, mem, 0, nullptr);
    if (!th) { Log("CreateRemoteThread err=%lu", GetLastError()); return false; }
    WaitForSingleObject(th, 3000);
    DWORD code = 0; GetExitCodeThread(th, &code); CloseHandle(th);
    Log("LoadLibraryA -> 0x%X", code);
    if (code == 0 || code == STILL_ACTIVE) {          // 0=失败，259=线程未结束（超时）
        VirtualFreeEx(proc, mem, 0, MEM_RELEASE);     // 回收本次分配，避免 40 次残留
        return false;
    }
    VirtualFreeEx(proc, mem, 0, MEM_RELEASE);
    return true;
}
static void LaunchAndInject() {
    if (g_injPid) { wcscpy(g_toast, L"已注入"); g_toastUntil = GetTickCount() + 2000; return; }
    wchar_t exe[MAX_PATH] = { 0 };
    if (!FindGameExe(exe, MAX_PATH)) { Log("game exe not found"); return; }
    wchar_t cwd[MAX_PATH]; wcsncpy(cwd, exe, MAX_PATH - 1); cwd[MAX_PATH - 1] = 0;
    wchar_t* s = wcsrchr(cwd, L'\\'); if (s) *s = 0;
    wchar_t cmd[MAX_PATH * 3];
    _snwprintf(cmd, _countof(cmd) - 1, L"\"%s\" ID=4399OpenID,Key=4399OpenKey,PID=4399_0,PROCPARA=66666,Channel=PC4400", exe);
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi = { 0 };
    // 挂起创建：主线程不跑，反作弊用户态模块还没初始化，注入成功率高得多
    if (!CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, cwd, &si, &pi)) {
        Log("launch(suspended) fail %lu", GetLastError());
        return;
    }
    Log("suspended create ok pid=%lu", pi.dwProcessId);
    DWORD pid = pi.dwProcessId;
    Log("pid=%lu", pid);
    char ev[64]; _snprintf(ev, sizeof(ev) - 1, "Local\\SR_DMM_ATTACH_%lu", pid);
    g_ev = CreateEventA(nullptr, TRUE, FALSE, ev); if (g_ev) ResetEvent(g_ev);
    char dll[MAX_PATH * 2]; _snprintf(dll, sizeof(dll) - 1, "%s\\SR_DMM.dll", RunDir());

    // 1) 挂起态注入（3 次尝试）
    for (int k = 0; k < 1; ++k) {
        HANDLE h = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                               PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (h) {
            bool ok = RemoteInject(h, dll);
            CloseHandle(h);
            if (ok) {
                ResumeThread(pi.hThread);
                if (g_ev && WaitForSingleObject(g_ev, 1200) == WAIT_OBJECT_0) {
                    g_injPid = pid;
                    Log("inject ok (suspended) pid=%lu try=%d", pid, k);
                    wcscpy(g_toast, L"注入成功（挂起注入）"); g_toastUntil = GetTickCount() + 2500;
                    PushNote("注入成功（挂起注入）", 1);
                    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
                    return;
                }
                Log("suspended inject: 无握手，转为运行后注入");
            }
        }
        Sleep(150);
    }
    ResumeThread(pi.hThread);           // 兜底：先让游戏跑起来
    CloseHandle(pi.hThread);

    // 2) 运行后抢注（原有路径）
    for (int k = 0; k < 40; ++k) {
        HANDLE h = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                               PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (h) {
            bool ok = RemoteInject(h, dll);
            CloseHandle(h);
            if (ok && g_ev && WaitForSingleObject(g_ev, 1500) == WAIT_OBJECT_0) {
                g_injPid = pid; Log("inject ok pid=%lu try=%d", pid, k);
                wcscpy(g_toast, L"注入成功"); g_toastUntil = GetTickCount() + 2500; PushNote("注入成功", 1);
                CloseHandle(pi.hProcess);
                return;
            }
        }
        Sleep(100);
    }
    CloseHandle(pi.hProcess);
    Log("inject failed");
}

// ---------------- 共享内存 ----------------
static void AttachShm() {
    g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(DmmShared), DMM_SHM_NAME_W);
    if (!g_map) return;
    g_shm = (DmmShared*)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(DmmShared));
    if (g_shm) {
        uint32_t mine = DmmLayoutHash();
        if (g_shm->layoutHash == 0) g_shm->layoutHash = mine;
        else if (g_shm->layoutHash != mine)
            Log("布局指纹不一致（GUI=%08X 共享内存=%08X）：请重新注入新版 DLL", mine, g_shm->layoutHash);
    }
    if (!g_shm) return;
    if (g_shm->magic != DMM_SHM_MAGIC || g_shm->version != DMM_SHM_VER) {
        // 魔数或协议版本不符：整块重建，避免用旧布局解读新结构
        if (g_shm->magic == DMM_SHM_MAGIC)
            Log("共享内存版本不符（%u != %u），已按新布局重建", g_shm->version, DMM_SHM_VER);
        memset(g_shm, 0, sizeof(DmmShared));
        g_shm->magic = DMM_SHM_MAGIC; g_shm->version = DMM_SHM_VER;
    }
    strncpy_s(g_shm->logPath, sizeof(g_shm->logPath), g_logPath, _TRUNCATE);
    strncpy_s(g_shm->outDir, sizeof(g_shm->outDir), RunDir(), _TRUNCATE);
}

// ---------------- 功能表 ----------------
struct Feat { const char* sec; const char* name; const char* unit; const char* desc; int id; float lo, hi, def; };
#define DMM_AS_FEAT(id, sec, label, unit, desc, slot, off, kind, lo, hi, def, mode) { sec, label, unit, desc, id, (float)lo, (float)hi, (float)def },
static const Feat g_feat[] = { DMM_FEATURES(DMM_AS_FEAT) };
static const int FEAT_N = sizeof(g_feat) / sizeof(g_feat[0]);
static float g_val[FEAT_N];
static bool  g_on[FEAT_N];
static int   g_brmsMode = 1;
static int   g_offMove = 0, g_offBattle = 0, g_offLife = 0, g_offMax = 0;
static int   g_netLog    = 1;
static int   g_netHook   = 0;
static int   g_writeTrace = 0;
static int   g_autoSweep = 1;
static int   g_autoStart = 0;
static int   g_mtHook = 1;
static int   g_winX = -1, g_winY = -1, g_winW = 900, g_winH = 640;

// 所有需要持久化的标量设置都登记在这里（Load/Save 自动遍历）
struct Setting { const char* sec; const char* key; int def; int* val; };
static Setting g_settings[] = {
    { "settings", "brms",   1,   &g_brmsMode },
    { "settings", "netlog", 1,   &g_netLog },
    { "settings", "nethook",0,  &g_netHook },
    { "settings", "wtrace", 0,  &g_writeTrace },
    { "settings", "sweep", 1,   &g_autoSweep },
    { "settings", "mthook", 1,  &g_mtHook },
    { "window",   "x",     -1,   &g_winX },
    { "window",   "y",     -1,   &g_winY },
    { "window",   "w",    900,   &g_winW },
    { "window",   "h",    640,   &g_winH },
};
static const int SET_N = sizeof(g_settings) / sizeof(g_settings[0]);

static void SaveConfig();

// ---------------- 通知中心 ----------------
struct Note { char text[160]; DWORD at; int level; };   // level 0=info 1=ok 2=warn/err
static Note  g_notes[8];
static int   g_noteHead = 0, g_noteCount = 0, g_noteUnread = 0;
static uint32_t g_lastShmLog = 0;

static void PushNote(const char* text, int level) {
    Note& n = g_notes[g_noteHead];
    strncpy_s(n.text, text, _TRUNCATE);
    n.at = GetTickCount(); n.level = level;
    g_noteHead = (g_noteHead + 1) % 8;
    if (g_noteCount < 8) ++g_noteCount;
    ++g_noteUnread;
}
// 从 DLL 回传的日志里抽取新条目，转成通知
static void SyncNotesFromShm() {
    if (!g_shm) return;
    uint32_t n = (uint32_t)InterlockedCompareExchange((volatile LONG*)&g_shm->logCount, 0, 0);
    if (n == g_lastShmLog) return;
    uint32_t start = g_lastShmLog;
    if (n - start > 12) start = n - 12;
    for (uint32_t i = start; i < n; ++i) {
        const char* line = g_shm->log[i % 48];
        if (!line[0]) continue;
        int lv = strstr(line, "ERR") ? 2 : (strstr(line, "OK") || strstr(line, "WARN") ? 1 : 0);
        PushNote(line, lv);
        if (lv >= 1) {                      // OK/WARN/ERR 都在顶栏提示一下
            wchar_t wb[160] = { 0 };
            MultiByteToWideChar(CP_UTF8, 0, line, -1, wb, 159);
            wcsncpy_s(g_toast, wb, _TRUNCATE);
            g_toastUntil = GetTickCount() + 3000;
        }
    }
    g_lastShmLog = n;
}

static void Toast2(const wchar_t* s) { wcsncpy_s(g_toast, s, _TRUNCATE); g_toastUntil = GetTickCount() + 2400; }

static void PushBrmsMode(int m) {
    if (!g_shm) return;
    g_shm->cmd.brmsMode = m;
    InterlockedIncrement(&g_shm->cmd.seq);
    SaveConfig();
}
static void LoadConfig();
static void SaveConfig();

static bool FeatOn(int i) { return g_on[i]; }
static void PushFeature(int i) {
    if (!g_shm) return;
    g_shm->cmd.val[g_feat[i].id] = (long)g_val[i];
    g_shm->cmd.on[g_feat[i].id] = g_on[i] ? 1 : 0;
    InterlockedIncrement(&g_shm->cmd.seq);
}
static void SetFeat(int i, bool on) { g_on[i] = on; PushFeature(i); SaveConfig(); }


// ---------------- 配置持久化（SR_DMM.ini） ----------------
static void IniPath(char* out, int cap) {
    _snprintf_s(out, cap, _TRUNCATE, "%s\\SR_DMM.ini", RunDir());
}
static void LoadConfig() {
    char path[MAX_PATH]; IniPath(path, MAX_PATH);
    char key[64], val[64];
    for (int i = 0; i < FEAT_N; ++i) {
        _snprintf_s(key, sizeof(key), _TRUNCATE, "F%d", g_feat[i].id);
        GetPrivateProfileStringA("features", key, "", val, sizeof(val), path);
        if (!val[0]) continue;
        char* colon = strchr(val, ':');
        if (colon) { *colon = 0; g_val[i] = (float)atof(colon + 1); }
        g_on[i] = (atoi(val) != 0);
    }
    for (int i = 0; i < SET_N; ++i)
        *g_settings[i].val = GetPrivateProfileIntA(g_settings[i].sec, g_settings[i].key, g_settings[i].def, path);
    // 偏移持久化版本：v2 起 life/max 固定为 0x10/0x18（v1 存过 0x8/0x10，作废）
    int offVer = GetPrivateProfileIntA("offsets", "ver", 1, path);
    if (offVer < 2) {
        g_offMove = g_offBattle = g_offLife = g_offMax = 0;
        Log("offsets: 旧版本数据已作废（ver=%d）", offVer);
    } else {
    g_offMove   = GetPrivateProfileIntA("offsets", "move",   0, path);
    g_offBattle = GetPrivateProfileIntA("offsets", "battle", 0, path);
    g_offLife   = GetPrivateProfileIntA("offsets", "life",   0, path);
    g_offMax    = GetPrivateProfileIntA("offsets", "maxlife",0, path);
    }
    Log("config loaded (%s) brms=%d netlog=%d", path, g_brmsMode, g_netLog);
}
static DWORD g_cfgDirtyAt = 0;
static bool  g_cfgDirty = false;
static bool  g_cfgForceSave = false;   // 退出时绕过脏标记强制落盘

// 标记脏，由主循环去抖后真正落盘（避免拖动滑块时每帧写盘）
static void MarkConfigDirty() { g_cfgDirty = true; g_cfgDirtyAt = GetTickCount(); }

static void SaveConfigNow() {
    if (!g_cfgDirty && !g_cfgForceSave) return;   // 只有脏了（或退出强制）才写盘
    g_cfgForceSave = false;
    char path[MAX_PATH], tmp[MAX_PATH];
    IniPath(path, MAX_PATH);
    _snprintf_s(tmp, sizeof(tmp), _TRUNCATE, "%s.tmp", path);
    char key[64], val[64];
    for (int i = 0; i < FEAT_N; ++i) {
        _snprintf_s(key, sizeof(key), _TRUNCATE, "F%d", g_feat[i].id);
        _snprintf_s(val, sizeof(val), _TRUNCATE, "%d:%.1f", g_on[i] ? 1 : 0, g_val[i]);
        WritePrivateProfileStringA("features", key, val, tmp);
    }
    // 若 DLL 校准出了新偏移，落盘
    if (g_shm && g_shm->offMove)   g_offMove   = (int)g_shm->offMove;
    if (g_shm && g_shm->offBattle) g_offBattle = (int)g_shm->offBattle;
    if (g_shm && g_shm->offLife)   g_offLife   = (int)g_shm->offLife;
    if (g_shm && g_shm->offMax)    g_offMax    = (int)g_shm->offMax;
    char ob[24];
    _snprintf_s(ob, sizeof(ob), _TRUNCATE, "%d", g_offMove);   WritePrivateProfileStringA("offsets", "move",   ob, tmp);
    _snprintf_s(ob, sizeof(ob), _TRUNCATE, "%d", g_offBattle); WritePrivateProfileStringA("offsets", "battle", ob, tmp);
    _snprintf_s(ob, sizeof(ob), _TRUNCATE, "%d", g_offLife);   WritePrivateProfileStringA("offsets", "life",   ob, tmp);
    _snprintf_s(ob, sizeof(ob), _TRUNCATE, "%d", g_offMax);    WritePrivateProfileStringA("offsets", "maxlife",ob, tmp);
    WritePrivateProfileStringA("offsets", "ver", "2", tmp);

    char b[16];
    for (int i = 0; i < SET_N; ++i) {
        _snprintf_s(b, sizeof(b), _TRUNCATE, "%d", *g_settings[i].val);
        WritePrivateProfileStringA(g_settings[i].sec, g_settings[i].key, b, tmp);
    }
    // 原子替换：先写临时文件，成功后再覆盖正式文件
    if (MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        g_cfgDirty = false;
    } else {
        DeleteFileA(tmp);
    }
}

static void SaveConfig() { MarkConfigDirty(); }


// ---------------- D3D ----------------
static bool CreateDevice(HWND h) {
    if (!g_d3d) g_d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!g_d3d) return false;
    ZeroMemory(&g_pp, sizeof(g_pp));
    g_pp.Windowed = TRUE;
    g_pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    g_pp.BackBufferFormat = D3DFMT_UNKNOWN;
    g_pp.EnableAutoDepthStencil = TRUE;
    g_pp.AutoDepthStencilFormat = D3DFMT_D16;
    g_pp.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    if (FAILED(g_d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, h,
        D3DCREATE_HARDWARE_VERTEXPROCESSING, &g_pp, &g_dev))) return false;
    return true;
}
static void ResetDevice() {
    ImGui_ImplDX9_InvalidateDeviceObjects();
    if (FAILED(g_dev->Reset(&g_pp))) return;
    ImGui_ImplDX9_CreateDeviceObjects();
}


// ---------------- 字体与样式 ----------------
static void LoadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;
    cfg.FontNo = 0;                       // .ttc 取第 0 个字体
    const char* cands[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\msyh.ttf",
        "C:\\Windows\\Fonts\\simhei.ttf",
        "C:\\Windows\\Fonts\\simsun.ttc",
    };
    ImFont* f = nullptr;
    for (int i = 0; i < 4 && !f; ++i) {
        if (GetFileAttributesA(cands[i]) == INVALID_FILE_ATTRIBUTES) continue;
        f = io.Fonts->AddFontFromFileTTF(cands[i], 18.0f, &cfg,
                io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
        if (f) Log("font loaded: %s", cands[i]);
    }
    if (!f) {
        io.Fonts->AddFontDefault();
        Log("font: fallback default (no CJK)");
    }
}

static void ApplyStyle() {
    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark();
    s.WindowRounding    = 6.0f;
    s.FrameRounding     = 4.0f;
    s.GrabRounding      = 4.0f;
    s.TabRounding       = 4.0f;
    s.ScrollbarRounding = 6.0f;
    s.WindowPadding     = ImVec2(12, 12);
    s.FramePadding      = ImVec2(10, 6);
    s.ItemSpacing       = ImVec2(10, 8);
    s.ItemInnerSpacing  = ImVec2(8, 6);
    s.WindowBorderSize  = 1.0f;
    s.FrameBorderSize   = 0.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]      = ImVec4(0.067f, 0.075f, 0.094f, 1.00f);
    c[ImGuiCol_ChildBg]       = ImVec4(0.094f, 0.106f, 0.129f, 1.00f);
    c[ImGuiCol_PopupBg]       = ImVec4(0.094f, 0.106f, 0.129f, 0.98f);
    c[ImGuiCol_Border]        = ImVec4(0.180f, 0.204f, 0.243f, 1.00f);
    c[ImGuiCol_FrameBg]       = ImVec4(0.129f, 0.145f, 0.176f, 1.00f);
    c[ImGuiCol_FrameBgHovered]= ImVec4(0.176f, 0.204f, 0.247f, 1.00f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.204f, 0.243f, 0.302f, 1.00f);
    c[ImGuiCol_TitleBg]       = ImVec4(0.067f, 0.075f, 0.094f, 1.00f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.094f, 0.106f, 0.129f, 1.00f);
    c[ImGuiCol_Tab]           = ImVec4(0.110f, 0.125f, 0.153f, 1.00f);
    c[ImGuiCol_TabHovered]    = ImVec4(0.204f, 0.380f, 0.620f, 1.00f);
    c[ImGuiCol_TabSelected]   = ImVec4(0.149f, 0.290f, 0.478f, 1.00f);
    c[ImGuiCol_Header]        = ImVec4(0.149f, 0.290f, 0.478f, 1.00f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.204f, 0.380f, 0.620f, 1.00f);
    c[ImGuiCol_Button]        = ImVec4(0.149f, 0.290f, 0.478f, 1.00f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.204f, 0.380f, 0.620f, 1.00f);
    c[ImGuiCol_ButtonActive]  = ImVec4(0.243f, 0.451f, 0.722f, 1.00f);
    c[ImGuiCol_CheckMark]     = ImVec4(0.345f, 0.651f, 1.000f, 1.00f);
    c[ImGuiCol_SliderGrab]    = ImVec4(0.345f, 0.651f, 1.000f, 1.00f);
    c[ImGuiCol_Text]          = ImVec4(0.898f, 0.918f, 0.949f, 1.00f);
    c[ImGuiCol_TextDisabled]  = ImVec4(0.541f, 0.580f, 0.639f, 1.00f);
    c[ImGuiCol_Separator]     = ImVec4(0.180f, 0.204f, 0.243f, 1.00f);
}


// ImGui 需要 UTF-8；把宽字符串转成多字节再交给它
static const char* W2U8(const wchar_t* w) { return dm::text::Utf8Of(w); }

// ---------------- 界面 ----------------
static void DrawUI() {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 4));
    ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                 ImGuiWindowFlags_NoScrollbar);

    // ---------------- 顶栏 ----------------
    SyncNotesFromShm();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.086f, 0.098f, 0.118f, 1.0f));
    ImGui::BeginChild("##topbar", ImVec2(0, 24), false, ImGuiWindowFlags_NoScrollbar);
    {
        ImGui::SetCursorPos(ImVec2(10, 4));
        ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "SR_DMM " DMM_VERSION_STR);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("构建于 %s", DMM_BUILD_TIME);

        auto pill = [](const char* label, bool ok, ImVec4 good, ImVec4 bad) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.45f, 0.48f, 0.53f, 1.0f), "|");
            ImGui::SameLine();
            ImGui::TextColored(ok ? good : bad, "%s %s", ok ? "●" : "○", label);
        };
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.45f, 0.48f, 0.53f, 1.0f), "  注入");
        ImGui::SameLine();
        ImGui::TextColored(g_injPid ? ImVec4(0.35f, 0.8f, 0.5f, 1) : ImVec4(0.6f, 0.6f, 0.6f, 1),
                           g_injPid ? "● 已连接" : "○ 未连接");

        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.45f, 0.48f, 0.53f, 1.0f), "|");
        ImGui::SameLine();
        bool keysOk = g_shm && g_shm->keysOk;
        ImGui::TextColored(keysOk ? ImVec4(0.35f, 0.8f, 0.5f, 1) : ImVec4(0.9f, 0.4f, 0.4f, 1),
                           keysOk ? "● 密钥就绪" : "○ 密钥未就绪");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("KeyFactory 的 Int32[] 密钥表是否解析成功\n未就绪时所有数值读写都不会生效");

        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.45f, 0.48f, 0.53f, 1.0f), "|");
        ImGui::SameLine();
        bool ready = g_shm && g_shm->ready;
        ImGui::TextColored(ready ? ImVec4(0.35f, 0.8f, 0.5f, 1) : ImVec4(0.7f, 0.7f, 0.7f, 1),
                           ready ? "● 玩家对象" : "○ 等待玩家");
        // 右侧：通知（与左下角 toast 同款，直接显示在顶栏）
        if (g_toast[0] && GetTickCount() < g_toastUntil) {
            const char* t = W2U8(g_toast);
            float tw = ImGui::CalcTextSize(t).x;
            float px = ImGui::GetWindowWidth() - tw - 14;
            if (px > ImGui::GetCursorPosX() + 8) ImGui::SameLine(px);
            ImGui::TextColored(ImVec4(0.35f, 0.8f, 0.5f, 1.0f), "%s", t);
        }

    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    if (ImGui::BeginTabBar("##tabs")) {
        if (ImGui::BeginTabItem("状态")) {
            ImGui::Spacing();
            ImGui::Text("注入状态");  ImGui::SameLine(160); ImGui::TextColored(
                g_injPid ? ImVec4(0.3f,0.8f,0.5f,1) : ImVec4(0.6f,0.6f,0.6f,1),
                g_injPid ? "已注入 (PID %u)" : "未注入", g_injPid);
            const char* stage = "启动";
            bool stageBad = false;
            if (g_shm) {
                switch (g_shm->stage) {
                case 1: stage = "等待引擎"; break;
                case 2: stage = "模块异常"; stageBad = true; break;
                case 3: stage = "密钥未就绪"; break;
                case 5: stage = "就绪"; break;
                case 9: stage = "版本不匹配"; stageBad = true; break;   // 布局指纹不一致
                default: stage = "启动";
                }
            }

            ImGui::Text("阶段");      ImGui::SameLine(160);
            ImGui::TextColored(stageBad ? ImVec4(0.95f,0.4f,0.35f,1) : ImVec4(0.85f,0.85f,0.85f,1), "%s", stage);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("解析进度：\n1 等待游戏模块\n2 解析模块\n3 解析密钥环\n5 就绪\n9 GUI/DLL 不是同一次编译（布局指纹不一致），此时只读不写");
            ImGui::Text("密钥环");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("加密字段的密钥表（KeyFactory）。\n未就绪时所有数值读写都不会生效。");
            ImGui::SameLine(160); ImGui::TextColored(
                (g_shm && g_shm->keysOk) ? ImVec4(0.3f,0.8f,0.5f,1) : ImVec4(0.9f,0.4f,0.4f,1),
                (g_shm && g_shm->keysOk) ? "就绪" : "未就绪");
            ImGui::Text("玩家对象");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("PlayerController 单例（Inst）。\n拿到后才能读写速度/视野/天赋。");
            ImGui::SameLine(160); ImGui::Text("%s",
                (g_shm && g_shm->ready) ? "已获取" : "等待");
            if (g_shm && g_shm->ready) {
                ImGui::Text("生命 / 速度"); ImGui::SameLine(160);
                ImGui::Text("%.0f / %.0f   %.2f", g_shm->selfLife, g_shm->selfMaxLife, g_shm->selfSpeed);
            }

            if (g_shm && g_shm->offMove) {
                ImGui::Spacing();
                ImGui::TextDisabled("已校准偏移：movement=0x%X battle=0x%X life=0x%X max=0x%X",
                                    g_shm->offMove, g_shm->offBattle, g_shm->offLife, g_shm->offMax);
            }

            ImGui::Spacing(); ImGui::Separator();
            wchar_t exe[MAX_PATH] = { 0 }; bool found = FindGameExe(exe, MAX_PATH);
            ImGui::Text("游戏路径"); ImGui::SameLine(160);
            ImGui::TextColored(found ? ImVec4(0.7f,0.7f,0.7f,1) : ImVec4(0.9f,0.4f,0.4f,1), "%s",
                               found ? W2U8(exe) : "未找到");

            ImGui::Spacing();
            if (ImGui::Button("启动并注入", ImVec2(150, 34))) LaunchAndInject();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("启动 dmmdzz.exe 并立即注入 SR_DMM.dll\n（抢在反作弊生效前的窗口期）");
            ImGui::SameLine();
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("功能")) {
            ImGui::Spacing();
            ImGui::Separator();
            const char* lastSec = "";
            for (int i = 0; i < FEAT_N; ++i) {
                if (strcmp(lastSec, g_feat[i].sec) != 0) {
                    lastSec = g_feat[i].sec;
                    ImGui::Spacing();
                    ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "%s", lastSec);
                    ImGui::Separator();
                }
                bool on = g_on[i];
                ImGui::PushID(i);
                if (ImGui::Checkbox(g_feat[i].name, &on)) SetFeat(i, on);
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::PushTextWrapPos(360.0f);
                    ImGui::TextUnformatted(g_feat[i].desc);
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                ImGui::SameLine(150);
                ImGui::SetNextItemWidth(180);
                char lbl[32]; _snprintf_s(lbl, sizeof(lbl), _TRUNCATE, "%s##v", g_feat[i].unit);
                if (ImGui::SliderFloat(lbl, &g_val[i], g_feat[i].lo, g_feat[i].hi, "%.0f")) {
                    PushFeature(i);
                    SaveConfig();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("范围 %.0f ~ %.0f%s\n拖动后立即写入游戏内存", g_feat[i].lo, g_feat[i].hi, g_feat[i].unit);
                ImGui::PopID();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("设置")) {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "反作弊");
            ImGui::Separator();
            int mode = g_shm ? (int)g_shm->cmd.brmsMode : g_brmsMode;
            if (ImGui::RadioButton("不干预", &mode, 0)) { g_brmsMode = 0; PushBrmsMode(0); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("完全不碰 BRMS，最保守");
            ImGui::SameLine();
            if (ImGui::RadioButton("仅记录", &mode, 1)) { g_brmsMode = 1; PushBrmsMode(1); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("照常放行上报，只统计次数（用于确认它是否在发数据）");
            ImGui::SameLine();
            if (ImGui::RadioButton("拦截上报", &mode, 2)) { g_brmsMode = 2; PushBrmsMode(2); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("丢弃 BRMS 发往服务器的上报包，游戏侧无感");
            ImGui::TextDisabled("BRMS 是上报客户端（内嵌 libcurl/OpenSSL），扫描在内核驱动，改不了");

            bool mth = g_mtHook != 0;
            if (ImGui::Checkbox("主线程调度（PeekMessage 钩子）", &mth)) {
                g_mtHook = mth ? 1 : 0;
                if (g_shm) { g_shm->cmd.mtHook = g_mtHook; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("在主线程执行写入，避免跨线程竞态\n若关游戏卡死，可先关掉此项对比");

            bool sw = g_autoSweep != 0;
            if (ImGui::Checkbox("自动偏移扫描（进对局后）", &sw)) {
                g_autoSweep = sw ? 1 : 0;
                if (g_shm) { g_shm->cmd.autoSweep = g_autoSweep; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
                Toast2(sw ? L"已开启：进对局后自动扫描候选偏移" : L"已关闭自动扫描");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("每 6 秒试一个候选字段（写 1.5 倍再还原）\n自动判定「可持续/半衰/被重算」并写 autotest.txt");

            bool wt = g_writeTrace != 0;
            if (ImGui::Checkbox("记录写入前后值（调试）", &wt)) {
                g_writeTrace = wt ? 1 : 0;
                if (g_shm) { g_shm->cmd.writeTrace = g_writeTrace; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("开启后每项功能的前几次写入会记录 偏移 / 目标值 / 读回值\n用于确认写入到底有没有落到游戏内存");

            bool nh = g_netHook != 0;
            if (ImGui::Checkbox("挂载网络钩子（IAT）", &nh)) {
                g_netHook = nh ? 1 : 0;
                if (g_shm) { g_shm->cmd.netHook = g_netHook; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
                Toast2(nh ? L"网络钩子将在下次注入时挂载" : L"网络钩子已关闭");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("改写各模块的 .idata，可统计/拦截 BRMS 上报\n注意：这是可被反作弊扫描到的特征，默认关闭");

            bool nl = g_netLog != 0;
            if (ImGui::Checkbox("记录网络收发（OUT/IN 日志）", &nl)) {
                g_netLog = nl ? 1 : 0;
                if (g_shm) { g_shm->cmd.netLog = g_netLog; g_shm->cmd.netHook = g_netHook; g_shm->cmd.writeTrace = g_writeTrace; g_shm->cmd.mtHook = g_mtHook; g_shm->cmd.autoSweep = g_autoSweep; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("在日志页显示 send/WSASend/sendto 等调用的大小与前 8 字节");

            ImGui::Spacing(); ImGui::Spacing();
            ImGui::Spacing(); ImGui::Spacing();
            ImGui::Spacing(); ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "调试导出");
            ImGui::Separator();
            if (ImGui::Button("导出元数据", ImVec2(130, 32))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantDumpMeta = 1; InterlockedIncrement(&g_shm->cmd.seq); g_dumpReqAt = GetTickCount(); g_dumpReqName = "元数据"; Toast2(L"已请求导出元数据"); }
                else Toast2(L"DLL 未连接，无法导出");
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("导出运行时已解密的 il2cpp 元数据\nil2cpp_meta_<pid>.dat");
            ImGui::SameLine();
            if (ImGui::Button("il2cpp 自检", ImVec2(130, 32))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantIl2cpp = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"已请求 il2cpp 自检"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("解析 il2cpp API 并列出 PlayerController 的方法清单\n输出 il2cpp_methods.txt（为\"调方法\"做准备）");
            ImGui::SameLine();
            if (ImGui::Button("探测 BRMS 导入", ImVec2(130, 32))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantBrmsImp = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"已请求探测 BRMS 导入"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("读取 BRMS 内存里已解密的导入表\n用于判断上报走 ws2_32 还是 schannel（只读）");
            ImGui::SameLine();
            if (ImGui::Button("导出 BRMS", ImVec2(130, 32))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantDumpBrms = 1; InterlockedIncrement(&g_shm->cmd.seq); g_dumpReqAt = GetTickCount(); g_dumpReqName = "BRMS"; Toast2(L"已请求导出 BRMS"); }
                else Toast2(L"DLL 未连接，无法导出");
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("导出 BRMS 内存镜像\nbrms_dump_<pid>.bin（静态文件是加密的）");
            ImGui::SameLine();

            ImGui::Spacing(); ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "路径与文件");
            ImGui::Separator();
            ImGui::TextDisabled("配置   %s\\SR_DMM.ini", RunDir());
            ImGui::TextDisabled("日志   %s\\SR_DMM.log", RunDir());
            if (ImGui::Button("扫描视野组件", ImVec2(130, 30))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantScanVision = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"已请求扫描视野组件"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("扫描 FogView / MiniMap / Vision 对象，导出到 scan_*.txt\n用于定位'小地图可见性'的数据源（不改内存）");
            ImGui::SameLine();
            if (ImGui::Button("只读自检", ImVec2(100, 30))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantSelfTest = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"只读自检中（不写内存）"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("只验证指针链与字段可读性，不写任何内存（推荐）");
            ImGui::SameLine();
            if (ImGui::Button("写入自检", ImVec2(100, 30))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantSelfTest = 2; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"写入自检中（有写入痕迹）"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("逐个功能试写 5% 后读回并还原\n结果在顶栏提示 + SR_DMM.log");
            ImGui::SameLine();
            if (ImGui::Button("自动校准偏移", ImVec2(130, 30))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantCalib = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"已请求自动校准"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("按值域特征自动识别 Movement / Battle 子对象偏移\n结果写在顶栏与 SR_DMM.log");
            ImGui::SameLine();
            if (ImGui::Button("打开运行目录", ImVec2(130, 30))) {
                wchar_t dir[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, RunDir(), -1, dir, MAX_PATH);
                ShellExecuteW(nullptr, L"open", dir, nullptr, nullptr, SW_SHOWNORMAL);
            }
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(h, m, wp, lp)) return true;
    switch (m) {
    case WM_SIZE:
        if (g_dev && wp != SIZE_MINIMIZED) {
            g_pp.BackBufferWidth = LOWORD(lp);
            g_pp.BackBufferHeight = HIWORD(lp);
            g_reset = true;
        }
        return 0;
    case WM_DESTROY: {
        // 先让 DLL 收手（还原窗口过程、停定时器），再销毁共享内存
        if (g_shm) {
            if (g_shm->pid) {
                g_shm->cmd.quit = 1;
                for (int i = 0; i < 40 && !g_shm->dllDetached; ++i) Sleep(20);
            }
            g_shm->ready = 0;
        }
        if (g_shm) { UnmapViewOfFile(g_shm); g_shm = nullptr; }
        if (g_map) { CloseHandle(g_map); g_map = nullptr; }
        RECT rc; GetWindowRect(h, &rc);
        g_winX = rc.left; g_winY = rc.top;
        g_winW = rc.right - rc.left; g_winH = rc.bottom - rc.top;
        g_cfgForceSave = true;
        SaveConfigNow();
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(h, m, wp, lp);
}


// ---------------------------------------------------------------------------
// 自动自测：不需要人工点界面，自己启动游戏→注入→开启功能→采样→出报告
// 用法：SR_DMM.exe --auto
// ---------------------------------------------------------------------------
static void WriteAutoReport(const char* body) {
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\autotest.txt", RunDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") == 0 && f) { fputs(body, f); fclose(f); }
}

static DWORD WINAPI AutoSelfTest(LPVOID) {
    char rep[4096] = { 0 };
    int w = 0;
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE, "=== SR_DMM 自动自测 ===\n");

    if (!g_shm) { WriteAutoReport("ERR 共享内存未建立\n"); PostQuitMessage(0); return 0; }

    // 1) 启动并注入
    LaunchAndInject();
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE, "inject_pid=%lu\n", (unsigned)g_injPid);

    // 2) 等就绪
    int waited = 0;
    while (waited < 90000 && (!g_shm->ready || g_shm->stage < 5)) { Sleep(500); waited += 500; }
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE,
                     "ready=%u stage=%u waited=%dms keysOk=%u inst=%08X\n",
                     (unsigned)g_shm->ready, (unsigned)g_shm->stage, waited,
                     (unsigned)g_shm->keysOk, (unsigned)g_shm->selfAddr);
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE,
                     "speed_before=%.3f life=%.3f/%.3f\n",
                     g_shm->selfSpeed, g_shm->selfLife, g_shm->selfMaxLife);

    // 3) 直接写 shm 开启"移动速度"，绕过界面
    g_shm->cmd.on[0] = 1;
    g_shm->cmd.val[0] = 150;
    InterlockedIncrement(&g_shm->cmd.seq);
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE, "cmd.on[0]=1 val[0]=150 seq=%ld\n", g_shm->cmd.seq);

    // 4) 采样 20 秒
    for (int i = 0; i < 20; ++i) {
        Sleep(1000);
        w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE,
                         "t=%2ds speed=%.3f(base=%.3f) mt=%ld paused=%ld\n",
                         i + 1, g_shm->selfSpeed, g_shm->baseSpeed, g_shm->frame, g_shm->stage);
        if (w > (int)sizeof(rep) - 256) break;
    }

    // 5) 关闭功能
    g_shm->cmd.on[0] = 0;
    InterlockedIncrement(&g_shm->cmd.seq);
    Sleep(1000);
    w += _snprintf_s(rep + w, sizeof(rep) - w, _TRUNCATE, "speed_after=%.3f\n", g_shm->selfSpeed);
    WriteAutoReport(rep);
    if (g_injPid) { HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, g_injPid); if (h) { TerminateProcess(h, 0); CloseHandle(h); } }
    PostQuitMessage(0);
    return 0;
}

static DWORD WINAPI AutoStartThread(LPVOID) {
    Sleep(1500);                       // 等窗口/共享内存就绪
    if (!g_shm) return 0;
    g_shm->cmd.autoSweep = 1;
    InterlockedIncrement(&g_shm->cmd.seq);
    LaunchAndInject();                 // 自动拉起 + 注入
    return 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    SetProcessDPIAware();
    InitLog();
    EnableDebugPrivilege();
    for (int i = 0; i < FEAT_N; ++i) { g_val[i] = g_feat[i].def; g_on[i] = false; }
    LoadConfig();
    AttachShm();          // 先读一次兜底默认值，再挂共享内存（LoadConfig 只需一次）
    if (g_autoStart) CreateThread(nullptr, 0, AutoStartThread, nullptr, 0, nullptr);
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv && argc > 1 && wcscmp(argv[1], L"--auto") == 0) {
            CreateThread(nullptr, 0, AutoSelfTest, nullptr, 0, nullptr);
        }
        if (argv) LocalFree(argv);
    }
    PushBrmsMode(g_brmsMode);
    if (g_shm) {
        g_shm->cmd.netLog = g_netLog;
        g_shm->offMove = g_offMove; g_shm->offBattle = g_offBattle;
        g_shm->offLife = g_offLife; g_shm->offMax = g_offMax;
        InterlockedIncrement(&g_shm->cmd.seq);
    }
    // ini 里保存的功能开关/数值在启动时全量同步一次，
    // 否则界面显示"已勾选"，DLL 侧却还是 0（必须手动来回勾才生效）
    for (int i = 0; i < FEAT_N; ++i) PushFeature(i);

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = WndProc; wc.hInstance = inst; wc.lpszClassName = L"SRDMM";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);
    g_hwnd = CreateWindowExW(0, L"SRDMM", L"SR_DMM", WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX,
        g_winX >= 0 ? g_winX : (GetSystemMetrics(SM_CXSCREEN) - g_winW) / 2,
        g_winY >= 0 ? g_winY : (GetSystemMetrics(SM_CYSCREEN) - g_winH) / 2,
        g_winW, g_winH, nullptr, nullptr, inst, nullptr);
    Log("window created");
    if (!CreateDevice(g_hwnd)) {
        Log("D3D9 device FAILED -> GDI fallback");
        MessageBoxW(g_hwnd, L"Direct3D9 初始化失败，界面可能无法显示。", L"SR_DMM", MB_ICONWARNING);
        return 1;
    }
    Log("d3d9 device ok");
    ShowWindow(g_hwnd, SW_SHOW);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    Log("imgui context ok");
    ImGui::GetIO().IniFilename = nullptr;
    ApplyStyle();
    LoadFonts();
    if (ImGui::GetIO().Fonts->Fonts.Size > 0) ImGui::GetIO().FontDefault = ImGui::GetIO().Fonts->Fonts[0];
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX9_Init(g_dev);
    Log("imgui backend ok, entering loop");

    MSG msg;
    bool done = false;
    while (!done) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;
        if (g_reset) { ResetDevice(); g_reset = false; }
        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        // 配置去抖落盘：脏标记 800ms 后统一写一次（避免拖滑块每帧写盘，也避免只在退出时才落盘）
        if (g_cfgDirty && GetTickCount() - g_cfgDirtyAt > 800) SaveConfigNow();
        __try { DrawUI(); }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            Log("EXCEPTION in DrawUI 0x%08X", GetExceptionCode());
            MessageBoxW(g_hwnd, L"界面绘制异常，详见 SR_DMM.log", L"SR_DMM", MB_ICONERROR);
            break;
        }
        ImGui::Render();
        g_dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        g_dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        g_dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, D3DCOLOR_RGBA(17, 19, 24, 255), 1.0f, 0);
        g_dev->BeginScene();
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        g_dev->EndScene();
        g_dev->Present(nullptr, nullptr, nullptr, nullptr);
        Sleep(8);
    }
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    if (g_dev) g_dev->Release();
    if (g_d3d) g_d3d->Release();
    return 0;
}

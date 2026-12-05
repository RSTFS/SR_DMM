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
#include "../shared/dm_registry.h"
#include "../shared/dm_ui.h"
#include "../core/dm_text.h"    // dm::text::Utf8Of（与 dm_diag 共用一份宽转 UTF-8）
#include "../core/dm_build.h"
#include "../core/dm_license.h"
#include "../core/dm_crc.h"
#include "../core/dm_guard.h"   // DMM_VERSION_STR / DMM_BUILD_TIME
#include "../core/dm_build.h"   // 构建标识（verify 版本标记门禁依赖 exe 内嵌该串）
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "dwmapi.lib")
#include <dwmapi.h>
#include <shobjidl.h>

static void AttachShm();
static const char* RunDir();

// \u5ba1\u67e5 M4\uff1a\u4ece\u6587\u4ef6\u76f4\u63a5\u8bfb Manifest \u72b6\u6001\uff08\u4e0d\u6539\u5171\u4eab\u5185\u5b58\u534f\u8bae\uff09
struct ManifestInfo { bool exists; char ver[64]; char gen[64]; int fields; int methods; };
static ManifestInfo ReadManifestInfo() {
    ManifestInfo mi = { false, {0}, {0}, 0, 0 };
    char path[MAX_PATH] = { 0 };
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\SR_DMM.manifest", RunDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "r") != 0 || !f) return mi;
    mi.exists = true;
    char line[512];
    enum { S_NONE, S_META, S_FIELDS, S_METHODS } sec = S_NONE;
    while (fgets(line, sizeof(line), f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '[') {
            if (!strncmp(p, "[meta]", 6))         sec = S_META;
            else if (!strncmp(p, "[fields]", 8))  sec = S_FIELDS;
            else if (!strncmp(p, "[methods]", 9)) sec = S_METHODS;
            else                                  sec = S_NONE;
            continue;
        }
        if (*p == '#' || *p == '\n' || *p == '\r' || *p == 0) continue;
        if (sec == S_META) {
            if (!strncmp(p, "gameVersion=", 12)) {
                char* v = p + 12; char* e = v; while (*e && *e != '\r' && *e != '\n') ++e; *e = 0;
                _snprintf_s(mi.ver, sizeof(mi.ver), _TRUNCATE, "%s", v);
            } else if (!strncmp(p, "generatedAt=", 12)) {
                char* v = p + 12; char* e = v; while (*e && *e != '\r' && *e != '\n') ++e; *e = 0;
                _snprintf_s(mi.gen, sizeof(mi.gen), _TRUNCATE, "%s", v);
            }
        } else if (sec == S_FIELDS) {
            if (strchr(p, '=')) ++mi.fields;
        } else if (sec == S_METHODS) {
            if (strchr(p, '=')) ++mi.methods;
        }
    }
    fclose(f);
    return mi;
}


// 恢复通道：删掉崩溃计数与标记，让下一次注入回到可写状态
static void ClearCrashLatch() {
    char p[MAX_PATH] = { 0 };
    _snprintf_s(p, sizeof(p), _TRUNCATE, "%s\\_dmm_crash.cnt", RunDir());
    DeleteFileA(p);
    _snprintf_s(p, sizeof(p), _TRUNCATE, "%s\\_dmm_crash.flag", RunDir());
    DeleteFileA(p);
    _snprintf_s(p, sizeof(p), _TRUNCATE, "%s\\_dmm_crash.hard", RunDir());
    DeleteFileA(p);
    OutputDebugStringA("crash latch cleared\n");
}

static int swRealN = 0;
static DWORD g_targetPid = 0;   // 当前注入目标；共享内存名按它隔离
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")

// 游戏路径与本地 DLL 状态（状态页与注入器共用）
static wchar_t g_exeOverride[MAX_PATH] = { 0 };
static bool    g_dllOk = false;
static char    g_dbgClass[64] = { 0 };
static bool    g_uiOn[256] = { false };
static DWORD   g_restoreUntil = 0;   // 一键还原：on[107] 保持置位 800ms   // 实用功能开关（按 id 存）


// 每项的验证提示：预期日志 + 预期现象
struct VerifyHint { int id; const char* logs; const char* expect; };
static const VerifyHint kVerifyHints[] = {
    { 103, "D060", "视野变远，能看到更远的物体" },
    { 110, "D035", "商店价格显示 0，购买不扣币" },
    { 111, "D037", "购买/道具冷却立即好" },
    { 112, "D038", "投掷距离变远" },
    { 113, "D041a", "倒地后商店按钮仍可点" },
    { 114, "D060", "道具作用范围变大" },
    { 120, "D036", "射速明显加快（满级）" },
    { 121, "D036", "连续开火无间隔" },
    { 130, "D060", "移动明显变快" },
    { 131, "D060", "跳得更高、连跳更快" },
    { 132, "D042", "能爬陡坡、跨矮墙" },
    { 133, "D060", "转向灵敏" },
    { 135, "D061", "不掉血" },
    { 136, "BridgeLog", "见底后自动回满" },
    { 140, "D060", "开门/拆物变快" },
    { 142, "D040a", "开锁失败不罚时不掉血" },
    { 143, "D039", "不再弹出锁盘" },
    { 150, "D080", "按 R 向前位移" },
    { 151, "D080", "按 F1 加金币" },
};   // 调试写入类名（扫描结果可点击填充）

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
    if (g_exeOverride[0] && GetFileAttributesW(g_exeOverride) != INVALID_FILE_ATTRIBUTES) {
        wcsncpy(out, g_exeOverride, cap - 1); out[cap - 1] = 0; return true;
    }
    const wchar_t* c[] = {
        L"D:\\EF\\4399逃跑吧！少年\\game1\\dmmdzz.exe",
    };
    for (int i = 0; i < 3; ++i)
        if (GetFileAttributesW(c[i]) != INVALID_FILE_ATTRIBUTES) { wcsncpy(out, c[i], cap - 1); out[cap - 1] = 0; return true; }
    return false;
}
// 提升 SeDebugPrivilege（失败不致命，只是 OpenProcess 可能被拒）
// 本目录 SR_DMM.dll：存在 + MZ/PE 头正确即视为“可连接”
static bool ValidateLocalDll() {
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\SR_DMM.dll", RunDir());
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(h, nullptr), got = 0;
    char head[0x200] = { 0 };
    bool ok = false;
    if (size > 0x8000 && ReadFile(h, head, sizeof(head) - 1, &got, nullptr) && got > 0x100) {
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)head;
        if (dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0 && dos->e_lfanew < 0x180) {
            DWORD sig = *(DWORD*)(head + dos->e_lfanew);
            ok = (sig == IMAGE_NT_SIGNATURE);
        }
    }
    CloseHandle(h);
    return ok;
}

// 新式文件选择对话框（IFileOpenDialog）
static bool BrowseExe(wchar_t* out, int cap) {
    bool ok = false;
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) {
        COMDLG_FILTERSPEC filter[] = { { L"游戏可执行文件", L"*.exe" } };
        dlg->SetFileTypes(1, filter);
        if (SUCCEEDED(dlg->Show(nullptr))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                    wcsncpy(out, path, cap - 1); out[cap - 1] = 0; ok = true;
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    if (SUCCEEDED(hrInit)) CoUninitialize();
    return ok;
}

// 启动授权闸门：无许可证直接退；过期/损坏写说明并打开
// 代码段完整性：自身 .text 的 CRC 必须与发布时生成的 SR_DMM.crc 一致
// 文件缺失时只警告（避免部分解压导致误伤）；不一致则拒绝启动
static bool IntegrityGate() {
    char exe[MAX_PATH] = { 0 };
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    if (crc::VerifySigned(exe)) return true;

    char dir[MAX_PATH];
    _snprintf_s(dir, sizeof(dir), _TRUNCATE, "%s", exe);
    char* slash = strrchr(dir, '\\');
    if (slash) *slash = 0;
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\integrity.txt", dir);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") == 0 && f) {
        fprintf(f, "SR_DMM \u5b8c\u6574\u6027\u6821\u9a8c\u5931\u8d25\n\n");
        fprintf(f, "\u7a0b\u5e8f\u6587\u4ef6\u7684\u7b7e\u540d\u6216\u4ee3\u7801\u6bb5\u4e0d\u5339\u914d\uff0c\u8bf7\u91cd\u65b0\u89e3\u538b\u53d1\u5e03\u5305\u3002\n");
        fclose(f);
    }
    ShellExecuteA(nullptr, "open", path, nullptr, nullptr, SW_SHOWNORMAL);
    return false;
}

// 开发开关：同目录 dev.flag 存在时跳过反调试与自校验
static bool DevMode() {
    char p[MAX_PATH], dir[MAX_PATH] = { 0 };
    GetModuleFileNameA(nullptr, dir, MAX_PATH);
    char* s = strrchr(dir, '\\'); if (s) *s = 0;
    _snprintf_s(p, sizeof(p), _TRUNCATE, "%s\\dev.flag", dir);
    return guard::DevTokenValid(p);
}

// 反调试：发现调试器就退出
static bool DebugGate() {
    if (DevMode()) return true;
    if (!guard::DebuggerPresent()) { guard::SnapText(); return true; }
    char dir[MAX_PATH] = { 0 };
    GetModuleFileNameA(nullptr, dir, MAX_PATH);
    char* s = strrchr(dir, '\\'); if (s) *s = 0;
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\debug_detected.txt", dir);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") == 0 && f) {
        fprintf(f, "\u68c0\u6d4b\u5230\u8c03\u8bd5\u5668\uff0c\u7a0b\u5e8f\u5df2\u9000\u51fa\u3002\n");
        fclose(f);
    }
    return false;
}

static int LicGate() {
    lic::State st = lic::Current();
    if (st == lic::ST_VALID) return 1;

    if (st == lic::ST_NONE) return 0;   // 无凭证：静默退出

    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\license_status.txt", RunDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") == 0 && f) {
        fprintf(f, "SR_DMM 授权校验未通过\n\n");
        fprintf(f, "状态：%s\n", lic::StateText());
        if (lic::Expiry()[0]) fprintf(f, "到期日：%s\n", lic::Expiry());
        fprintf(f, "\n请联系作者续期或重新获取许可证。\n");
        fclose(f);
    }
    ShellExecuteA(nullptr, "open", path, nullptr, nullptr, SW_SHOWNORMAL);
    return 0;
}

static DWORD FindGamePid();

// 看门狗：游戏进程消失即复位状态（避免假"已注入"与残留数据）
static DWORD g_wdAt = 0;
static void WatchdogTick() {
    // 随机间隔（2~7 秒）检查，避免被按固定节奏定位绕过
    static DWORD g_guardNext = 0;
    DWORD tnow = GetTickCount();
    if (tnow < g_guardNext) return;
    g_guardNext = tnow + 2000 + (tnow % 5000);
    if (!DevMode() && (guard::TextChanged() || guard::DebuggerPresent())) {
        ExitProcess(0);   // 运行期被改/被调试：直接结束
    }
    DWORD now = GetTickCount();
    if (now - g_wdAt < 1000) return;
    g_wdAt = now;
    if (!g_injPid) return;
    if (FindGamePid() == 0) {
        g_injPid = 0;
        if (g_shm) { g_shm->ready = 0; g_shm->keysOk = 0; g_shm->pid = 0; if (g_shm->stage != 9) g_shm->stage = 0; }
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
    g_targetPid = 0;  // 待下面找到目标后设置
    if (Process32FirstW(s, &pe)) do {
        if (_wcsicmp(pe.szExeFile, L"dmmdzz.exe") == 0) { pid = pe.th32ProcessID; g_targetPid = pid; break; }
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
static void Toast2(const wchar_t* s);

// 注入前校验 DLL：签名 + .text CRC
static bool VerifyDllOrToast() {
    char dll[MAX_PATH];
    _snprintf_s(dll, sizeof(dll), _TRUNCATE, "%s\\SR_DMM.dll", RunDir());
    if (crc::VerifySigned(dll)) return true;
    Toast2(L"SR_DMM.dll 校验失败，拒绝注入");
    return false;
}

static void LaunchAndInject() {
    if (!VerifyDllOrToast()) return;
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
    g_targetPid = pid;
    AttachShm();          // 先建好按 pid 命名的映射，DLL 注入后直接同名打开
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
    if (!g_targetPid) { Log("shm: 尚未知目标 pid，延后挂接"); return; }
    wchar_t wname[64] = { 0 };
    DmmShmNameW(wname, 64, g_targetPid);
    g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(DmmShared), wname);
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
#define DMM_AS_FEAT(id, sec, label, unit, desc, slot, off, kind, lo, hi, def) { sec, label, unit, desc, id, (float)lo, (float)hi, (float)def },
static const Feat g_feat[] = { DMM_FEATURES(DMM_AS_FEAT) };
static const int FEAT_N = sizeof(g_feat) / sizeof(g_feat[0]);
static float g_val[FEAT_N];
static bool  g_on[FEAT_N];
static int   g_brmsMode = 1;
static int   g_offMove = 0, g_offBattle = 0, g_offLife = 0, g_offMax = 0;
static int   g_netLog    = 1;
static int   g_netHook   = 0;
static int   g_writeTrace = 0;
static int   g_mtHook = 1;
static int   g_winX = -1, g_winY = -1, g_winW = 1120, g_winH = 700;
static int   g_writeMode = 0;
static int   g_speedProbe = 0;
static int   g_fieldProbe = 0;
static int   g_uoDump = 0;      // 1=导出 UsableObject 字段   // 1=开启字段探针   // 1=开启速度探针（调试）   // 0=每帧强写 1=仅变化时写

// 所有需要持久化的标量设置都登记在这里（Load/Save 自动遍历）
struct Setting { const char* sec; const char* key; int def; int* val; };
static Setting g_settings[] = {
    { "settings", "brms",   1,   &g_brmsMode },
    { "settings", "netlog", 1,   &g_netLog },
    { "settings", "nethook",0,  &g_netHook },
    { "settings", "wtrace", 0,  &g_writeTrace },
    { "settings", "mthook", 1,  &g_mtHook },
    { "window",   "x",     -1,   &g_winX },
    { "window",   "y",     -1,   &g_winY },
    { "window",   "w",    900,   &g_winW },
    { "window",   "h",    640,   &g_winH },
    { "feature",  "write", 0,    &g_writeMode },
};
static const int SET_N = sizeof(g_settings) / sizeof(g_settings[0]);

static void SaveConfig();

// 一键关闭所有开关（DLL 会自动把字段写回基准值）
static void ResetAllToggles() {
    if (!g_shm) return;
    for (int i = 0; i < FEAT_N; ++i) g_on[i] = false;
    for (int i = 0; i < DMM_MAX_ID; ++i) g_shm->cmd.on[i] = 0;
    InterlockedIncrement(&g_shm->cmd.seq);
    SaveConfig();
}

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
static void CfgSanitize();   // 配置合法性校验（加载后统一调用）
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
    for (int id = 100; id <= 104; ++id) {
        _snprintf_s(key, sizeof(key), _TRUNCATE, "T%d", id);
        g_uiOn[id] = GetPrivateProfileIntA("toggles", key, 0, path) != 0;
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
    {
        char exe[MAX_PATH] = { 0 };
        GetPrivateProfileStringA("paths", "exe", "", exe, sizeof(exe), path);
        if (exe[0]) MultiByteToWideChar(CP_UTF8, 0, exe, -1, g_exeOverride, MAX_PATH);
    }
    CfgSanitize();
    {
        char info[64] = { 0 };
        lic::State st = lic::Load(RunDir(), info, sizeof(info));
        Log("license: %s (%s) exp=%s", lic::StateText(), info, lic::Expiry());
    }
    Log("config loaded (%s) brms=%d netlog=%d", path, g_brmsMode, g_netLog);
}
static DWORD g_cfgDirtyAt = 0;
static bool  g_cfgDirty = false;
static bool  g_cfgForceSave = false;   // 退出时绕过脏标记强制落盘

// 标记脏，由主循环去抖后真正落盘（避免拖动滑块时每帧写盘）
static void MarkConfigDirty() { g_cfgDirty = true; g_cfgDirtyAt = GetTickCount(); }

// 配置合法性校验：越界就拉回合法区间，偏移超出合理范围就归零
static void CfgSanitize() {
    for (int i = 0; i < FEAT_N; ++i) {
        if (g_val[i] < g_feat[i].lo) g_val[i] = g_feat[i].lo;
        if (g_val[i] > g_feat[i].hi) g_val[i] = g_feat[i].hi;
    }
    const int LIM = 0x400;
    if (g_offMove   < 0 || g_offMove   > LIM) g_offMove = 0;
    if (g_offBattle < 0 || g_offBattle > LIM) g_offBattle = 0;
    if (g_offLife   < 0 || g_offLife   > 0x80) g_offLife = 0;
    if (g_offMax    < 0 || g_offMax    > 0x80) g_offMax = 0;
}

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
    for (int id = 100; id <= 104; ++id) {
        _snprintf_s(key, sizeof(key), _TRUNCATE, "T%d", id);
        _snprintf_s(val, sizeof(val), _TRUNCATE, "%d", g_uiOn[id] ? 1 : 0);
        WritePrivateProfileStringA("toggles", key, val, tmp);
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
        WritePrivateProfileStringA("meta", "ver", "3", tmp);
        if (g_exeOverride[0]) {
            char exeU8[MAX_PATH * 3] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, g_exeOverride, -1, exeU8, sizeof(exeU8), nullptr, nullptr);
            WritePrivateProfileStringA("paths", "exe", exeU8, tmp);
        }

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

// 单个功能行（复选框 + 滑块/文字 + 状态点）

// 审查建议：动作带序号 + ACK，重试不会重复执行，超时给出“结果未知”
static bool SendAction(int id, int param, int timeoutMs) {
    if (!g_shm) return false;
    long seq = InterlockedIncrement(&g_shm->cmd.actionSeq);
    g_shm->cmd.actionParam = param;
    g_shm->cmd.actionId = id;
    DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < (DWORD)timeoutMs) {
        if (g_shm->cmd.ackSeq == seq) return g_shm->cmd.ackStatus == 1;
        Sleep(10);
    }
    return false;   // 超时：结果未知
}

static void DrawFeatureRow(int i, int rank, const ImVec4& secC) {
    (void)secC;
    static bool s_edit[F_COUNT] = { false };
    static bool s_focus[F_COUNT] = { false };
    const int need = FeatureMinTier(g_feat[i].id);
    const bool allowed = (rank >= need);
    ImGui::PushID(5000 + i);
    const float colX = ImGui::GetCursorPosX();
    if (!allowed) ImGui::BeginDisabled(true);
    bool on = g_on[i];
    if (ImGui::Checkbox(g_feat[i].name, &on) && allowed) SetFeat(i, on);
    if (!allowed) ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(g_feat[i].name);
        ImGui::Separator();
        ImGui::TextUnformatted(g_feat[i].desc);
        ImGui::TextDisabled("当前：%.2f%s   %s", g_val[i], g_feat[i].unit, g_on[i] ? "已开启" : "未开启");
        ImGui::EndTooltip();
    }
    ImGui::SameLine(0, 0); ImGui::SetCursorPosX(colX + 120);
    const bool kInteract = false;
    if (kInteract) {
        ImGui::TextDisabled("最短时间");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("无滑块：开启后压到游戏允许的最短时间");
    } else if (!s_edit[i]) {
        ImGui::SetNextItemWidth(120);
        char lbl[32]; _snprintf_s(lbl, sizeof(lbl), _TRUNCATE, "%s##f%d", g_feat[i].unit, i);
        const char* fmt = (g_feat[i].lo < 1.0f) ? "%.2f" : ((g_feat[i].hi > 10.0f) ? "%.0f" : "%.2f");
        if (ImGui::SliderFloat(lbl, &g_val[i], g_feat[i].lo, g_feat[i].hi, fmt)) { PushFeature(i); SaveConfig(); }
        if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { s_edit[i] = true; s_focus[i] = true; }
    } else {
        ImGui::SetNextItemWidth(120);
        if (s_focus[i]) { ImGui::SetKeyboardFocusHere(); s_focus[i] = false; }
        bool done = false;
        char il[24]; _snprintf_s(il, sizeof(il), _TRUNCATE, "##e%d", i);
        if (ImGui::InputFloat(il, &g_val[i], 0.0f, 0.0f, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) done = true;
        else if (ImGui::IsItemDeactivatedAfterEdit()) done = true;
        if (done) {
            if (g_val[i] < g_feat[i].lo) g_val[i] = g_feat[i].lo;
            if (g_val[i] > g_feat[i].hi) g_val[i] = g_feat[i].hi;
            PushFeature(i); SaveConfig(); s_edit[i] = false;
        }
    }
    if (g_shm) {
        const bool inMatch = (g_shm->cmd.inMatch != 0);
        const long stt = g_shm->cmd.featState[g_feat[i].id];
        ImGui::SameLine(0, 8);
        if (g_shm->cmd.featConflict[g_feat[i].id]) {
            ImGui::TextColored(ImVec4(0.95f,0.75f,0.30f,1.0f), "⚠");
            ImGui::SameLine(0, 4);
        }
        if (!inMatch) ImGui::TextColored(ImVec4(0.55f,0.55f,0.58f,1.0f), "○");
        else if (stt == 1) ImGui::TextColored(ImVec4(0.35f,0.80f,0.50f,1.0f), "●");
        else if (stt == 2) ImGui::TextColored(ImVec4(0.95f,0.45f,0.35f,1.0f), "●");
        else ImGui::TextColored(ImVec4(0.55f,0.55f,0.58f,1.0f), "○");
    }
    ImGui::PopID();
}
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
    // 每帧把本地开关/数值同步给 DLL（电平语义）。
    // 否则从 ini 恢复的勾选状态永远不会传到 DLL。
    if (g_shm) {
        for (int i = 0; i < FEAT_N; ++i) {
            g_shm->cmd.on[g_feat[i].id]  = g_on[i] ? 1 : 0;
            g_shm->cmd.val[g_feat[i].id] = (long)g_val[i];
        }
    }
    // 全量同步：所有开关（含以后新增的 id）一次性推给 DLL，避免"忘了加同步"这类问题
    if (g_shm) {
        for (int id = 0; id < DMM_MAX_ID; ++id) g_shm->cmd.on[id] = g_uiOn[id] ? 1 : 0;
        for (int i = 0; i < FEAT_N; ++i) g_shm->cmd.on[g_feat[i].id] = g_on[i] ? 1 : 0;
        g_shm->cmd.on[107] = (GetTickCount() < g_restoreUntil) ? 1 : 0;
    }
    if (g_shm) g_shm->cmd.writeMode = g_writeMode;
    if (g_shm) g_shm->cmd.on[200] = g_speedProbe;
    if (g_shm) g_shm->cmd.on[201] = g_fieldProbe;
    if (g_shm) g_shm->cmd.on[202] = g_uoDump;
    if (g_shm) g_shm->cmd.tierRank = (lic::Current() == lic::ST_VALID) ? lic::TierRank() : 1;
    ImGui::BeginChild("##topbar", ImVec2(0, 26), false, ImGuiWindowFlags_NoScrollbar);
        {
            const ImVec4 on(0.35f, 0.80f, 0.50f, 1.0f), off(0.52f, 0.54f, 0.58f, 1.0f);
            ImGui::TextColored(ImVec4(0.55f,0.58f,0.62f,1.0f), "SR_DMM v1.0");
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::Text("SR_DMM v1.0  (%s %s)", __DATE__, __TIME__);
                ImGui::Separator();
                ImGui::Text("授权：%s  到期：%s", lic::Tier(), lic::Expiry()[0] ? lic::Expiry() : "-");
                ImGui::Text("注入：%s   PID：%u", g_injPid ? "已注入" : "未注入", g_injPid);
                ImGui::Text("实例：%08X   密钥：%d", g_shm ? g_shm->selfAddr : 0, g_shm ? (int)g_shm->keysOk : 0);
                ImGui::Text("阶段：%u   开关：%d", g_shm ? g_shm->stage : 0, g_shm ? (int)g_shm->cmd.on[0] : 0);
                ImGui::EndTooltip();
            }
            ImGui::SameLine(0, 14);
            const bool lic  = (lic::Current() == lic::ST_VALID);
            const bool inj  = (g_injPid != 0);
            const bool inst = (g_shm && g_shm->ready);
            const bool keys = (g_shm && g_shm->keysOk);
            ImGui::TextColored(lic ? on : off,  "%s %s", lic ? "●" : "○", lic ? lic::Tier() : "未授权");
            ImGui::SameLine(0, 14);
            ImGui::TextColored(inj ? on : off,  "%s 注入", inj ? "●" : "○");
            ImGui::SameLine(0, 14);
            ImGui::TextColored(keys ? on : off, "%s 密钥", keys ? "●" : "○");
            ImGui::SameLine(0, 14);
            ImGui::TextColored(inst ? on : off, "%s 实例", inst ? "●" : "○");
            if (g_shm && g_shm->selfAddr) {
                ImGui::SameLine(0, 8);
                ImGui::TextDisabled("%08X", g_shm->selfAddr);
            }
            if (g_toast[0] && GetTickCount() < g_toastUntil) {
                float tw = ImGui::CalcTextSize(dm::text::Utf8Of(g_toast)).x;
                ImGui::SameLine(ImGui::GetContentRegionMax().x - tw);
                ImGui::TextUnformatted(dm::text::Utf8Of(g_toast));
            }
        }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    if (ImGui::BeginTabBar("##tabs")) {
        if (ImGui::BeginTabItem("状态")) {
            const ImVec4 okC(0.35f, 0.80f, 0.50f, 1.0f);
            const ImVec4 noC(0.55f, 0.55f, 0.58f, 1.0f);
            const ImVec4 badC(0.95f, 0.40f, 0.35f, 1.0f);
            const ImVec4 dim(0.62f, 0.64f, 0.68f, 1.0f);

            // 行内提示：鼠标悬停在刚绘制的元素上时弹出说明
            auto hint = [&](const char* text) { if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text); };
            auto line = [&](const char* label, bool ok, const char* on, const char* off, const char* tipTxt) {
                ImGui::TextColored(dim, "%s", label); hint(tipTxt);
                ImGui::SameLine(96);
                ImGui::TextColored(ok ? okC : noC, "%s", ok ? on : off); hint(tipTxt);
            };

            // ---- 授权 ----
            ImGui::Spacing();
            ImGui::TextColored(dim, "授权");
            ImGui::Separator();
            const bool licOk = (lic::Current() == lic::ST_VALID);
            ImGui::TextColored(dim, "状态"); hint("许可证验签与指纹校验结果");
            ImGui::SameLine(96);
            ImGui::TextColored(licOk ? okC : badC, "%s", lic::StateText());
            hint("许可证验签与指纹校验结果");
            ImGui::SameLine(0, 24);
            ImGui::TextColored(dim, "客户"); hint("许可证中的客户名");
            ImGui::SameLine(0, 6); ImGui::Text("%s", lic::Subject()[0] ? lic::Subject() : "-");
            hint("许可证中的客户名");
            ImGui::SameLine(0, 24);
            ImGui::TextColored(dim, "等级"); hint("功能等级：BASIC / PRO / RS");
            ImGui::SameLine(0, 6); ImGui::Text("%s", lic::Tier());
            hint("功能等级：BASIC / PRO / RS");

            ImGui::TextColored(dim, "到期"); hint("授权有效期");
            ImGui::SameLine(96);
            int dl = lic::DaysLeft();
            if (lic::Expiry()[0] && strcmp(lic::Expiry(), "9999-12-31") == 0) {
                ImGui::TextColored(okC, "永久");
            } else if (lic::Expiry()[0]) {
                ImVec4 dc = dl < 0 ? badC : (dl < 7 ? ImVec4(0.95f,0.75f,0.30f,1) : okC);
                ImGui::TextColored(dc, "%s（剩 %d 天）", lic::Expiry(), dl < 0 ? 0 : dl);
            } else {
                ImGui::TextColored(noC, "-");
            }
            hint("授权有效期");
            ImGui::SameLine(0, 24);
            ImGui::TextColored(dim, "绑定"); hint("指定：绑定设备指纹；无：不校验指纹");
            ImGui::SameLine(0, 6);
            const char* md = lic::Mode();
            const char* mdTxt = (!_stricmp(md, "specified")) ? "指定" : (!_stricmp(md, "none") ? "无" : "-");
            ImGui::Text("%s", mdTxt);
            hint("指定：绑定设备指纹；无：不校验指纹");
            ImGui::SameLine(0, 24);
            ImGui::TextColored(dim, "本机"); hint("本机 16 位设备指纹");
            ImGui::SameLine(0, 6);
            char mid[64] = { 0 }; lic::MachineId(mid, sizeof(mid));
            ImGui::TextDisabled("%s", mid);
            hint("本机 16 位设备指纹");

            // ---- 连接 ----
            ImGui::Spacing();
            ImGui::TextColored(dim, "连接");
            ImGui::Separator();
            g_dllOk = ValidateLocalDll();
            line("模块", g_dllOk, "已就绪", "缺少 SR_DMM.dll",
                 "检查程序目录下是否存在且通过签名校验的 SR_DMM.dll");
            line("注入", g_injPid != 0, "已注入", "未注入",
                 "是否已将 DLL 注入游戏进程");
            const bool keysParsed = (g_shm && g_shm->stage >= 3);
            line("密钥", keysParsed, "已解析", "未解析",
                 "KeyFactory 静态密钥表（EncFloat/EncBool 解码用）是否已读取");

            // ---- 阶段 ----
            ImGui::Spacing();
            ImGui::TextColored(dim, "阶段");
            ImGui::Separator();
            int st = g_shm ? (int)g_shm->stage : 0;
            const char* stName = "初始化";
            if (g_injPid == 0)      stName = "初始化";
            else if (st <= 1)       stName = "初始化";
            else if (st == 2)       stName = "解析模块";
            else if (st >= 3)       stName = "就绪";   // 密钥解析完成即就绪，不再等实例
            if (st == 9)            stName = "版本不匹配";
            ImGui::TextColored(dim, "进度"); hint("初始化阶段：初始化 → 解析模块 → 解析密钥 → 就绪");
            ImGui::SameLine(96);
            ImGui::TextColored(st >= 3 ? okC : ImVec4(0.80f, 0.82f, 0.86f, 1.0f), "%s", stName);
            hint("当前阶段名称");
            ImGui::TextColored(dim, "实例"); hint("PlayerController 实例地址，获取到说明对局内玩家对象可用");
            ImGui::SameLine(96);
            if (g_shm && g_shm->selfAddr) ImGui::Text("%08X", g_shm->selfAddr);
            else                          ImGui::TextColored(noC, "未获取");
            hint("PlayerController 实例地址，获取到说明对局内玩家对象可用");

            // ---- 游戏：路径 → 下一行初始化 ----
            ImGui::Spacing();
            ImGui::TextColored(dim, "游戏");
            ImGui::Separator();
            wchar_t exe[MAX_PATH] = { 0 };
            bool haveExe = FindGameExe(exe, MAX_PATH);
            ImGui::SetNextItemWidth(420.0f);
            ImGui::InputText("##gamepath", haveExe ? (char*)dm::text::Utf8Of(exe) : (char*)"未找到 dmmdzz.exe",
                             strlen(haveExe ? dm::text::Utf8Of(exe) : "未找到 dmmdzz.exe") + 1,
                             ImGuiInputTextFlags_ReadOnly);
            hint("当前将启动的游戏主程序路径");
            ImGui::SameLine(0, 8);
            if (ImGui::Button("浏览…", ImVec2(80, 0))) {
                wchar_t picked[MAX_PATH] = { 0 };
                if (BrowseExe(picked, MAX_PATH)) { wcscpy(g_exeOverride, picked); SaveConfig(); }
            }
            hint("手动选择 dmmdzz.exe");

            // 初始化按钮：放在游戏路径下一行
            if (ImGui::Button("初始化", ImVec2(110, 30))) LaunchAndInject();
            hint("启动游戏并注入 DLL（注入后切回游戏按键生效）");
            ImGui::SameLine(0, 12);
            if (!haveExe) ImGui::TextColored(badC, "请先选择游戏路径");
            else          ImGui::TextColored(dim, "就绪，可点击初始化");
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("功能")) {
            const ImVec4 secC(0.345f, 0.651f, 1.0f, 1.0f);
            const ImVec4 dim(0.62f, 0.64f, 0.68f, 1.0f);
            static bool g_edit[F_COUNT] = { false };
            static bool g_focus[F_COUNT] = { false };
            const int rank = lic::TierRank();

            ImGui::Spacing();
            ImGui::Spacing();
            ImGui::TextColored(secC, "开关"); ImGui::Separator();
            {
                // 审查 M3：开关表由 dm_registry.h 生成，不再手写
                struct SwRow { const char* label; const char* tip; int id; };
                static SwRow rows[dmm::kToggleN];
                static bool rowsInit = false;
                if (!rowsInit) {
                    rowsInit = true;
                    int k = 0;
                    for (int i = 0; i < dmm::kToggleN; ++i) {
                        const ToggleDef& t = dmm::kToggles[i];
                        if (t.page == FP_MAIN && t.id != 107) {   // 107 是按钮，不进开关表
                            rows[k].label = t.label; rows[k].tip = t.desc; rows[k].id = t.id; ++k;
                        }
                    }
                    swRealN = k;
                }
                if (ImGui::BeginTable("##sw", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_PadOuterX)) {
                    ImGui::TableSetupColumn("c0", ImGuiTableColumnFlags_WidthFixed, 200);
                    ImGui::TableSetupColumn("c1", ImGuiTableColumnFlags_WidthFixed, 320);
                    ImGui::TableSetupColumn("c2", ImGuiTableColumnFlags_WidthFixed, 30);
                    const int swN = swRealN;
                    for (int r = 0; r < swN; ++r) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        bool v = g_uiOn[rows[r].id];
                        if (ImGui::Checkbox(rows[r].label, &v)) {
                            g_uiOn[rows[r].id] = v;
                            if (rows[r].id == 102 && v) g_uiOn[103] = false;
                            if (rows[r].id == 103 && v) g_uiOn[102] = false;
                            SaveConfig();
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", rows[r].tip);
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("%s", rows[r].tip);
                        ImGui::TableNextColumn();
                        if (g_shm) {
                            long st = g_shm->cmd.featState[rows[r].id];
                            if (st == 1) ImGui::TextColored(ImVec4(0.35f,0.80f,0.50f,1.0f), "●");
                            else if (st == 2) ImGui::TextColored(ImVec4(0.95f,0.45f,0.35f,1.0f), "●");
                            else ImGui::TextColored(ImVec4(0.55f,0.55f,0.58f,1.0f), "○");
                        }
                    }
                    ImGui::EndTable();
                }
            }

            static const struct { const char* title; int n; int ids[8]; } kSect[] = {
                { "人物", 5, { F_MOVE_FAST, F_SUPER_JUMP, F_JUMP_INTERVAL, F_SPEED_UP, F_DYING_MOVE } },
                { "对战", 2, { F_REBORN_SPEED, F_STORE_CD } },
            };
            const int kSectN = (int)(sizeof(kSect) / sizeof(kSect[0]));

            for (int si = 0; si < kSectN; ++si) {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.62f,0.66f,0.72f,1.0f), "%s", kSect[si].title);
                ImGui::Separator();
                char tid[24]; _snprintf_s(tid, sizeof(tid), _TRUNCATE, "##sec%d", si);
                if (!ImGui::BeginTable(tid, 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_PadOuterX)) continue;
                ImGui::TableSetupColumn("c0", ImGuiTableColumnFlags_WidthFixed, 330);
                ImGui::TableSetupColumn("c1", ImGuiTableColumnFlags_WidthFixed, 330);
                ImGui::TableSetupColumn("c2", ImGuiTableColumnFlags_WidthFixed, 330);
                for (int k = 0; k < kSect[si].n; ++k) {
                    int i = -1;
                    for (int t = 0; t < FEAT_N; ++t) if (g_feat[t].id == kSect[si].ids[k]) { i = t; break; }
                    if (i < 0) continue;
                    if ((k % 3) == 0) ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    DrawFeatureRow(i, rank, secC);
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();        }

        if (ImGui::BeginTabItem("设置")) {
            const ImVec4 secC(0.345f, 0.651f, 1.0f, 1.0f);
            ImGui::Spacing();
            ImGui::TextColored(secC, "常规"); ImGui::Separator();
            if (ImGui::Button("保存配置", ImVec2(130, 28))) { SaveConfig(); Toast2(L"配置已保存"); }
            ImGui::SameLine(0, 10);
            if (ImGui::Button("打开运行目录", ImVec2(130, 28)))
                ShellExecuteA(nullptr, "open", RunDir(), nullptr, nullptr, SW_SHOWNORMAL);
            ImGui::SameLine(0, 10);
            if (ImGui::Button("清除崩溃计数", ImVec2(150, 30))) { ClearCrashLatch(); Toast2(L"已清除，下次注入重新判定"); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("DLL \u8fde\u7eed 3 \u6b21\u786c\u5d29\u6e83\u4f1a\u81ea\u52a8\u53ea\u8bfb\uff1b\u6b64\u6309\u94ae\u6e05\u96f6\u8ba1\u6570");
            ImGui::SameLine(0, 12);
            if (ImGui::Button("一键还原全部写入", ImVec2(170, 30))) g_restoreUntil = GetTickCount() + 800;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("把被我们改过的字段恢复为原值");
            ImGui::SameLine(0, 12);
            if (ImGui::Button("重置全部开关", ImVec2(130, 28))) {
                for (int i = 0; i < FEAT_N; ++i) { g_on[i] = false; PushFeature(i); }
                SaveConfig(); Toast2(L"已重置");
            }

            ImGui::Spacing();
            ImGui::Spacing();


            ImGui::Spacing();
            {
                bool low = (g_writeMode == 0);
                if (ImGui::Checkbox("\u4f4e\u4fe1\u53f7\u6a21\u5f0f\uff08\u4ec5\u5728\u88ab\u6539\u56de\u65f6\u5199\uff09", &low)) {
                    g_writeMode = low ? 0 : 1; SaveConfig();
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("\u5f00\uff1a\u6bcf\u5e27\u53ea\u8bfb\u4e0d\u5199\uff0c\u53d1\u73b0\u88ab\u6539\u56de\u624d\u8865\u5199\uff08\u5199\u5165\u6b21\u6570\u5927\u5e45\u4e0b\u964d\uff09\n\u5173\uff1a\u6bcf\u5e27\u5f3a\u5199\uff08\u6548\u679c\u6700\u5f3a\uff0c\u4fe1\u53f7\u6700\u5927\uff09");
                ImGui::SameLine(0, 12);
                ImGui::TextDisabled("\u5f53\u524d\uff1a%s", (g_writeMode == 0) ? "\u4ec5\u504f\u79bb\u65f6\u5199" : "\u6bcf\u5e27\u5f3a\u5199");
            }
            ImGui::Spacing();

            ImGui::TextColored(secC, "关于"); ImGui::Separator();
            ImGui::TextDisabled("SR_DMM   构建 %s %s", __DATE__, __TIME__);
            ImGui::TextDisabled("授权 %s   到期 %s", lic::Tier(), lic::Expiry()[0] ? lic::Expiry() : "-");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("实验")) {
            const ImVec4 secE(0.345f, 0.651f, 1.0f, 1.0f);
            ImGui::Spacing();
            ImGui::TextColored(secE, "指针层 hook"); ImGui::Separator();
            ImGui::TextDisabled("改 MethodInfo / vtable 里的函数指针，不碰被锁死的代码段。");
            ImGui::Spacing();
            for (int ti = 0; ti < dmm::kToggleN; ++ti) {
                const ToggleDef& t = dmm::kToggles[ti];
                if (t.page != FP_LAB) continue;
                bool v = g_uiOn[t.id];
                if (ImGui::Checkbox(t.label, &v)) { g_uiOn[t.id] = v; SaveConfig(); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", t.desc);
                ImGui::SameLine(0, 20);
                ImGui::TextDisabled("%s", t.kind == FK_HOOK ? "指针 hook" : (t.kind == FK_PROBE ? "诊断" : ""));
            }
            if (false) {
                bool qp = g_uiOn[112];
                if (ImGui::Checkbox("完美出锁（指针层）", &qp)) { g_uiOn[112] = qp; SaveConfig(); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("强制 QTE 结果为 Perfect");
                ImGui::SameLine(0, 20);
                ImGui::TextDisabled("日志 D053b / D053c / D053d");
            }
            ImGui::Spacing();
            ImGui::TextColored(secE, "诊断"); ImGui::Separator();
            {
                bool mi = g_uiOn[109];
                if (ImGui::Checkbox("MethodInfo 探针", &mi)) { g_uiOn[109] = mi; SaveConfig(); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("输出 MethodInfo 页属性与前几个指针");
                ImGui::SameLine(0, 20);
                ImGui::TextDisabled("日志 D053a");
            }
            {
                bool mp = g_uiOn[113];
                if (ImGui::Checkbox("模块可写性探测", &mp)) { g_uiOn[113] = mp; SaveConfig(); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("打印各模块 .text 的页属性");
                ImGui::SameLine(0, 20);
                ImGui::TextDisabled("日志 D054a");
            }
            ImGui::Spacing();
            ImGui::TextDisabled("已知：GameAssembly 代码段为 MEM_MAPPED + SEC_NO_CHANGE，无法改字节；");
            ImGui::TextDisabled("其它模块（UnityPlayer/d3d/dxgi/ws2_32）为 MEM_IMAGE，可改。");
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("调试")) {
            const ImVec4 secC2(0.345f, 0.651f, 1.0f, 1.0f);
            ImGui::Spacing();
            ImGui::TextColored(secC2, "导出"); ImGui::Separator();
            if (ImGui::Button("导出诊断表", ImVec2(150, 30))) {
                char path[MAX_PATH];
                _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\diag_features.txt", RunDir());
                FILE* f = nullptr;
                if (fopen_s(&f, path, "w") == 0 && f) {
                    fprintf(f, "id\t\u5f00\t\u72b6\u6001\t\u8bfb\u56de\t\u51b2\u7a81\n");
                    for (int i = 0; i < FEAT_N; ++i) {
                        int id = g_feat[i].id;
                        long st = g_shm ? g_shm->cmd.featState[id] : 0;
                        long rb = g_shm ? g_shm->cmd.featReadX100[id] : 0;
                        long cf = g_shm ? g_shm->cmd.featConflict[id] : 0;
                        const char* stn = (st == 1) ? "\u751f\u6548" : (st == 2) ? "\u8bfb\u56de\u4e0d\u7b26" : "\u672a\u5f00";
                        fprintf(f, "%d\t%d\t%s\t%.2f\t%d\n", id, g_on[i] ? 1 : 0, stn, rb / 100.0, (int)cf);
                    }
                    fclose(f);
                    ShellExecuteA(nullptr, "open", path, nullptr, nullptr, SW_SHOWNORMAL);
                }
            }

            ImGui::Spacing();
            ImGui::TextColored(secC2, "反作弊阈值（只读）"); ImGui::Separator();
            if (!g_shm || !g_shm->cmd.antiCheatValid) {
                ImGui::TextDisabled("尚未读到 AntiCheatingSetting（需进入对局）");
            } else {
                static const char* kAcName[16] = {
                    "远程距离", "手雷距离", "医疗包距离", "近战距离",
                    "射速冷却", "弹匣下限", "交互距离", "补弹增量",
                    "弹匣上限", "结算残留", "视野阈值", "时长查询",
                    "同步时长", "查询校验", "额外值14", "额外值15" };
                if (ImGui::BeginTable("##ac", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
                    ImGui::TableSetupColumn("项目", ImGuiTableColumnFlags_WidthFixed, 120);
                    ImGui::TableSetupColumn("值", ImGuiTableColumnFlags_WidthFixed, 120);
                    ImGui::TableHeadersRow();
                    for (int i = 0; i < 16; ++i) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(kAcName[i]);
                        ImGui::TableNextColumn(); ImGui::TextDisabled("%.2f", g_shm->cmd.antiCheatX100[i] / 100.0);
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::Spacing();
            ImGui::TextColored(secC2, "探针"); ImGui::Separator();
            bool probe = g_speedProbe != 0;
            if (ImGui::Checkbox("速度探针（字段值 vs 实测位移）", &probe)) g_speedProbe = probe ? 1 : 0;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("每秒一行 D231：speed / 位置 / 位移");
            bool uod = g_uoDump != 0;
            if (ImGui::Checkbox("导出 UsableObject 字段（一次）", &uod)) g_uoDump = uod ? 1 : 0;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("把交互物的字段列表写进日志（D240），用于定位进度字段");
            bool fprobe = g_fieldProbe != 0;
            if (ImGui::Checkbox("字段探针（raw / idx / 解码值）", &fprobe)) g_fieldProbe = fprobe ? 1 : 0;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("每 2 秒打印可疑字段的原始内存（D232），用于判断字段错位");
            ImGui::Spacing();
            ImGui::TextColored(secC2, "扫描"); ImGui::Separator();
            if (ImGui::Button("扫描 Lock/Vault 对象", ImVec2(180, 30))) {
                if (g_shm) { if (SendAction(2001, 0, 4000)) Toast2(L"扫描已提交"); else Toast2(L"扫描未确认（超时）"); }
                else Toast2(L"DLL 未连接");
            }
            ImGui::SameLine();
            ImGui::TextDisabled("生成 scan_objects.txt（类名 + 实例数）");

            if (ImGui::Button("写入自检", ImVec2(120, 0))) {
                if (g_shm) { if (SendAction(2005, 0, 15000)) Toast2(L"自检已完成"); else Toast2(L"自检未确认（超时）"); }
                else Toast2(L"DLL 未连接");
            }
            ImGui::SameLine();
            ImGui::TextDisabled("逐项试写→读回→还原，日志 D060v");
            if (g_shm && (g_shm->selfTestPass || g_shm->selfTestFail)) {
                ImGui::SameLine();
                ImGui::TextColored(g_shm->selfTestFail ? ImVec4(0.95f,0.75f,0.30f,1.0f) : ImVec4(0.35f,0.80f,0.50f,1.0f),
                                   "上次自检: PASS %ld / FAIL %ld", g_shm->selfTestPass, g_shm->selfTestFail);
            }

            ImGui::Spacing();
            static char kw[32] = { 0 };
            ImGui::SetNextItemWidth(180);
            ImGui::InputTextWithHint("##kw", "关键字（空=默认 6 类）", kw, sizeof(kw));
            ImGui::SameLine();
            if (ImGui::Button("按关键字扫描", ImVec2(130, 0))) {
                if (g_shm) {
                    lstrcpynA(g_shm->scanKeyword, kw, sizeof(g_shm->scanKeyword));
                    SendAction(2001, 0, 4000);
                    Toast2(L"扫描已提交");
                } else Toast2(L"DLL 未连接");
            }
            ImGui::SameLine();
            if (ImGui::Button("导出扫描结果", ImVec2(140, 0))) {
                if (g_shm && g_shm->scanText[0]) {
                    char path[MAX_PATH];
                    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\scan_objects.txt", RunDir());
                    FILE* f = nullptr;
                    if (fopen_s(&f, path, "w") == 0 && f) { fputs(g_shm->scanText, f); fclose(f);
                        ShellExecuteA(nullptr, "open", path, nullptr, nullptr, SW_SHOWNORMAL); }
                } else Toast2(L"尚无扫描结果");
            }

            ImGui::Spacing();
            ImGui::TextColored(secC2, "取证导出"); ImGui::Separator();
            if (ImGui::Button("导出 il2cpp 元数据", ImVec2(160, 30))) {
                if (g_shm) { if (SendAction(2006, 0, 15000)) Toast2(L"元数据已导出"); else Toast2(L"导出未确认（超时）"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("扫描游戏内存 0xFAB11BAF 魔数，落盘 il2cpp_meta_<pid>.dat\n供 Il2CppDumper 再生成 dump.cs（游戏更新后重抓元数据用）");
            ImGui::SameLine();
            if (ImGui::Button("导出 BRMS 映像", ImVec2(140, 30))) {
                if (g_shm) { if (SendAction(2007, 0, 15000)) Toast2(L"BRMS 已导出"); else Toast2(L"导出未确认（超时）"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("BRMS.dll 各节落盘 brms_dump_<pid>.bin（只读取证）");
            ImGui::SameLine();
            if (ImGui::Button("导出玩家字段表", ImVec2(140, 30))) {
                if (g_shm) { if (SendAction(2008, 0, 15000)) Toast2(L"字段表已导出"); else Toast2(L"导出未确认（超时）"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("PlayerController/LocalPlayer 字段表 + 子对象探测\nfields_*.txt / probe_subobjects.txt");
            ImGui::TextDisabled("取证指令需 DLL 同目录 debug.flag；文件落在运行目录");

            ImGui::Spacing();
            ImGui::TextColored(secC2, "调试写入"); ImGui::Separator();
            char* dcls = g_dbgClass;
            static int  doff = 0;
            static float dval = 0.0f;
            ImGui::SetNextItemWidth(200); ImGui::InputTextWithHint("##dcls", "類名", g_dbgClass, sizeof(g_dbgClass));
            ImGui::SameLine(); ImGui::SetNextItemWidth(90);
            ImGui::InputInt("##doff", &doff, 0, 0, ImGuiInputTextFlags_CharsHexadecimal);
            ImGui::SameLine(); ImGui::SetNextItemWidth(90);
            ImGui::InputFloat("##dval", &dval, 0.0f, 0.0f, "%.2f");
            ImGui::SameLine();
            if (ImGui::Button("写入", ImVec2(80, 0))) {
                if (g_shm) {
                    lstrcpynA(g_shm->dbgClass, g_dbgClass, sizeof(g_shm->dbgClass));
                    g_shm->dbgOffset = doff;
                    g_shm->dbgValueX100 = (long)(dval * 100.0f);
                    SendAction(2002, (int)dval, 4000);
                    Toast2(L"已发送写入指令");
                } else Toast2(L"DLL 未连接");
            }
            ImGui::SameLine();
            if (ImGui::Button("读取", ImVec2(80, 0))) {
                if (g_shm) {
                    lstrcpynA(g_shm->dbgClass, g_dbgClass, sizeof(g_shm->dbgClass));
                    g_shm->dbgOffset = doff;
                    SendAction(2003, 0, 4000);
                    Toast2(L"已发送读取指令");
                } else Toast2(L"DLL 未连接");
            }
            if (g_shm) {
                ImGui::SameLine();
                ImGui::TextDisabled("上次读取: %.2f", (float)g_shm->dbgReadX100 / 100.0f);
            }

            ImGui::Spacing();
            ImGui::TextColored(secC2, "扫描结果"); ImGui::Separator();
            ImGui::BeginChild("##scanres", ImVec2(0, 220), true, ImGuiWindowFlags_HorizontalScrollbar);
            if (g_shm && g_shm->scanText[0]) {
                char buf[4096];
                lstrcpynA(buf, g_shm->scanText, sizeof(buf));
                char* ctx = nullptr;
                for (char* line = strtok_s(buf, "\n", &ctx); line; line = strtok_s(nullptr, "\n", &ctx)) {
                    if (line[0] == ' ') { ImGui::TextDisabled("%s", line); continue; }
                    const char* eq = strstr(line, " = ");
                    if (eq) {
                        char name[64] = { 0 };
                        size_t n = (size_t)(eq - line);
                        if (n >= sizeof(name)) n = sizeof(name) - 1;
                        memcpy(name, line, n);
                        if (ImGui::Selectable(line)) lstrcpynA(g_dbgClass, name, sizeof(g_dbgClass));
                    } else {
                        ImGui::TextUnformatted(line);
                    }
                }
            } else {
                ImGui::TextDisabled("尚无结果（先进对局再扫描）");
            }
            ImGui::EndChild();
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

            {
                bool low = (g_writeMode == 0);
                if (ImGui::Checkbox("\u4f4e\u4fe1\u53f7\u6a21\u5f0f\uff08\u4ec5\u88ab\u6539\u56de\u65f6\u8865\u5199\uff09", &low)) { g_writeMode = low ? 0 : 1; SaveConfig(); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("\u5f00\uff1a\u6bcf\u5e27\u53ea\u8bfb\uff0c\u88ab\u6539\u56de\u624d\u8865\u5199\uff1b\u5173\uff1a\u6bcf\u5e27\u5f3a\u5199");
                ImGui::SameLine(0, 12);
                ImGui::TextDisabled("\u5f53\u524d\uff1a%s", (g_writeMode == 0) ? "\u4ec5\u504f\u79bb\u65f6" : "\u6bcf\u5e27\u5f3a\u5199");
            }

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
                if (g_shm) { g_shm->cmd.netLog = g_netLog; g_shm->cmd.netHook = g_netHook; g_shm->cmd.writeTrace = g_writeTrace; g_shm->cmd.mtHook = g_mtHook; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("在日志页显示 send/WSASend/sendto 等调用的大小与前 8 字节");

            ImGui::Spacing(); ImGui::Spacing();
            ImGui::Spacing(); ImGui::Spacing();
            ImGui::Spacing(); ImGui::Spacing();
            ImGui::Spacing(); ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "路径与文件");
            ImGui::Separator();
            ImGui::TextDisabled("版本   %s  built %s", DMM_VERSION_STR, DMM_BUILD_TIME);
            ImGui::TextDisabled("配置   %s\\SR_DMM.ini", RunDir());
            ImGui::TextDisabled("日志   %s\\SR_DMM.log", RunDir());
                        if (ImGui::IsItemHovered())
                ImGui::SetTooltip("直接调用游戏方法 PlayerController.Jump()\n验证\"调方法\"链路是否可用（不写任何偏移）");
            ImGui::SameLine();
                        if (ImGui::IsItemHovered())
                ImGui::SetTooltip("只验证指针链与字段可读性，不写任何内存（推荐）");
            ImGui::SameLine();
                        if (ImGui::IsItemHovered())
                ImGui::SetTooltip("逐个功能试写 5% 后读回并还原\n结果在顶栏提示 + SR_DMM.log");
            ImGui::SameLine();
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



int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    SetProcessDPIAware();
    InitLog();
    EnableDebugPrivilege();
    for (int i = 0; i < FEAT_N; ++i) { g_val[i] = g_feat[i].def; g_on[i] = false; }
    LoadConfig();
    if (!IntegrityGate()) return 0;   // 文件被改过：直接退出
    if (!DebugGate())     return 0;   // 检测到调试器：直接退出
    if (!LicGate()) return 0;        // 无授权：直接退出
    AttachShm();          // 先读一次兜底默认值，再挂共享内存（LoadConfig 只需一次）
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
    g_hwnd = CreateWindowExW(0, L"SRDMM", L"SR_DMM", (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX),
        g_winX >= 0 ? g_winX : (GetSystemMetrics(SM_CXSCREEN) - 1120) / 2,
        g_winY >= 0 ? g_winY : (GetSystemMetrics(SM_CYSCREEN) - 700) / 2,
        1120, 700, nullptr, nullptr, inst, nullptr);   // 固定 900x660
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

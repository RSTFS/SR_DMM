// dm_entry.cpp - 注入件主流程（指针模式，不调用任何 il2cpp API）
// ---------------------------------------------------------------------------
// 文件导航（按出现顺序；新增代码请放到对应区块内，不要插队）
//   [外部] dm_bridge.cpp   共享内存桥 BridgeInit / BridgeLog / BridgePoll / BridgePublish / SetStage / OutDir
//   [外部] dm_probe.cpp   导出 DumpBrms / DumpIl2cppMetadata / DoDumpFields / ProbeRuntimeObjects
//   [外部] dm_hook.cpp     网络钩子 InstallNetHooks / PatchIatOf / InstallBrmsResolveHooks / ProbeBrmsImports
//   [外部] dm_feature.cpp     功能表 / ApplyFeatures / 自检 / 校准 / 自动扫描探针（真正写内存的那一层）
//   1. 反检测           PEB 摘链 / HideCurrentThread / 改名 / 擦 PE 头
//   2. 设置线程          SettingsThread（GUI 命令 → 导出/自检/开关）
//   3. 主线程调度        Hook_PeekMessageW / 窗口子类化 + SetTimer / PinSelf
//   4. Worker 主循环     解析 → 阶段机 → 命令轮询 → 发布状态
//   5. DllMain          进程附加/分离
// 拆分进度见 docs/ROADMAP.md P1；技术债见 docs/MAINTENANCE.md §五
// ---------------------------------------------------------------------------
#include "dm_ptr.h"
#include "dm_il2cpp.h"
#include "dm_fieldmap.h"
#include "dm_motion.h"
#include "dm_bridge.h"           // 共享内存桥（g_shm / BridgeLog / OutDir / SetStage …）
#include "dm_probe.h"          // 导出与探测（DumpBrms / DoDumpFields / ProbeRuntimeObjects …）
#include "dm_hook.h"
#include "dm_feature.h"
#include "../core/dm_diag.h"
#include "../core/dm_enc.h"
#include "../core/dm_build.h"    // DMM_VERSION_STR / DMM_BUILD_TIME
#include "../shared/dm_shared.h"
#include <winternl.h>
#include <stdio.h>
#include <share.h>
#include <string.h>
#include <intrin.h>
#include <tlhelp32.h>

// ---------------------------------------------------------------------------
// 运行期共享状态（g_paused / g_mtEnabled / g_mtAlive / PauseGuard）见 dm_bridge.h
// ---------------------------------------------------------------------------
static HWND     g_gameWnd = nullptr;
static UINT_PTR g_mtTimer = 0;
static WNDPROC  g_origWndProc = nullptr;
static long       g_lastSeq = 0;
static DWORD      g_lastPublish = 0;

// ---------------------------------------------------------------------------
// PEB 摘链（隐藏模块；DM_UNLINK_PEB=1 才启用）
// ---------------------------------------------------------------------------
struct DmmLdrEntry {
    LIST_ENTRY InLoadOrderLinks, InMemoryOrderLinks, InInitializationOrderLinks;
    void* DllBase;
};
struct DmmPebLdrData {
    uint32_t Length; uint8_t Initialized; uint8_t _pad[3];
    void* SsHandle;
    LIST_ENTRY InLoadOrderModuleList, InMemoryOrderModuleList, InInitializationOrderModuleList;
};
struct DmmPeb {
    uint8_t InheritedAddressSpace, ReadImageFileExecOptions, BeingDebugged, _pad0;
    void* Mutant, *ImageBaseAddress;
    DmmPebLdrData* Ldr;
};

static void UnlinkSelfFromPeb() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)&UnlinkSelfFromPeb, &self)) return;
    DmmPeb* peb = (DmmPeb*)__readfsdword(0x30);
    if (!peb || !peb->Ldr) return;
    LIST_ENTRY* head = &peb->Ldr->InLoadOrderModuleList;
    int guard = 0;
    for (LIST_ENTRY* e = head->Flink; e != head && guard < 1024; e = e->Flink, ++guard) {
        DmmLdrEntry* mod = (DmmLdrEntry*)((uint8_t*)e - offsetof(DmmLdrEntry, InLoadOrderLinks));
        if (mod->DllBase == (void*)self) {
            mod->InLoadOrderLinks.Blink->Flink = mod->InLoadOrderLinks.Flink;
            mod->InLoadOrderLinks.Flink->Blink = mod->InLoadOrderLinks.Blink;
            mod->InMemoryOrderLinks.Blink->Flink = mod->InMemoryOrderLinks.Flink;
            mod->InMemoryOrderLinks.Flink->Blink = mod->InMemoryOrderLinks.Blink;
            mod->InInitializationOrderLinks.Blink->Flink = mod->InInitializationOrderLinks.Flink;
            mod->InInitializationOrderLinks.Flink->Blink = mod->InInitializationOrderLinks.Blink;
            diag::DLOGI("D120", "PEB unlinked self=%p", diag::MaskAddr(self));
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// 基础工具
// ---------------------------------------------------------------------------
typedef NTSTATUS (WINAPI* PNT_SIT)(HANDLE, ULONG, PVOID, ULONG);
#ifndef ThreadHideFromDebugger
#define ThreadHideFromDebugger 17
#endif

static void HideCurrentThread() {
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    if (!nt) return;
    PNT_SIT f = (PNT_SIT)GetProcAddress(nt, "NtSetInformationThread");
    if (f) f(GetCurrentThread(), ThreadHideFromDebugger, nullptr, 0);
}

// PEB 里把本模块名改成系统库名（不摘链，避免 loader 不一致）
static void SpoofModuleName(const wchar_t* fake) {
    DmmPeb* peb = (DmmPeb*)__readfsdword(0x30);
    if (!peb || !peb->Ldr) return;
    HMODULE self = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)&SpoofModuleName, &self)) return;
    struct LdrFull {
        LIST_ENTRY a, b, cc;
        void* DllBase; void* EntryPoint; ULONG SizeOfImage;
        UNICODE_STRING FullDllName, BaseDllName;
    };
    LIST_ENTRY* head = &peb->Ldr->InLoadOrderModuleList;
    int guard = 0;
    for (LIST_ENTRY* e = head->Flink; e != head && guard < 1024; e = e->Flink, ++guard) {
        LdrFull* mod = (LdrFull*)((uint8_t*)e - offsetof(LdrFull, a));
        if (mod->DllBase != (void*)self) continue;
        static wchar_t buf[64];
        wcsncpy(buf, fake, 63); buf[63] = 0;
        mod->BaseDllName.Buffer = buf;
        mod->BaseDllName.Length = (USHORT)(wcslen(buf) * 2);
        mod->BaseDllName.MaximumLength = (USHORT)((wcslen(buf) + 1) * 2);
        mod->FullDllName = mod->BaseDllName;
        diag::DLOGI("D130", "模块名伪装 -> %ls", buf);
        return;
    }
}

static void WipeHeaders() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)&WipeHeaders, &self)) return;
    DWORD old = 0;
    if (VirtualProtect(self, 0x1000, PAGE_READWRITE, &old)) {
        memset(self, 0, 0x1000);
        VirtualProtect(self, 0x1000, old, &old);
        diag::DLOGI("D131", "PE 头已擦除");
    }
}

// ---------------------------------------------------------------------------
// 热键线程（独立于 Worker 状态）
// ---------------------------------------------------------------------------
static volatile int g_dumpBrmsReq = 0, g_dumpMetaReq = 0;

static void DumpIl2cppMethods();

static DWORD WINAPI SettingsThread(LPVOID) {
    int lastMode = -1;
    for (;;) {
        if (g_shm) {
            if (g_shm->cmd.quit) {
                // GUI 退出：还原窗口、停定时器、置确认位，之后彻底不碰共享内存
                if (g_mtTimer && g_gameWnd) KillTimer(g_gameWnd, g_mtTimer);
                g_mtTimer = 0;
                if (g_origWndProc && g_gameWnd) {
                    SetWindowLongPtrW(g_gameWnd, GWLP_WNDPROC, (LONG_PTR)g_origWndProc);
                    g_origWndProc = nullptr;
                }
                InterlockedExchange(&g_mtAlive, 0);
                g_shm->dllDetached = 1;
                diag::DLOGI("D280", "收到退出请求，已还原窗口并脱离共享内存");
                return 0;
            }
            // 共享内存布局/版本不匹配：只保留退出与只读诊断，任何"会写游戏内存"的命令一律不执行
            if (g_readOnly) {
                g_writeTrace = (int)g_shm->cmd.writeTrace;
                g_mtEnabled = 0;
                if (TakeFlag(&g_shm->cmd.wantSelfTest)) BridgeLog("ERR 只读模式：自检/校准已拒绝");
                if (TakeFlag(&g_shm->cmd.wantCalib))    BridgeLog("ERR 只读模式：自检/校准已拒绝");
                Sleep(200);
                continue;
            }
            // 界面请求：导出
            // 导出类脉冲统一由 Worker 用 TakeFlag 原子取走（此处不再消费，避免并发写同一文件）
            if (g_shm->cmd.wantCalib)      { g_shm->cmd.wantCalib = 0; AutoCalibrate(); }
            if (g_shm->cmd.wantIl2cpp)    { g_shm->cmd.wantIl2cpp = 0; DumpIl2cppMethods(); }
            if (g_shm->cmd.wantBrmsImp) { g_shm->cmd.wantBrmsImp = 0; ProbeBrmsImports(); }
            g_writeTrace = (int)g_shm->cmd.writeTrace;
            g_mtEnabled = g_shm->cmd.mtHook ? 1 : 0;
            if (g_shm->cmd.wantSelfTest)   { int m = (int)g_shm->cmd.wantSelfTest; g_shm->cmd.wantSelfTest = 0; SelfTestFeatures(m == 2); }
            if (g_shm->cmd.wantScanVision) {
                g_shm->cmd.wantScanVision = 0;
                char fp[MAX_PATH];
                const char* kws[] = { "FogView", "MiniMap", "Vision", "Visible" };
                int total = 0;
                for (int i = 0; i < 4; ++i) {
                    _snprintf_s(fp, sizeof(fp), _TRUNCATE, "%s\\scan_%s.txt", OutDir(), kws[i]);
                    if (ptrmode::DumpKeywordObjects(kws[i], fp)) ++total;
                }
                BridgeLog(total ? "OK 视野组件扫描完成（scan_*.txt）" : "ERR 未找到视野组件");
            }

            // 设置：BRMS 上报模式
            g_netLog = (int)g_shm->cmd.netLog;
            int mode = (int)g_shm->cmd.brmsMode;
            if (mode != lastMode) {
                lastMode = mode;
                g_blockReport = (mode == 2) ? 1 : 0;
                if (mode == 0) BridgeLog("BRMS 上报: 不干预");
                else if (mode == 1) BridgeLog("BRMS 上报: 仅记录");
                else BridgeLog("BRMS 上报: 已拦截");
            }
        }
        Sleep(60);
    }
}

// ---------------------------------------------------------------------------
// il2cpp 自检：解析 API → 找 PlayerController → 列出方法清单（只读）
// ---------------------------------------------------------------------------
static void DumpIl2cppMethods() {
    int n = il2::Init();
    BridgeLog("il2cpp API %d/11", n);
    if (!il2::Ready()) { BridgeLog("ERR il2cpp 不完整"); return; }

    const char* classes[][2] = {
        { "", "PlayerController" },
        { "", "MovementProperties" },
        { "", "ViewProperties" },
        { "", "BattleProperties" },
        { "", "TalentProperties" },
        { "", "KeyFactory" },
    };
    int done = 0;
    char path[MAX_PATH];
    static char setters[8192];

    for (int i = 0; i < 6; ++i) {
        void* k = il2::FindClass(classes[i][0], classes[i][1]);
        if (!k) { BridgeLog("  %s: 未找到", classes[i][1]); continue; }
        _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\sig_%s.txt", OutDir(), classes[i][1]);
        int cnt = il2::DumpMethodsFull(k, path);
        {
            char fp2[MAX_PATH];
            _snprintf_s(fp2, sizeof(fp2), _TRUNCATE, "%s\\fields_%s.txt", OutDir(), classes[i][1]);
            int fc = il2::DumpFieldsFull(k, fp2);
            if (fc) BridgeLog("  %s: %d 个字段（含真实偏移）", classes[i][1], fc);
        }
        setters[0] = 0;
        int sc = il2::FindFloatSetters(k, setters, sizeof(setters));
        BridgeLog("  %s: %d 方法, %d 个 float-setter", classes[i][1], cnt, sc);
        if (sc) BridgeLog("    %s", setters);
        ++done;
    }
    BridgeLog(done ? "OK 签名导出完成（sig_*.txt）" : "ERR 未找到任何目标类");
}

// ---------------------------------------------------------------------------
// 主线程调度：把"写游戏内存"从 Worker 线程搬到游戏主线程执行
// 原理：游戏每帧调用 PeekMessageW 泵消息，钩住它即可在主线程每帧执行一次
// 好处：1) 避免跨线程写入被同帧覆盖  2) 避免 Unity 线程亲和性问题
// ---------------------------------------------------------------------------
typedef BOOL (WINAPI* PFN_PeekMessageW)(LPMSG, HWND, UINT, UINT, UINT);

static PFN_PeekMessageW g_oPeekMessage = nullptr;
static volatile long g_mtTicks = 0;      // 主线程回调次数
static volatile long g_mtWrites = 0;     // 主线程实际执行的功能写入次数

static void MainThreadWork() {
    if (!g_shm) return;
    if (g_shm->cmd.quit) return;       // GUI 正在退出，不再动内存
    DmmCmd cmd = BridgePoll();
    // 一帧写崩就会带崩整个游戏；异常在这里吃掉，功能下一帧再来
    __try { ApplyFeatures(cmd); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static BOOL WINAPI Hook_PeekMessageW(LPMSG msg, HWND hwnd, UINT mn, UINT mx, UINT rm) {
    long t = InterlockedIncrement(&g_mtTicks);
    if ((t & 7) == 0 && g_mtEnabled) {           // 每 8 次做一次，降低对消息泵的侵入
        __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    return g_oPeekMessage ? g_oPeekMessage(msg, hwnd, mn, mx, rm) : FALSE;
}

static void InstallMainThreadHook() {
    int n = 0;
    HMODULE targets[3] = { GetModuleHandleA(nullptr),
                           GetModuleHandleA("UnityPlayer.dll"),
                           GetModuleHandleA("GameAssembly.dll") };
    for (int i = 0; i < 3; ++i) {
        if (!targets[i]) continue;
        n += PatchIatOf(targets[i], "user32.dll", "PeekMessageW", (void*)Hook_PeekMessageW, (void**)&g_oPeekMessage);
        n += PatchIatOf(targets[i], "USER32.dll", "PeekMessageW", (void*)Hook_PeekMessageW, (void**)&g_oPeekMessage);
    }
    diag::DLOGI("D270", "主线程钩子 %d 处", n);
    BridgeLog(n ? "OK 主线程调度已挂接（PeekMessageW）" : "ERR 主线程钩子未挂上（功能将退化为后台线程写入）");
}

// 钉住本 DLL：退出时若被卸载，IAT 里残留的函数指针会指向已释放内存，
// 表现为"关游戏卡死不响应"。GET_MODULE_HANDLE_EX_FLAG_PIN 让 DLL 不可卸载。
static void PinSelf() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       (LPCSTR)&PinSelf, &self);
}

// ---------------------------------------------------------------------------
// 主线程调度（无钩子版）：窗口子类化 + SetTimer
// 不修改任何代码段/IAT：SetWindowLongPtr 换掉游戏窗口的 WndProc，
// 再用 SetTimer 每 16ms 触发 WM_TIMER -> 回调天然运行在游戏主线程。
// 退出时还原 WndProc、KillTimer，不留痕迹。
// ---------------------------------------------------------------------------

struct FindWndCtx { DWORD pid; HWND hwnd; int area; };
static BOOL CALLBACK EnumWndProc(HWND h, LPARAM lp) {
    FindWndCtx* ctx = (FindWndCtx*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != ctx->pid) return TRUE;
    // Unity 主窗口类名固定；找不到就退回"最大可见顶层窗口"
    char cls[64] = { 0 };
    GetClassNameA(h, cls, sizeof(cls) - 1);
    if (strcmp(cls, "UnityWndClass") == 0) { ctx->hwnd = h; return FALSE; }
    RECT r; GetWindowRect(h, &r);
    int w = r.right - r.left, hh = r.bottom - r.top;
    if (IsWindowVisible(h) && w > 200 && hh > 150) {
        if (!ctx->hwnd || w * hh > ctx->area) { ctx->hwnd = h; ctx->area = w * hh; }
    }
    return TRUE;
}

static LRESULT CALLBACK MtWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TIMER && wp == g_mtTimer) {
        __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    if (msg == WM_CLOSE || msg == WM_DESTROY) {
        // 游戏要退出：先撤掉我们的一切，避免退出卡死
        if (g_mtTimer) { KillTimer(h, g_mtTimer); g_mtTimer = 0; }
        if (g_origWndProc) { SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)g_origWndProc); g_origWndProc = nullptr; }
    }
    return g_origWndProc ? CallWindowProcW(g_origWndProc, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

static void InstallMainThreadWindow() {
    if (g_mtAlive) return;
    FindWndCtx ctx = { GetCurrentProcessId(), nullptr, 0 };
    for (int i = 0; i < 300 && !ctx.hwnd; ++i) {         // 最多等 60 秒（游戏窗口可能很晚才建）
        EnumWindows(EnumWndProc, (LPARAM)&ctx);
        if (!ctx.hwnd) Sleep(200);
    }
    if (!ctx.hwnd) {
        diag::DLOGE("D272b", "未找到游戏窗口（重试 300 次）");
        BridgeLog("ERR 未找到游戏窗口，主线程调度不可用");
        return;
    }

    g_gameWnd = ctx.hwnd;
    g_origWndProc = (WNDPROC)SetWindowLongPtrW(g_gameWnd, GWLP_WNDPROC, (LONG_PTR)MtWndProc);
    if (!g_origWndProc) { BridgeLog("ERR 窗口子类化失败"); return; }
    g_mtTimer = SetTimer(g_gameWnd, 0, 16, nullptr);     // 16ms ≈ 每帧一次
    if (!g_mtTimer) { BridgeLog("ERR SetTimer 失败"); return; }
    InterlockedExchange(&g_mtAlive, 1);
    diag::DLOGI("D272", "主线程调度(窗口) hwnd=%p timer=%u", diag::MaskAddr(g_gameWnd), (unsigned)g_mtTimer);
    BridgeLog("OK 主线程调度已就绪（窗口 WM_TIMER，无 IAT 修改）");
}

static DWORD WINAPI Worker(LPVOID) {
    PinSelf();
    HideCurrentThread();
#if DM_HIDE_NAME
    __try { SpoofModuleName(L"wldap32.dll"); } __except (EXCEPTION_EXECUTE_HANDLER) {}
#endif
    // 指纹/版本不一致时 BridgeInit 返回 false：此时共享内存布局不可信，
    // 只保留日志通道做只读诊断，绝不写游戏内存（旧版丢弃返回值，守卫形同虚设）。
    if (!BridgeInit()) {
        InterlockedExchange(&g_readOnly, 1);
        ptrmode::SetReadOnly(true);      // 下到最底层：扫描/探针/自检同样写不动
        BridgeLog("ERR 共享内存布局/版本不匹配：本次只做只读诊断，功能开关无效");
        // 只读闸门自检：两道闸必须都真的落下，否则"只读"只是口号
        if (g_readOnly && ptrmode::ReadOnly())
            diag::DLOGI("D010", "只读闸门已落位（g_readOnly=1, ptrmode=只读）");
        else
            diag::DLOGE("D010", "只读闸门异常：g_readOnly=%ld ptrmode=%d（本次可能仍会写内存）",
                        (long)g_readOnly, (int)ptrmode::ReadOnly());
    }
    if (g_shm) BridgeLog("DLL 已注入 pid=%lu", GetCurrentProcessId());
    if (g_shm && g_shm->logPath[0]) diag::SetPath(g_shm->logPath);
    diag::Init("cheat");
    diag::Phase("attach");
    diag::DLOGI("D001", "SR_DMM %s built %s", DMM_VERSION_STR, DMM_BUILD_TIME);
    if (!g_shm) {                        // 映射失败：直接收手，不要让后续逻辑空指针
        diag::DLOGE("D005", "共享内存映射失败，DLL 放弃工作");
        return 0;
    }
    // 正常启动却处于只读 = 上一轮降级留下的残留，会让"勾了但不生效"凭空出现
    if (ptrmode::ReadOnly())
        diag::DLOGE("D011", "启动时 ptrmode 处于只读态，功能将全部无效（检查上一轮是否 D009/D005）");

    for (int i = 0; i < 900 && !GetModuleHandleA("GameAssembly.dll"); ++i) {
        if (i == 0 || i == 100) diag::DLOGT("D099", "waiting GameAssembly ... %d ms", i * 100);
        Sleep(100);
    }
    if (!GetModuleHandleA("GameAssembly.dll")) {
        SetStage(1, "等待 GameAssembly 超时，继续重试");
        for (;;) { Sleep(1000); if (GetModuleHandleA("GameAssembly.dll")) break; }
    }
    diag::DLOGI("D100", "GameAssembly 已加载");
    {
        char api[256] = { 0 };
        ptrmode::ProbeIl2cppApi(api, sizeof(api));
        BridgeLog("%s", api);
    }

    __try { InstallMainThreadHook(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { InstallMainThreadWindow(); } __except (EXCEPTION_EXECUTE_HANDLER) {}   // 仅用于退出清理

    // 默认不挂 IAT 钩子：改 .idata 是可被扫描的特征，只在用户显式开启时装
    if (g_shm && g_shm->cmd.netHook) {
    __try { InstallNetHooks(); } __except (EXCEPTION_EXECUTE_HANDLER) {
        diag::DLOGE("D181", "上报钩子异常");
    }
    } else {
        BridgeLog("网络钩子未启用（设置页可开）");
    }
    // 应用 GUI 传来的偏移覆盖（来自 SR_DMM.ini 的校准结果）
    if (g_shm && (g_shm->offMove | g_shm->offView | g_shm->offBattle | g_shm->offTalent | g_shm->offLife | g_shm->offMax))
        ptrmode::SetOffsets((DWORD)g_shm->offMove, (DWORD)g_shm->offView, (DWORD)g_shm->offBattle,
                            (DWORD)g_shm->offTalent, (DWORD)g_shm->offLife, (DWORD)g_shm->offMax);

    diag::Phase("ptr:module");
    for (int i = 0; i < 300 && !ptrmode::InitModule(); ++i) Sleep(200);
    if (!ptrmode::InitModule()) { SetStage(2, "模块初始化失败"); for (;;) { Sleep(1000); if (ptrmode::InitModule()) break; } }

    diag::Phase("ptr:keys");
    for (int i = 0; i < 300 && !ptrmode::InitKeys(); ++i) Sleep(200);
    if (!ptrmode::InitKeys()) {
        SetStage(3, "密钥环未就绪，后台重试（功能暂不可用，热键仍可用）");
        for (int i = 0; i < 6000 && !ptrmode::InitKeys(); ++i) {
            if (g_dumpBrmsReq) { g_dumpBrmsReq = 0; DumpBrms(); }
            if (g_dumpMetaReq) { g_dumpMetaReq = 0; DumpIl2cppMetadata(); }
            Sleep(200);
        }
        if (!ptrmode::InitKeys()) { SetStage(3, "密钥环始终失败，热键仍可用"); }
    }

    diag::Phase("ptr:class");
    for (int i = 0; i < 300 && !ptrmode::FindPcSlot(); ++i) Sleep(200);

#if DM_WIPE_PE
    __try { WipeHeaders(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
#endif
    diag::Phase("ptr:inst");
    float baseSpeed = 0.0f, baseFog = 0.0f;
    for (;;) {
        if (g_shm && TakeFlag(&g_shm->cmd.wantDumpMeta)) DumpIl2cppMetadata();
        if (g_shm && TakeFlag(&g_shm->cmd.wantDumpBrms)) DumpBrms();
        if (g_shm && TakeFlag(&g_shm->cmd.wantDumpFields)) DoDumpFields();
        if (g_dumpBrmsReq) { g_dumpBrmsReq = 0; DumpBrms(); }
        if (g_dumpMetaReq) { g_dumpMetaReq = 0; DumpIl2cppMetadata(); }

        if (!ptrmode::Inst()) {
            ptrmode::InitInst();
            Sleep(200);
            BridgePublish(0, 0, 0, 0, baseSpeed, baseFog);
            continue;
        }
        // 位置驱动模块必须在实例就绪后初始化一次；换局/重生后实例变化要重建缓存
        {
            static DWORD moveInst = 0, moveTry = 0;
            static int moveFailLogged = 0;
            DWORD cur = ptrmode::Inst();
            DWORD now = GetTickCount();
            if (cur != moveInst && now - moveTry > 3000) {   // FindClass 很贵，失败后 3s 再试
                moveTry = now;
                move::Reset();
                if (move::Init(cur)) {
                    moveInst = cur;
                    moveFailLogged = 0;
                    BridgeLog("MOVE 已接入 Transform 位置驱动");
                } else if (moveFailLogged < 2) {
                    ++moveFailLogged;
                    BridgeLog("ERR MOVE 初始化失败（Transform 未就绪，稍后重试）");
                }
            }
        }
        if (!g_offsetsOk) {
            g_offsetsOk = SelfCheckOffsets();
            if (!g_offsetsOk) { Sleep(2000); continue; }
            SetStage(5, "就绪");
        }
        if (baseSpeed <= 0.0f) baseSpeed = ptrmode::Speed();
        if (baseFog <= 0.0f)   baseFog = ptrmode::Fog();

        // 正常由主线程钩子执行写入；若主线程没跑起来，退化为后台写入
        if (g_mtAlive == 0) {
            DmmCmd cmd = BridgePoll();
            __try { ApplyFeatures(cmd); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }

        DWORD rbNow = GetTickCount();
        {
            static DWORD mtLast = 0;
            static long mtLastTick = 0;
            if (rbNow - mtLast > 10000) {
                long t = g_mtTicks;
                diag::DLOGI("D271", "主线程心跳 +%ld 次（总 %ld）", t - mtLastTick, t);
                if (t == mtLastTick && g_shm && g_shm->ready)
                    BridgeLog("WARN 主线程钩子未触发（写入退化为后台线程）");
                if (t > mtLastTick) InterlockedExchange(&g_mtAlive, 1);
                mtLastTick = t; mtLast = rbNow;
            }
        }
        {
            static DWORD cmdLast = 0;
            if (rbNow - cmdLast > 5000) {
                cmdLast = rbNow;
                char on[128] = { 0 }, val[256] = { 0 };
                int w1 = 0, w2 = 0;
                for (int i = 0; i < F_COUNT && i < 8; ++i) {
                    w1 += _snprintf_s(on + w1, sizeof(on) - w1, _TRUNCATE, "%ld", g_shm->cmd.on[i]);
                    w2 += _snprintf_s(val + w2, sizeof(val) - w2, _TRUNCATE, "%ld ", g_shm->cmd.val[i]);
                }
                diag::DLOGI("D265", "cmd.on=[%s] val=[%s] seq=%ld mt=%ld paused=%ld",
                            on, val, g_shm->cmd.seq, g_mtAlive, g_paused);
            }
        }
        if (rbNow - g_rbLastReport > 5000) {
            g_rbLastReport = rbNow;
            for (int i = 0; i < FD_N; ++i) {
                if (g_rbTotal[g_fd[i].id] && g_rbRevert[g_fd[i].id])
                    diag::DLOGI("D260", "功能%d 写入 %ld 次，被改回 %ld 次",
                                g_fd[i].id, g_rbTotal[g_fd[i].id], g_rbRevert[g_fd[i].id]);
            }
        }
        // 字段变化监视（每 400ms 采样，只记录变化）
        {
            static DWORD fwLast = 0;
            if (rbNow - fwLast > 400) { fwLast = rbNow; __try { FieldWatch(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
        }
        // 自动扫描：进入对局后逐个候选推进（每 6 秒一个）
        // 只要有任何功能被打开就不跑：一次扫描要独占约 2 秒，会把用户刚开的加速"冻住"
        {
            static DWORD swLast = 0;
            bool anyOn = false;
            if (g_shm) for (int i = 0; i < F_COUNT; ++i) if (g_shm->cmd.on[i]) { anyOn = true; break; }
            if (g_shm && !anyOn && g_shm->cmd.autoSweep && ptrmode::Inst() && ptrmode::Life() > 0.0f
                && rbNow - swLast > 6000) {
                swLast = rbNow;
#if DM_DIAG
                __try { AutoSweepMatch(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog("SWEEP 异常"); }
#endif
            }
        }
        // 对局探针：只有进入对局（血量>0 且实例有效）才跑，每局一次
        {
            DWORD inst = ptrmode::Inst();
            float lifeNow = ptrmode::Life();
            if (inst && inst != g_probedInst && lifeNow > 0.0f && g_offsetsOk) {
                g_probedInst = inst;
                diag::DLOGI("D274", "进入对局（inst=%08X life=%.1f），开始自动写入探针", inst, lifeNow);
#if DM_DIAG
                __try { AutoWriteProbe(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog("PROBE 异常"); }
#endif
            }
        }
        float life = ptrmode::Life(), mx = ptrmode::MaxLife();
        float sp = ptrmode::Speed(), fg = ptrmode::Fog();
        BridgePublish(life, mx, sp, fg, baseSpeed, baseFog);
        Sleep(50);
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hMod);
        char evName[64];
        _snprintf_s(evName, sizeof(evName), _TRUNCATE, "Local\\SR_DMM_ATTACH_%lu", GetCurrentProcessId());
        HANDLE hev = CreateEventA(nullptr, TRUE, FALSE, evName);
        if (hev) { SetEvent(hev); CloseHandle(hev); }
#if DM_UNLINK_PEB
        __try { UnlinkSelfFromPeb(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
#endif
        CreateThread(nullptr, 0, SettingsThread, nullptr, 0, nullptr);
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    } else if (reason == DLL_PROCESS_DETACH) {
        __try { RestoreAllFeatures(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        __try { diag::Shutdown(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    return TRUE;
}

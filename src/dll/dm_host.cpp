// dm_host.cpp - SR_DMM 注入件宿主（精简版）
// 职责：DllMain / Worker / SettingsThread / 主线程钩子 / 退出钩子 / 清理
// 设计要点：
//   1) 主线程钩子是唯一写入执行者；Worker 只做发现与状态发布
//   2) 退出清理挂在 ExitProcess / RtlExitUserProcess（DLL 被 PIN，DETACH 不会来）
//   3) 清理幂等，重复进入只执行一次
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>

#include "dm_bridge.h"
#include "dm_feature.h"
#include "dm_journal.h"
#include "dm_manifest.h"
#include "dm_il2cpp.h"
#include "dm_ptr.h"
#include "dm_patch.h"
#include "hook_engine.h"
extern void EarlyPatchAttempt();
#include "mhook/MinHook.h"
#include "dm_hook.h"
#include "dm_probe.h"
#include "../core/dm_build.h"
#include "../core/dm_diag.h"
#include "../core/dm_crc.h"
#include "../core/dm_guard.h"
#include "../core/dm_license.h"
#include "../core/dm_enc.h"
#include "../shared/dm_shared.h"

// 提前声明（供退出序列与上层调用）
static HMODULE g_selfModule = nullptr;
static bool RunExitSequence();
int SnapRestoreAll();

// ---------------------------------------------------------------------------
// 轻量加固：隐藏线程、擦 PE 头、钉住自身
// ---------------------------------------------------------------------------
static void HideCurrentThread() {
    typedef LONG (NTAPI* Fn)(HANDLE, ULONG, PVOID, ULONG);
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    if (!nt) return;
    Fn p = (Fn)GetProcAddress(nt, "NtSetInformationThread");
    if (p) p(GetCurrentThread(), 17 /*ThreadHideFromDebugger*/, nullptr, 0);
}

static HMODULE hSelf = nullptr;
static volatile long g_unloaded = 0;

static void PinSelf() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       (LPCSTR)&PinSelf, &self);
}

#if DM_WIPE_PE
static void WipeHeaders() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&WipeHeaders, &self);
    if (!self) return;
    DWORD old = 0;
    BYTE* base = (BYTE*)self;
    if (VirtualProtect(base, 0x1000, PAGE_READWRITE, &old)) {
        memset(base, 0, 0x400);
        VirtualProtect(base, 0x1000, old, &old);
    }
}
#endif

// ---------------------------------------------------------------------------
// 动作：调用游戏方法（按名字优先，失败按 RVA）
// ---------------------------------------------------------------------------
typedef void (__thiscall* FnThis0)(void*);
static bool CallByRva(DWORD rva, void* self) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga || !self) return false;
    DWORD addr = (DWORD)(uintptr_t)ga + rva;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
    if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
    __try { ((FnThis0)addr)(self); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 真正的血量对象：PlayerController.m_DamagableTarget @0x1AC → set_Health(float)
static bool SetHpViaTarget(DWORD inst, float v) {
    DWORD dt = 0;
    __try { dt = *(DWORD*)(inst + 0x1AC); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (!dt) return false;
    void* k = il2::ObjectClass((void*)dt);
    void* m = k ? il2::FindMethod(k, "set_Health", 1) : nullptr;
    if (!m) return false;
    void* params[1] = { &v };
    char err[64] = { 0 };
    il2::Invoke(m, (void*)dt, params, err, sizeof(err));
    return err[0] == 0;
}

static void DoScanObjects(int kind);   // 2001
static void DoDebugWrite();            // 2002
static void DoDebugRead();             // 2003：扫描 Lock/Vault 类实例

static void GuardTick();

static void DoActionImpl(int id);

// 调试类指令（2000+ 号）默认关闭，需同目录存在 debug.flag
static bool AllowDebugActions() {
    static int cached = -1;
    if (cached >= 0) return cached != 0;
    char p[MAX_PATH];
    _snprintf_s(p, sizeof(p), _TRUNCATE, "%s\\debug.flag", ExeDir());
    cached = guard::DevTokenValid(p) ? 1 : 0;
    return cached != 0;
}
static void DoAction(int id, int param) {
    if (id >= 2000 && !AllowDebugActions()) {
        diag::DLOGE("D901", "调试指令 %d 被拒绝（缺少 debug.flag）", id);
        BridgeLog("ERR 调试指令已关闭");
        return;
    }
    DoActionImpl(id);   // 未知 id 由 DoActionImpl 末尾统一记录
}

// 加金币：PlayerController.AddCoin(int reason, float random01, int overrideCoin, float ratio, Transform star)
// ---------------------------------------------------------------------------
// 玩家列表：PlayerController 有若干静态 List<PlayerController> 字段
//   遍历类字段找类型名含 "List" 的静态字段 -> StaticGet -> 解析 List 结构
//   List: +0x8 = items 数组, +0xC = size;  Array: +0x10 = 元素起始
// ---------------------------------------------------------------------------
static int GetOtherPlayers(DWORD* out, int max) {
    if (!il2::Ready() && !il2::Init()) return 0;
    void* k = il2::FindClass("", "PlayerController");
    if (!k) return 0;
    DWORD self = ptrmode::Inst();
    int n = 0;
    void* it = nullptr;
    void* f = nullptr;
    while (il2::NextField(k, &it, &f)) {
        const char* tn = il2::FieldTypeName(f);
        if (!tn || !strstr(tn, "List")) continue;
        void* list = nullptr;
        if (!il2::StaticGet(f, &list) || !list) continue;
        DWORD size = 0, items = 0;
        __try { size = *(DWORD*)((DWORD)list + 0xC); items = *(DWORD*)((DWORD)list + 0x8); }
        __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!items || size == 0 || size > 32) continue;
        for (DWORD i = 0; i < size && n < max; ++i) {
            DWORD pc = 0;
            __try { pc = *(DWORD*)(items + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!pc || pc == self) continue;
            out[n++] = pc;
        }
        if (n > 0) break;
    }
    return n;
}

// 定人 / 解定：把目标玩家 MovementProperties.speed 置 0 / 还原
static void FreezeOthers(bool freeze) {
    DWORD list[32] = { 0 };
    int n = GetOtherPlayers(list, 32);
    static DWORD s_frozen[32] = { 0 };
    static float s_base[32]   = { 0 };
    static int   s_count = 0;
    if (freeze) {
        s_count = n;
        for (int i = 0; i < n; ++i) {
            DWORD mv = 0;
            __try { mv = *(DWORD*)(list[i] + PC_OFF_MOVE); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!mv) continue;
            s_frozen[i] = list[i];
            s_base[i] = ptrmode::GetFieldOn(list[i], PC_OFF_MOVE, DMM_MOV_SPEED);
            ptrmode::SetFieldOn(list[i], PC_OFF_MOVE, DMM_MOV_SPEED, 0.0f);
        }
        BridgeLog("OK 已定住 %d 人", n);
    } else {
        for (int i = 0; i < s_count; ++i) {
            if (!s_frozen[i]) continue;
            ptrmode::SetFieldOn(s_frozen[i], PC_OFF_MOVE, DMM_MOV_SPEED, s_base[i]);
            s_frozen[i] = 0;
        }
        s_count = 0;
        BridgeLog("OK 已解除定身");
    }
    diag::DLOGI("D080", "Freeze=%d players=%d", (int)freeze, n);
}

// 祭天 / 逃出生天：尝试调用本地结算 GameOver(winGroup)
// 注意：这是本地结算入口，服务端仍会校验；失败会记录日志。
static void DoGameOver(int winGroup) {
    static const char* kCls[] = {
        "LGEJCqcJNNGcsgdhPGxWExoTgblDAxsDthGDTTxG",
        "mdamKRkmUhsmMMRsALBPyaLqpXRpBLOpybWpqqLW",
        "AgeDLfSDqgGDEEfGYGBsuQykeuVrAUJrhuxrssUx",
    };
    for (int i = 0; i < 3; ++i) {
        void* obj = il2::FindObjectOfType(kCls[i]);
        if (!obj) continue;
        void* k = il2::ObjectClass(obj);
        void* m = k ? il2::FindMethod(k, "GameOver", 1) : nullptr;
        if (!m) continue;
        void* params[1] = { &winGroup };
        char err[64] = { 0 };
        il2::Invoke(m, obj, params, err, sizeof(err));
        diag::DLOGI("D080", "GameOver(%d) via %s err=%s", winGroup, kCls[i], err[0] ? err : "none");
        BridgeLog(err[0] ? "ERR GameOver: %s" : "OK 已调用本地结算", err);
        return;
    }
    BridgeLog("ERR 未找到本地结算入口");
}

// 断线：GameNetwork.Disconnect()（静态方法）
static void DoDisconnect() {
    if (!il2::Ready() && !il2::Init()) return;
    void* k = il2::FindClass("", "GameNetwork");
    void* m = k ? il2::FindMethod(k, "Disconnect", 0) : nullptr;
    if (!m) { BridgeLog("ERR 未找到 GameNetwork.Disconnect"); return; }
    char err[64] = { 0 };
    il2::Invoke(m, nullptr, nullptr, err, sizeof(err));
    diag::DLOGI("D080", "Disconnect err=%s", err[0] ? err : "none");
    BridgeLog(err[0] ? "ERR 断线: %s" : "OK 已断开连接", err);
}

// 取玩家 Transform：优先 PC+0xC8 缓存，退而用 PhotonView.get_transform()
static void* PlayerTransform(DWORD inst) {
    if (!il2::Ready() && !il2::Init()) return nullptr;
    DWORD cached = 0;
    __try { cached = *(DWORD*)(inst + 0xC8); } __except (EXCEPTION_EXECUTE_HANDLER) { cached = 0; }
    if (cached) {
        void* k = il2::ObjectClass((void*)cached);
        const char* n = k ? il2::ClassName(k) : nullptr;
        if (n && strstr(n, "Transform")) return (void*)cached;
    }
    // 退路：m_PhotonViewForTransform(0xAC) -> get_transform()
    DWORD pv = 0;
    __try { pv = *(DWORD*)(inst + 0xAC); } __except (EXCEPTION_EXECUTE_HANDLER) { pv = 0; }
    if (!pv) return nullptr;
    void* k = il2::ObjectClass((void*)pv);
    void* g = k ? il2::FindMethod(k, "get_transform", 0) : nullptr;
    char err[64] = { 0 };
    return g ? il2::Invoke(g, (void*)pv, nullptr, err, sizeof(err)) : nullptr;
}

// 相对位移：mode 0=上浮 3m  1=前移 10m  2=后退 10m
static void DoTranslate(DWORD inst, int mode) {
    void* tf = PlayerTransform(inst);
    if (!tf) { BridgeLog("ERR 未取到 Transform"); return; }
    void* k = il2::ObjectClass(tf);
    void* m = k ? il2::FindMethod(k, "Translate", 1) : nullptr;
    if (!m) { BridgeLog("ERR 未找到 Transform.Translate"); return; }
    struct V3 { float x, y, z; } v;
    if (mode == 0)      { v.x = 0.0f; v.y = 3.0f;  v.z = 0.0f; }
    else if (mode == 1) { v.x = 0.0f; v.y = 0.0f;  v.z = 10.0f; }
    else                { v.x = 0.0f; v.y = 0.0f;  v.z = -10.0f; }
    void* params[1] = { &v };
    char err[64] = { 0 };
    il2::Invoke(m, tf, params, err, sizeof(err));
    diag::DLOGI("D080", "Translate mode=%d err=%s", mode, err[0] ? err : "none");
    BridgeLog(err[0] ? "ERR 位移: %s" : "OK 位移完成", err);
}

// 做动作：PlayerController.get_IngameEmotionController() -> LocalDoAnimation(int id)
static void DoEmote(DWORD inst, int animId) {
    if (!il2::Ready() && !il2::Init()) return;
    void* k = il2::FindClass("", "PlayerController");
    void* getter = k ? il2::FindMethod(k, "get_IngameEmotionController", 0) : nullptr;
    if (!getter) { BridgeLog("ERR 未找到 get_IngameEmotionController"); return; }
    char err[64] = { 0 };
    void* ctrl = il2::Invoke(getter, (void*)inst, nullptr, err, sizeof(err));
    if (!ctrl) { BridgeLog("ERR 取情绪控制器失败"); return; }

    void* eklass = il2::ObjectClass(ctrl);
    void* play = eklass ? il2::FindMethod(eklass, "LocalDoAnimation", 1) : nullptr;
    if (!play) { BridgeLog("ERR 未找到 LocalDoAnimation"); return; }
    void* params[1] = { &animId };
    il2::Invoke(play, ctrl, params, err, sizeof(err));
    diag::DLOGI("D080", "Emote id=%d err=%s", animId, err[0] ? err : "none");
    BridgeLog(err[0] ? "ERR 动作: %s" : "OK 已播放动作", err);
}

static void DoAddCoin(DWORD inst, int type) {
    if (!il2::Ready() && !il2::Init()) return;
    void* k = il2::FindClass("", "PlayerController");
    // 真实签名（dump 8775 行）：int AddCoin(int reason, float random01,
    //   int overrideCoin=0, float ratio=0, Transform start, bool startInUI=False) —— 共 6 参
    void* m = k ? il2::FindMethod(k, "AddCoin", 6) : nullptr;
    if (!m) m = k ? il2::FindMethod(k, "AddCoin", -1) : nullptr;
    if (!m) { BridgeLog("ERR 未找到 AddCoin"); return; }
    int   reason   = 0;
    float rnd      = 0.5f;
    int   amount   = 1000;
    float ratio    = 1.0f;
    void* star     = nullptr;
    bool  startInUI = false;
    void* params[6] = { &reason, &rnd, &amount, &ratio, &star, &startInUI };
    char err[64] = { 0 };
    il2::Invoke(m, (void*)inst, params, err, sizeof(err));
    diag::DLOGI("D080", "AddCoin type=%d err=%s", type, err[0] ? err : "none");
    BridgeLog(err[0] ? "ERR AddCoin: %s" : "OK 已加金币", err);
}

static void DoActionImpl(int id) {
    if (id == 2001) { DoScanObjects(0); return; }
    if (id == 2002) { DoDebugWrite();      return; }
    if (id == 2003) { DoDebugRead();       return; }
    if (id == 2005) { SelfTestWrites();    return; }
    if (id == 2006) { DumpIl2cppMetadata(); return; }   // 取证：il2cpp 元数据
    if (id == 2007) { DumpBrms();           return; }   // 取证：BRMS 映像
    if (id == 2008) { DoDumpFields();       return; }   // 取证：玩家字段表
    if (id == 1009) { FreezeOthers(true);  return; }   // 定人
    if (id == 1010) { FreezeOthers(false); return; }   // 解定
    if (id == 1011) { DoGameOver(1); return; }   // 祭天：敌方胜
    if (id == 1015) { DoGameOver(0); return; }   // 逃出生天：己方胜
    if (id == 1012) {   // 断线
        DoDisconnect();
        return;
    }
    if (id == 1006) {   // 传送：前移 10m（无传送门时也能用）
        DWORD inst = ptrmode::Inst();
        if (!inst) { BridgeLog("ERR 无玩家对象"); return; }
        DoTranslate(inst, 1);
        return;
    }
    if (id == 1007) {   // 飞天：上浮 3m
        DWORD inst = ptrmode::Inst();
        if (!inst) { BridgeLog("ERR 无玩家对象"); return; }
        DoTranslate(inst, 0);
        return;
    }
    if (id == 1008) {   // 做动作（param = 动作索引）
        DWORD inst = ptrmode::Inst();
        if (!inst) { BridgeLog("ERR 无玩家对象"); return; }
        DoEmote(inst, (int)(g_shm ? g_shm->cmd.actionParam : 0));
        return;
    }
    if (id == 1000) {   // 加金币（param = 货币类型）
        DWORD inst = ptrmode::Inst();
        if (!inst) { BridgeLog("ERR 无玩家对象"); return; }
        DoAddCoin(inst, (int)(g_shm ? g_shm->cmd.actionParam : 0));
        return;
    }
    // 字段类控制台指令：直接改 BattleProperties.life / maxLife
    if (id >= 1001 && id <= 1004) {
        DWORD inst = ptrmode::Inst();
        if (!inst) { BridgeLog("ERR 无玩家对象"); return; }
        float maxLife = ptrmode::GetFieldOn(inst, PC_OFF_BATTLE, 0x18);
        if (id == 1001 || id == 1002)      SetHpViaTarget(inst, maxLife > 0 ? maxLife : 100.0f);
        else if (id == 1003)               SetHpViaTarget(inst, 10.0f);
        else if (id == 1004 && g_shm)      { g_shm->cmd.on[135] = 1; BridgeLog("OK 锁血已开启"); }
        diag::DLOGI("D080", "动作%d 已通过 set_Health 执行 maxLife=%.1f", id, maxLife);
        return;
    }
    DWORD inst = ptrmode::Inst();
    if (!inst) { BridgeLog("ERR 动作: 无玩家对象"); return; }
    if (!il2::Ready() && !il2::Init()) { BridgeLog("ERR 动作: il2cpp 未就绪"); return; }

    if (id == 1) {   // 跳跃
        void* k = il2::FindClass("", "PlayerController");
        void* m = k ? il2::FindMethod(k, "Jump", 0) : nullptr;
        if (m) {
            char err[64] = { 0 };
            il2::Invoke(m, (void*)inst, nullptr, err, sizeof(err));
            diag::DLOGI("D080", "Jump via=name err=%s", err[0] ? err : "none");
            BridgeLog(err[0] ? "ERR Jump: %s" : "OK 已调用 Jump()", err);
        } else {
            bool ok = CallByRva((DWORD)dm::off::RVA_PC_JUMP, (void*)inst);
            diag::DLOGI("D080", "Jump via=rva ok=%d", (int)ok);
            BridgeLog(ok ? "OK 已调用 Jump()（RVA）" : "ERR Jump RVA 失败");
        }
    }

    {
        static int lastUnknown = -1;
        if (lastUnknown != id) {
            lastUnknown = id;
            diag::DLOGE("D080", "动作%d 未实现", id);
            BridgeLog("WARN 未知指令 %d", id);
        }
    }}

// ---------------------------------------------------------------------------
// 主线程钩子：PeekMessageW 每 8 次执行一次 Tick
// ---------------------------------------------------------------------------
volatile long g_exiting = 0;   // 对 gate 可见
static HWND           g_gameHwnd = nullptr;   // 1=退出中，禁止 il2cpp 调用
static void MainThreadWork();

typedef BOOL (WINAPI* PFN_PeekMessageW)(LPMSG, HWND, UINT, UINT, UINT);
static PFN_PeekMessageW g_oPeek  = nullptr;   // W 版原函数
static PFN_PeekMessageW g_oPeekA = nullptr;   // A 版原函数（顺序兼容）
typedef BOOL (WINAPI* PFN_GetMessageW)(LPMSG, HWND, UINT, UINT);
static PFN_GetMessageW  g_oGetMsg  = nullptr;
static PFN_GetMessageW  g_oGetMsgA = nullptr;
typedef LRESULT (WINAPI* PFN_DispatchMessageW)(const MSG*);
static PFN_DispatchMessageW g_oDispatch  = nullptr;
static PFN_DispatchMessageW g_oDispatchA = nullptr;
static LRESULT WINAPI Hook_DispatchMessage(const MSG* m) {
    long t = InterlockedIncrement(&g_mtTicks);
    if (!g_stopping && (t & 7) == 0) { __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    if (g_oDispatch)  return g_oDispatch(m);
    if (g_oDispatchA) return g_oDispatchA(m);
    return 0;
}

static BOOL WINAPI Hook_GetMessageW(LPMSG m, HWND h, UINT a, UINT b) {
    long t = InterlockedIncrement(&g_mtTicks);
    if (!g_stopping && (t & 7) == 0) { __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    if (g_oGetMsg)  return g_oGetMsg(m, h, a, b);
    if (g_oGetMsgA) return g_oGetMsgA(m, h, a, b);
    return FALSE;
}
static volatile DWORD   g_lastTick = 0;
static volatile DWORD   g_mainTid = 0;      // 游戏 UI 线程 ID（主线程）
static volatile long    g_applyBusy = 0;    // 1 = 正在执行写入，阻止并发重入

// 串行闸：同一时刻只允许一条线程写（避免主线程与 Worker 并发）
static bool ApplyBegin() { return InterlockedExchange(&g_applyBusy, 1) == 0; }
static void ApplyEnd()   { InterlockedExchange(&g_applyBusy, 0); }
static volatile long    g_pendingAction = 0;
static volatile long    g_lastActionSeq = -1;

// 主线程发现：只在游戏自己的线程里调 il2cpp，避免 GC suspend 失败
// 实例失效（对象被重建/释放）则重新抓取
static void CrashClear();


static void CleanupOnGuiGone() {
    static bool done = false;
    if (done) return;
    done = true;
    InterlockedExchange(&g_exiting, 1);
    __try { CrashClear(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { patch::RestoreAll(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { RestoreAllFeatures(); } __except (EXCEPTION_EXECUTE_HANDLER) {}      // R-04：字段/快照还原
    __try { il2::RestoreHookSlots(); } __except (EXCEPTION_EXECUTE_HANDLER) {}   // R-01：指针还原
    __try { hookeng::RemoveAll(); } __except (EXCEPTION_EXECUTE_HANDLER) {}   // 走当前后端（MinHook/SafetyHook/Raw）
    diag::DLOGI("D091", "GUI 已断开：已撤销全部 hook 与补丁");
    // 自卸载：下次注入才会载入新构建，避免旧 DLL 常驻
    bool clean = true;
    __try { clean = RunExitSequence(); } __except (EXCEPTION_EXECUTE_HANDLER) { clean = false; }
    if (clean && hSelf && !InterlockedExchange(&g_unloaded, 1)) FreeLibraryAndExitThread(hSelf, 0);
}

static void EnsureFreshInst() {
    DWORD inst = ptrmode::Inst();
    bool ok = false;
    if (inst) {
        __try {
            DWORD mv = *(DWORD*)(inst + 0x9C);
            DWORD bt = *(DWORD*)(inst + 0xA4);
            ok = (mv != 0 && bt != 0);
        } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    }
    if (ok) return;
    if (inst) {
        diag::DLOGE("D234", "实例已失效 %08X，重新抓取", (unsigned)inst);
        ptrmode::ForceInst(0);
    }
    ptrmode::InitInst();
}

static void DiscoverOnMainThread() {
    if (ptrmode::Inst()) return;
    if (ptrmode::ga_class()) { ptrmode::InitInst(); return; }
    if (!il2::Ready() && !il2::Init()) return;
    void* k = il2::FindClass("", "PlayerController");
    if (!k) return;
    ptrmode::set_class((DWORD)k);
    diag::DLOGI("D030", "il2cpp 类指针=%08X", (unsigned)k);
    ptrmode::InitInst();
    // 兜底：静态 Inst 可能为空（进场早期）或已失效 → 直接枚举 PlayerController
    {
        void* arr = il2::FindObjectsOfType("PlayerController");
        DWORD n = 0;
        if (arr) { __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { n = 0; } }
        if (n > 32) n = 32;
        DWORD pick = 0;
        for (DWORD i = 0; i < n && !pick; ++i) {
            DWORD pc = 0;
            __try { pc = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!pc) continue;
            // m_IsLocalPlayer @0x201 (EncBool) 优先
            bool isLocal = false;
            __try { isLocal = ptrmode::DecBoolField(pc + 0x201); } __except (EXCEPTION_EXECUTE_HANDLER) { isLocal = false; }
            if (isLocal) pick = pc;
            else if (!pick) pick = pc;
        }
        if (pick) {
            ptrmode::ForceInst(pick);
            diag::DLOGI("D030b", "枚举兜底取到实例 %08X（共 %u 个）", (unsigned)pick, (unsigned)n);
        } else if (n == 0) {
            static bool w = false;
            if (!w) { w = true; diag::DLOGE("D030c", "尚未找到任何 PlayerController（等待进场）"); }
        }
    }
}

// 热键类开关：R = 瞬移，F1 = 加金币（边沿触发，避免长按刷屏）
static void Hotkeys(const DmmCmd& cmd) {
    static bool rDown = false, f1Down = false;
    DWORD inst = ptrmode::Inst();
    if (!inst) return;
    if (cmd.on[150]) {   // R 键瞬移
        bool d = (GetAsyncKeyState('R') & 0x8000) != 0;
        if (d && !rDown) DoTranslate(inst, 1);
        rDown = d;
    } else rDown = false;
    if (cmd.on[134]) {   // V 键：向前穿 3 米（Transform 位移不受碰撞限制）
        static bool vDown = false;
        bool d = (GetAsyncKeyState('V') & 0x8000) != 0;
        if (d && !vDown) DoTranslate(inst, 1);
        vDown = d;
    } else {
        static bool vReset = false; vReset = false; (void)vReset;
    }
    if (cmd.on[151]) {   // F1 加金币
        bool d = (GetAsyncKeyState(VK_F1) & 0x8000) != 0;
        if (d && !f1Down) DoAddCoin(inst, 0);
        f1Down = d;
    } else f1Down = false;
}

static void MainThreadWork() {
    // GUI 已断开：立即撤掉我们的全部 hook 与补丁，避免游戏退出时仍在执行我们的代码
    if (!g_shm || g_shm->pid == 0) {
        CleanupOnGuiGone();
        return;
    }
    if (g_gameHwnd && !IsWindow(g_gameHwnd)) { InterlockedExchange(&g_exiting, 1); return; }   // 窗口没了 = 正在退出
    if (g_stopping || g_exiting) return;
    // 只允许在游戏 UI 线程执行（il2cpp 调用必须在主线程）
    if (g_mainTid && GetCurrentThreadId() != g_mainTid) {
        static DWORD lastA = 0;
        if (GetTickCount() - lastA > 10000) { lastA = GetTickCount();
            diag::DLOGE("D066", "非主线程触发钩子（tid=%u 主=%u），已跳过", GetCurrentThreadId(), (unsigned)g_mainTid); }
        return;
    }
    if (!g_mainTid) {
        static bool w = false;
        if (!w) { w = true; diag::DLOGE("D066", "主线程ID未知，本次不做亲和检查"); }
    }
    if (!ApplyBegin()) {
        static DWORD lastB = 0;
        if (GetTickCount() - lastB > 10000) { lastB = GetTickCount(); diag::DLOGI("D066", "写入串行闸命中（并发），本轮跳过"); }
        return;
    }
    g_lastTick = GetTickCount();

    long act = InterlockedExchange(&g_pendingAction, 0);
    if (act) { __try { DoAction((int)act, (int)(g_shm ? g_shm->cmd.actionParam : 0)); } __except (EXCEPTION_EXECUTE_HANDLER) {} }

    if (!g_shm || g_shm->cmd.quit) { ApplyEnd(); return; }
    { static bool s_once = false; if (!s_once) { s_once = true;
        diag::DLOGI("D000", "SR_DMM.dll \u6784\u5efa=%s %s GameAssembly=%08X hook=%s C++=%ld",
                    __DATE__, __TIME__, (unsigned)GetModuleHandleA("GameAssembly.dll"), hookeng::BackendName(), (long)__cplusplus); } }
    if (g_shm && g_shm->cmd.on[108]) { __try { EarlyPatchAttempt(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    DiscoverOnMainThread();   // 附带实例发现（主线程）
    EnsureFreshInst();
    DmmCmd cmd = BridgePoll();
    __try { ApplyFeatures(cmd); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { ApplyUiToggles(cmd); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { Hotkeys(cmd); }       __except (EXCEPTION_EXECUTE_HANDLER) {}
    ApplyEnd();
}

static BOOL WINAPI Hook_PeekMessageW(LPMSG msg, HWND hwnd, UINT mn, UINT mx, UINT rm) {
    long t = InterlockedIncrement(&g_mtTicks);
    if (!g_stopping && (t & 7) == 0) {
        __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    // 审查 R-02：A/W 不能共用原函数。若 W 未记录则用 A 的。
    if (g_oPeek)  return g_oPeek(msg, hwnd, mn, mx, rm);
    if (g_oPeekA) return g_oPeekA(msg, hwnd, mn, mx, rm);
    return FALSE;
}

// ---------------------------------------------------------------------------
// 主线程驱动备份：当 IAT 钩子拿不到消息泵时，
// 用 SetWindowsHookEx(WH_GETMESSAGE) 直接挂在游戏 UI 线程上。
// ---------------------------------------------------------------------------
static HHOOK g_msgHook = nullptr;

struct FindWnd { DWORD pid; HWND hwnd; };
static BOOL CALLBACK EnumWndByPid(HWND h, LPARAM lp) {
    FindWnd* f = (FindWnd*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == f->pid && IsWindowVisible(h)) { f->hwnd = h; return FALSE; }
    return TRUE;
}

static LRESULT CALLBACK MsgHookProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && !g_stopping) {
        long t = InterlockedIncrement(&g_mtTicks);
        if ((t & 7) == 0) { __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    }
    return CallNextHookEx(g_msgHook, code, wp, lp);
}

static void InstallMsgHook() {
    FindWnd f = { GetCurrentProcessId(), nullptr };
    for (int i = 0; i < 50 && !f.hwnd; ++i) { EnumWindows(EnumWndByPid, (LPARAM)&f); if (!f.hwnd) Sleep(200); }
    if (!f.hwnd) { diag::DLOGE("D071", "未找到游戏窗口，消息钩未挂"); return; }
    DWORD tid = GetWindowThreadProcessId(f.hwnd, nullptr);
    g_mainTid = tid;
    g_gameHwnd = f.hwnd;   // 记下游戏 UI 线程
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&MsgHookProc, &self);
    g_msgHook = SetWindowsHookExW(WH_GETMESSAGE, MsgHookProc, self, tid);
    diag::DLOGI("D071", "消息钩 tid=%u hook=%p", tid, g_msgHook);
}

// 尝试从游戏窗口取主线程 ID（供线程亲和检查用）
static void DetectMainThread() {
    if (g_mainTid) return;
    FindWnd f = { GetCurrentProcessId(), nullptr };
    EnumWindows(EnumWndByPid, (LPARAM)&f);
    if (f.hwnd) g_mainTid = GetWindowThreadProcessId(f.hwnd, nullptr);
}

static void InstallMainThreadHook() {
    DetectMainThread();
    HMODULE mods[3] = { GetModuleHandleA(nullptr), GetModuleHandleA("UnityPlayer.dll"), GetModuleHandleA("GameAssembly.dll") };
    int n = 0;
    for (int i = 0; i < 3; ++i) {
        if (!mods[i]) continue;
        n += PatchIatOf(mods[i], "user32.dll", "PeekMessageW", (void*)Hook_PeekMessageW, (void**)&g_oPeek);
        n += PatchIatOf(mods[i], "USER32.dll", "PeekMessageW", (void*)Hook_PeekMessageW, (void**)&g_oPeek);
        n += PatchIatOf(mods[i], "user32.dll", "PeekMessageA", (void*)Hook_PeekMessageW, (void**)&g_oPeekA);
        n += PatchIatOf(mods[i], "USER32.dll", "PeekMessageA", (void*)Hook_PeekMessageW, (void**)&g_oPeekA);
        n += PatchIatOf(mods[i], "user32.dll", "GetMessageW",  (void*)Hook_GetMessageW,   (void**)&g_oGetMsg);
        n += PatchIatOf(mods[i], "USER32.dll", "GetMessageW",  (void*)Hook_GetMessageW,   (void**)&g_oGetMsg);
        n += PatchIatOf(mods[i], "user32.dll", "GetMessageA",  (void*)Hook_GetMessageW,   (void**)&g_oGetMsgA);
        n += PatchIatOf(mods[i], "USER32.dll", "GetMessageA",  (void*)Hook_GetMessageW,   (void**)&g_oGetMsgA);
        n += PatchIatOf(mods[i], "user32.dll", "DispatchMessageW", (void*)Hook_DispatchMessage, (void**)&g_oDispatch);
        n += PatchIatOf(mods[i], "USER32.dll", "DispatchMessageW", (void*)Hook_DispatchMessage, (void**)&g_oDispatch);
        n += PatchIatOf(mods[i], "user32.dll", "DispatchMessageA", (void*)Hook_DispatchMessage, (void**)&g_oDispatchA);
        n += PatchIatOf(mods[i], "USER32.dll", "DispatchMessageA", (void*)Hook_DispatchMessage, (void**)&g_oDispatchA);
    }
    diag::DLOGI("D071", "主线程钩子 %d 处", n);
    BridgeLog(n ? "OK 主线程钩子已挂接" : "WARN 主线程钩子未挂上（写入将退化为后台线程）");
}

// ---------------------------------------------------------------------------
// 退出：ExitProcess / RtlExitUserProcess（DLL PIN 后 DETACH 不会触发）
// ---------------------------------------------------------------------------
typedef void (WINAPI* PFN_ExitProcess)(UINT);
typedef NTSTATUS (NTAPI* PFN_RtlExitUserProcess)(NTSTATUS);
typedef void (__cdecl* PFN_CrtExit)(int);          // CRT exit/_exit 是 cdecl，与 WINAPI 不能共用
static PFN_ExitProcess        g_oExit = nullptr;
static PFN_RtlExitUserProcess g_oRtlExit = nullptr;
static PFN_CrtExit            g_oCrtExit = nullptr;
static volatile long          g_cleaned = 0;
static volatile long          g_armed = 0;   // 1=用户已下达任何指令，才开始重型初始化
static HANDLE                 g_hWorker = nullptr;    // 工作线程
static HANDLE                 g_hSettings = nullptr;  // 配置线程
static DWORD                  g_tidWorker = 0;


// \u5ba1\u67e5\u5efa\u8bae\uff1a\u9000\u51fa\u5fc5\u987b\u662f\u4e00\u4e2a\u53ef\u89c2\u5bdf\u7684\u72b6\u6001\u673a\uff0c\u6b8b\u7559\u4e0d\u80fd\u4f2a\u88c5\u6210\u5df2\u6062\u590d\u3002
enum ExitPhase { EP_RUNNING, EP_QUIESCING, EP_RESTORING, EP_VERIFYING, EP_DETACHED, EP_DEGRADED };
static volatile long g_exitPhase = EP_RUNNING;
static const char* ExitPhaseName(int p) {
    switch (p) {
    case EP_QUIESCING:  return "Quiescing";
    case EP_RESTORING:  return "Restoring";
    case EP_VERIFYING:  return "Verifying";
    case EP_DETACHED:   return "Detached";
    case EP_DEGRADED:   return "Degraded";
    default:            return "Running";
    }
}
// \u8fd4\u56de true \u8868\u793a\u5e72\u51c0\u9000\u51fa\uff08\u5141\u8bb8\u5378\u8f7d\uff09
static bool RunExitSequence() {
    InterlockedExchange(&g_exitPhase, EP_QUIESCING);
    diag::DLOGI("D078", "\u9000\u51fa\u5e8f\u5217\uff1a%s", ExitPhaseName(EP_QUIESCING));
    InterlockedExchange(&g_stopping, 1);

    InterlockedExchange(&g_exitPhase, EP_RESTORING);
    int snapOk = 0, hookOk = 0, jOk = 0;
    __try { snapOk = SnapRestoreAll(); }               __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { hookOk = il2::RestoreHookSlots(); }        __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { jOk    = journal::RestoreAll(); }          __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { patch::RestoreAll(); }                     __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { hookeng::RemoveAll(); }                    __except (EXCEPTION_EXECUTE_HANDLER) {}
    diag::DLOGI("D078", "\u9000\u51fa\u5e8f\u5217\uff1a%s \u5feb\u7167=%d hook=%d \u8d26\u672c=%d",
                ExitPhaseName(EP_RESTORING), snapOk, hookOk, jOk);

    InterlockedExchange(&g_exitPhase, EP_VERIFYING);
    int residual = journal::Count(journal::S_APPLIED) + journal::Count(journal::S_FAILED) + journal::Count(journal::S_CONFLICT);
    int phase;
    if (residual == 0) { phase = EP_DETACHED; }
    else               { phase = EP_DEGRADED; }
    InterlockedExchange(&g_exitPhase, phase);
    diag::DLOGI("D078", "\u9000\u51fa\u5e8f\u5217\uff1a%s\uff08\u6b8b\u7559 %d\uff09", ExitPhaseName(phase), residual);
    if (phase == EP_DEGRADED) {
        diag::DLOGE("D079", "\u4ecd\u6709 %d \u9879\u4fee\u6539\u672a\u6062\u590d\uff0cDLL \u4fdd\u6301\u9a7b\u7559\uff0c\u4e0d\u6267\u884c\u5378\u8f7d", residual);
        return false;   // \u4e0d\u5141\u8bb8\u5378\u8f7d
    }
    return true;
}


static void Shutdown() {
    if (InterlockedExchange(&g_cleaned, 1)) return;   // 幂等
    InterlockedExchange(&g_stopping, 1);
    InterlockedExchange(&g_exiting, 1);
    __try { if (g_msgHook) { UnhookWindowsHookEx(g_msgHook); g_msgHook = nullptr; } } __except (EXCEPTION_EXECUTE_HANDLER) {}
    // 线程汇合：不在工作线程自身上等待，避免自锁
    __try {
        if (g_hWorker && GetCurrentThreadId() != g_tidWorker) {
            WaitForSingleObject(g_hWorker, 2000);
            CloseHandle(g_hWorker); g_hWorker = nullptr;
        }
        if (g_hSettings) { WaitForSingleObject(g_hSettings, 1000); CloseHandle(g_hSettings); g_hSettings = nullptr; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { RestoreIatHooks(); }   __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { RestoreAllFeatures(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { il2::RestoreHookSlots(); } __except (EXCEPTION_EXECUTE_HANDLER) {}   // 审查 R-01：按登记簿全量还原 hook
    __try { diag::Shutdown(); }    __except (EXCEPTION_EXECUTE_HANDLER) {}
    // 尝试自卸载：避免旧 DLL 常驻导致“没注入却有密钥”与旧 bug 持续生效
    __try {
        InterlockedExchange(&g_unloaded, 1);
        FreeLibrary(hSelf);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static void WINAPI Hook_ExitProcess(UINT code) {
    __try { Shutdown(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (g_oExit) g_oExit(code);
}
static void __cdecl Hook_CrtExit(int code) {
    __try { Shutdown(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (g_oCrtExit) g_oCrtExit(code);
}
static NTSTATUS NTAPI Hook_RtlExitUserProcess(NTSTATUS code) {
    __try { Shutdown(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return g_oRtlExit ? g_oRtlExit(code) : code;
}

static void InstallExitHooks() {
    HMODULE mods[3] = { GetModuleHandleA(nullptr), GetModuleHandleA("UnityPlayer.dll"), GetModuleHandleA("GameAssembly.dll") };
    int n = 0;
    for (int i = 0; i < 3; ++i) {
        if (!mods[i]) continue;
        n += PatchIatOf(mods[i], "kernel32.dll", "ExitProcess",        (void*)Hook_ExitProcess,        (void**)&g_oExit);
        n += PatchIatOf(mods[i], "KERNEL32.dll", "ExitProcess",        (void*)Hook_ExitProcess,        (void**)&g_oExit);
        n += PatchIatOf(mods[i], "ntdll.dll",    "RtlExitUserProcess", (void*)Hook_RtlExitUserProcess, (void**)&g_oRtlExit);
        // CRT 引导的 ExitProcess（实测 exe 常走这条）
        n += PatchIatOf(mods[i], "api-ms-win-crt-runtime-l1-1-0.dll", "exit", (void*)Hook_CrtExit, (void**)&g_oCrtExit);
        n += PatchIatOf(mods[i], "ucrtbase.dll", "exit", (void*)Hook_CrtExit, (void**)&g_oCrtExit);
    }
    diag::DLOGI("D090", "退出钩子 %d 处", n);
}

// ---------------------------------------------------------------------------
// 设置线程：只处理一次性动作与退出握手，不做写入
// ---------------------------------------------------------------------------
static DWORD WINAPI SettingsThread(LPVOID) {
    for (;;) {
        if (g_stopping) return 0;
        GuardTick();
        {
            static DWORD hb0 = 0;
            DWORD now0 = GetTickCount();
            if (false) {
                hb0 = now0;
                diag::DLOGI("D070", "心跳 inst=%08X mt=%u slot=%u keys=%u",
                            (unsigned)ptrmode::Inst(), (unsigned)g_mtTicks,
                            (unsigned)ptrmode::KeysPtr(), (unsigned)ptrmode::MaxIdx());
            }
        }
        if (!g_shm) { Sleep(200); continue; }
        if (g_shm->cmd.quit) {
            InterlockedExchange(&g_stopping, 1);
            g_shm->dllDetached = 1;
            diag::DLOGI("D090", "收到退出请求，已置离位标志");
            return 0;
        }
        // 按 actionSeq 去重：同一序号只执行一次，重试直接返回缓存结果
        if (g_shm->cmd.actionSeq != g_lastActionSeq) {
            g_lastActionSeq = g_shm->cmd.actionSeq;
            if (g_shm->cmd.actionId) {
                int a = (int)g_shm->cmd.actionId;
                g_shm->cmd.actionId = 0;
                InterlockedExchange(&g_pendingAction, a);
                g_shm->cmd.ackStatus = 1;    // 已提交（主线程异步执行）
            }
            g_shm->cmd.ackSeq = g_shm->cmd.actionSeq;
        }
        if (false) {
        }
        Sleep(20);
    }
}

// ---------------------------------------------------------------------------
// Worker：发现 → 自检 → 发布状态（不写内存）
// ---------------------------------------------------------------------------
// 自检：DLL 自身签名 + 同目录许可证（防止用任意注入器加载本 DLL）
static bool DllSelfCheck() {
    char path[MAX_PATH] = { 0 };
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&DllSelfCheck, &self);
    if (!self || !GetModuleFileNameA(self, path, MAX_PATH)) return false;
    if (!crc::VerifySigned(path)) return false;

    char dir[MAX_PATH];
    _snprintf_s(dir, sizeof(dir), _TRUNCATE, "%s", path);
    char* slash = strrchr(dir, '\\');
    if (slash) *slash = 0;
    char info[64] = { 0 };
    return lic::Load(dir, info, sizeof(info)) == lic::ST_VALID;
}

// 运行期自校验：代码被改或有调试器 → 停止写入
static void GuardTick() {
    static DWORD last = 0, interval = 3000;
    DWORD now = GetTickCount();
    if (now - last < interval) return;
    last = now;
    // 随机间隔（3~9 秒），避免被据固定节奏定位
    interval = 3000 + (GetTickCount() % 6000);
    if (guard::TextChanged() || guard::DebuggerPresent()) {
        diag::DLOGE("D901", "安全检查失败（代码被改/调试器），已停止写入");
        InterlockedExchange(&g_stopping, 1);
    }
}

// ===== \u5d29\u6e83\u5faa\u73af\u9632\u62a4 =====
// \u591a\u6b21\u5d29\u6e83\u4f1a\u88ab CrashSight \u4e0a\u62a5\u3001\u4e5f\u4f1a\u7d2f\u79ef\u5f02\u5e38\u4fe1\u53f7\u3002
// \u505a\u6cd5\uff1a\u542f\u52a8\u65f6\u5199\u4e00\u4e2a\u6807\u8bb0\uff0c\u6b63\u5e38\u9000\u51fa\u65f6\u5220\u9664\uff1b
// \u4e0b\u6b21\u542f\u52a8\u53d1\u73b0\u6807\u8bb0\u4ecd\u5728 \u2192 \u4e0a\u6b21\u662f\u5d29\u6e83\u9000\u51fa \u2192 \u8ba1\u6570 +1\u3002
// \u8fde\u7eed 3 \u6b21 \u2192 \u672c\u6b21\u53ea\u8bfb\uff0c\u4e0d\u505a\u4efb\u4f55\u5199\u5165\u4e0e hook\u3002
static char g_crashFlag[MAX_PATH] = { 0 };

static void CrashDir(char* out, int cap) {
    HMODULE m = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&CrashDir, &m);
    char full[MAX_PATH] = { 0 };
    if (m) GetModuleFileNameA(m, full, MAX_PATH);
    char* slash = strrchr(full, '\\');
    if (slash) *slash = 0;
    _snprintf_s(out, cap, _TRUNCATE, "%s", full[0] ? full : ".");
}

static int CrashBreaker() {
    char dir[MAX_PATH] = { 0 };
    CrashDir(dir, MAX_PATH);
    char hard[MAX_PATH] = { 0 }, cnt[MAX_PATH] = { 0 };
    _snprintf_s(hard, sizeof(hard), _TRUNCATE, "%s\\_dmm_crash.hard", dir);
    _snprintf_s(cnt,  sizeof(cnt),  _TRUNCATE, "%s\\_dmm_crash.cnt",  dir);

    int crashes = 0;
    FILE* f = nullptr;
    if (fopen_s(&f, cnt, "r") == 0 && f) { if (fscanf_s(f, "%d", &crashes) != 1) crashes = 0; fclose(f); }

    // 上次是不是真崩溃：只看 hard 标记
    FILE* hf = nullptr;
    bool hardCrash = (fopen_s(&hf, hard, "r") == 0 && hf);
    if (hf) fclose(hf);
    if (hardCrash) {
        DeleteFileA(hard);
        ++crashes;
        diag::DLOGE("D094", "上次为硬崩溃，累计 %d 次", crashes);
    } else if (crashes != 0) {
        diag::DLOGI("D094", "上次退出无硬崩溃，计数归零（原 %d）", crashes);
        crashes = 0;
    }

    if (fopen_s(&f, cnt, "w") == 0 && f) { fprintf(f, "%d", crashes); fclose(f); }
    return crashes;
}


static void CrashClear() {
    if (g_crashFlag[0]) DeleteFileA(g_crashFlag);
    char dir[MAX_PATH] = { 0 };
    CrashDir(dir, MAX_PATH);
    char cnt[MAX_PATH] = { 0 };
    _snprintf_s(cnt, sizeof(cnt), _TRUNCATE, "%s\\_dmm_crash.cnt", dir);
    FILE* f = nullptr;
    if (fopen_s(&f, cnt, "w") == 0 && f) { fprintf(f, "0"); fclose(f); }
}

// \u5ba1\u67e5 M4\uff1a\u52a0\u8f7d Manifest \u5e76\u4e0e\u5b9e\u9645 GameAssembly \u6807\u8bc6\u6bd4\u5bf9\u3002
// \u4e0d\u5339\u914d / \u7f3a\u5931 \u2192 \u53ea\u8bfb\uff0c\u4e0d\u5199\u4e0d hook\uff0c\u907f\u514d\u7528\u65e7\u504f\u79fb\u5199\u65b0\u7248\u672c\u3002
static void LoadManifestOrReadOnly() {
    char path[MAX_PATH] = { 0 };
    char dir[MAX_PATH] = { 0 };
    GetModuleFileNameA(g_selfModule, dir, MAX_PATH);
    char* slash = strrchr(dir, '\\');
    if (slash) *slash = 0;
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\SR_DMM.manifest", dir);

    manifest::State st = manifest::Load(path);
    if (st == manifest::M_NONE || st == manifest::M_PARSE_ERROR) {
        InterlockedExchange(&g_readOnly, 1);
        ptrmode::SetReadOnly(true);
        BridgeLog("WARN \u7f3a Manifest\uff0c\u5df2\u964d\u4e3a\u53ea\u8bfb");
        return;
    }
    manifest::Identity id = { 0, 0, 0 };
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (ga) {
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)ga;
        IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)((BYTE*)ga + dos->e_lfanew);
        id.sizeOfImage = nt->OptionalHeader.SizeOfImage;
        id.timeDateStamp = nt->FileHeader.TimeDateStamp;
        id.checksum = nt->OptionalHeader.CheckSum;
    }
    st = manifest::Check(id);
    if (st == manifest::M_MISMATCH) {
        InterlockedExchange(&g_readOnly, 1);
        ptrmode::SetReadOnly(true);
        BridgeLog("WARN \u6e38\u620f\u7248\u672c\u4e0e Manifest \u4e0d\u5339\u914d\uff0c\u5df2\u964d\u4e3a\u53ea\u8bfb");
    }
}

static DWORD WINAPI Worker(LPVOID) {
    PinSelf();
    guard::SnapText();
    if (!DllSelfCheck()) {
        diag::Init("cheat");
        diag::DLOGE("D901", "DLL 自检失败（签名或许可证），不做任何写入");
        InterlockedExchange(&g_stopping, 1);   // 停止所有写入与动作
        InterlockedExchange(&g_readOnly, 1);
        ptrmode::SetReadOnly(true);
        return 0;
    }
    if (!BridgeInit()) {
        InterlockedExchange(&g_readOnly, 1);
        ptrmode::SetReadOnly(true);
        BridgeLog("ERR 共享内存布局/版本不匹配：只做只读诊断");
    }
    if (g_shm && g_shm->logPath[0]) diag::SetPath(g_shm->logPath);
    diag::Init("cheat");
    diag::DLOGI("D001", "SR_DMM %s built %s", DMM_VERSION_STR, DMM_BUILD_TIME);
    if (!g_shm) { diag::DLOGE("D901", "共享内存映射失败，放弃"); return 0; }

    // ===== 懒初始化：用户没下达任何指令前，不做任何"动作”——
    // 不装钩子、不读密钥、不扫内存，只等待。降低"什么都没开也被发现"的暴露。
    {
        static bool s_waitLogged = false;
        while (!g_armed && !g_stopping) {
            if (g_shm) {
                // 审查 R-08：纯动作（扫描/自检/导出）也必须能唤醒调度，
                // 不能只靠"功能开关"这个电平信号。
                if (g_shm->cmd.actionId) { g_armed = 1; break; }
                for (int i = 0; i < DMM_MAX_ID; ++i) {
                    if (g_shm->cmd.on[i]) { g_armed = 1; break; }
                }
            }
            if (g_armed) break;
            if (!s_waitLogged) { s_waitLogged = true; diag::DLOGI("D002", "待命令状态：未装钩子、未读内存"); }
        Sleep(200);
        }
        if (g_stopping) return 0;
    }
    if (g_shm && g_shm->cmd.actionId) diag::DLOGI("D002b", "因动作指令 %u 而唤醒", g_shm->cmd.actionId);
    __try { HideCurrentThread(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    {
        int c = CrashBreaker();
        if (c >= 3) {
            InterlockedExchange(&g_readOnly, 1);
            ptrmode::SetReadOnly(true);
            diag::DLOGE("D094", "连续崩溃 %d 次，本次进入只读模式（不写、不 hook）", c);
            BridgeLog("WARN 连续崩溃 %d 次，已降为只读", c);
        }
    }

    // 退出钩子：已被命令，可以装了
    __try { InstallExitHooks(); } __except (EXCEPTION_EXECUTE_HANDLER) {}


    LoadManifestOrReadOnly();

    bool modOk = false;
    for (int i = 0; i < 300 && !modOk; ++i) { modOk = ptrmode::InitModule(); if (!modOk) Sleep(200); }
    if (!modOk) { SetStage(1, "模块初始化失败"); }
    else {
        SetStage(1, "引擎就绪");
        int n = il2::Init();
        diag::DLOGI("D020", "il2cpp 导出=%d ready=%d", n, (int)il2::Ready());
        SetStage(2, "解析密钥环");
        for (int i = 0; i < 300 && !ptrmode::InitKeys(); ++i) Sleep(200);
        if (!ptrmode::InitKeys()) BridgeLog("ERR 密钥环失败，数值功能不可用");
        else SetStage(3, "密钥环就绪");
        __try { InstallMainThreadHook(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        __try { InstallMsgHook(); }        __except (EXCEPTION_EXECUTE_HANDLER) {}
#if DM_WIPE_PE
        __try { WipeHeaders(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
#endif
    }

    float baseSpeed = 0.0f, baseFog = 0.0f;
    for (;;) {
        if (g_stopping) return 0;
        GuardTick();
        {
            static DWORD hb0 = 0;
            DWORD now0 = GetTickCount();
            if (false) {
                hb0 = now0;
                diag::DLOGI("D070", "心跳 inst=%08X mt=%u slot=%u keys=%u",
                            (unsigned)ptrmode::Inst(), (unsigned)g_mtTicks,
                            (unsigned)ptrmode::KeysPtr(), (unsigned)ptrmode::MaxIdx());
            }
        }
        if (!ptrmode::Inst()) {
            // 主线程钩子未触发时的兜底：用已知 RVA 定位类槽位（纯内存，不调 il2cpp）
            __try {
                // 先用 il2cpp 拿到真实类指针，再按值扫槽位（不依赖硬编码 RVA）
                DWORD k = ptrmode::ga_class();
                if (!k) {
                    void* kk = il2::FindClass("", "PlayerController");
                    if (!kk) kk = il2::FindClass("UnityEngine", "PlayerController");
                    if (kk) { ptrmode::set_class((DWORD)kk); k = (DWORD)kk;
                              diag::DLOGI("D031g", "il2cpp 类指针=%08X", k); }
                }
                if (!ptrmode::pc_slot() && k) {
                    DWORD slot = 0;
                    if (ptrmode::FindSlotByValue(k, &slot)) { ptrmode::set_pc_slot(slot);
                        diag::DLOGI("D031f", "PlayerController 按值命中槽位=%08X", slot); }
                }
                if (!ptrmode::ga_class() && !ptrmode::pc_slot()) ptrmode::FindPcSlot();
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
            __try { ptrmode::InitInst(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
            BridgePublish(0, 0, 0, 0, baseSpeed, baseFog);
            Sleep(200);
            continue;
        }
        if (!g_offsetsOk) {
            g_offsetsOk = SelfCheckOffsets();
            if (!g_offsetsOk) { Sleep(2000); continue; }
            SetStage(5, "就绪");
        }
        if (baseSpeed <= 0.0f) baseSpeed = ptrmode::Speed();
        if (baseFog <= 0.0f)   baseFog   = ptrmode::Fog();
        BridgePublish(ptrmode::Life(), ptrmode::MaxLife(), ptrmode::Speed(), ptrmode::Fog(), baseSpeed, baseFog);

        // 主线程心跳（10 秒一次）：一行看出钩子与写入是否在工作
        {
            static DWORD hb = 0;
            DWORD now = GetTickCount();
            if (now - hb > 30000) {
                hb = now;
                            // 网络观测摘要（只读，供抓包分析）
            {
                unsigned op = 0, ip = 0; unsigned long long ob = 0, ib = 0;
                NetStats(&op, &ob, &ip, &ib);
                char np[MAX_PATH];
                _snprintf_s(np, sizeof(np), _TRUNCATE, "%s\\net_summary.txt", ExeDir());
                FILE* nf = nullptr;
                if (fopen_s(&nf, np, "w") == 0 && nf) {
                    fprintf(nf, "\u4e0a\u884c\u5305=%u \u5b57\u8282=%llu\n\u4e0b\u884c\u5305=%u \u5b57\u8282=%llu\n", op, ob, ip, ib);
                    fclose(nf);
                }
            }
diag::DLOGI("D070", "心跳 mt=%u mainTid=%u lastTick=%ums inst=%08X on=%d",
                            (unsigned)g_mtTicks, (unsigned)g_mainTid,
                            (unsigned)(g_lastTick ? now - g_lastTick : 0),
                            (unsigned)ptrmode::Inst(),
                            (int)(g_shm ? g_shm->cmd.on[0] : 0));
            }
        }
        // 主线程 300ms 没干活才兜底写入
        if (g_lastTick == 0 || GetTickCount() - g_lastTick > 300) {
            if (ApplyBegin()) {
                DmmCmd cmd = BridgePoll();
                __try { ApplyFeatures(cmd); } __except (EXCEPTION_EXECUTE_HANDLER) {}
                ApplyEnd();
            }
        }
        Sleep(50);
    }
}

// ===== \u5d29\u6e83\u5b9a\u4f4d\uff1a\u672a\u5904\u7406\u5f02\u5e38\u8fc7\u6ee4\u5668 =====
static LONG WINAPI DmCrashFilter(EXCEPTION_POINTERS* ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    DWORD addr = (DWORD)ep->ExceptionRecord->ExceptionAddress;
    char mod[MAX_PATH] = "?";
    HMODULE h = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)addr, &h) && h) {
        GetModuleFileNameA(h, mod, MAX_PATH);
    }
    DWORD rva = h ? (addr - (DWORD)h) : 0;
    {
        // 只有真正的未处理异常才写硬崩溃标记，
        // 强杀进程 / 正常退出都不会写，避免误锁只读。
        char dir[MAX_PATH] = { 0 };
        GetModuleFileNameA(g_selfModule, dir, MAX_PATH);
        char* sl = strrchr(dir, '\\');
        if (sl) *sl = 0;
        char hp[MAX_PATH] = { 0 };
        _snprintf_s(hp, sizeof(hp), _TRUNCATE, "%s\\_dmm_crash.hard", dir);
        FILE* hf = nullptr;
        if (fopen_s(&hf, hp, "w") == 0 && hf) { fprintf(hf, "%lu", GetTickCount()); fclose(hf); }
    }
    diag::DLOGE("D092", "\u672a\u5904\u7406\u5f02\u5e38 code=0x%08X addr=%08X \u6a21\u5757=%s+0x%X",
                code, addr, mod, rva);
    return EXCEPTION_EXECUTE_HANDLER;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hMod);
        hSelf = hMod;
        g_selfModule = hMod;
        SetUnhandledExceptionFilter(DmCrashFilter);
        // 注意：不要用带项目名的命名内核对象（可被枚举）。
        // 用 GUID 派生的无意义名，且只做一次信号。
        {
            // 必须与 GUI 使用同一协议名（DMM_ATTACH_EVENT_PREFIX + pid），
            // 否则 GUI 等不到信号，会反复超时并重复注入。
            char evName[80];
            _snprintf_s(evName, sizeof(evName), _TRUNCATE, "%s%lu",
                        DMM_ATTACH_EVENT_PREFIX, GetCurrentProcessId());
            HANDLE hev = CreateEventA(nullptr, TRUE, FALSE, evName);
            if (hev) { SetEvent(hev); CloseHandle(hev); }
        }
        g_hSettings = CreateThread(nullptr, 0, SettingsThread, nullptr, 0, nullptr);
        g_hWorker   = CreateThread(nullptr, 0, Worker, nullptr, 0, &g_tidWorker);
    } else if (reason == DLL_PROCESS_DETACH) {
        __try { Shutdown(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    return TRUE;
}

// 扫描 Lock/Vault 相关类并统计实例数（结果写到运行目录 scan_objects.txt）
static void DoScanObjects(int kind) {
    (void)kind;
    static char buf[32768];
    buf[0] = 0;
    static const char* kwsDefault[] = { "Lock", "Vault", "Weapon", "Prop", "Store", "Task" };
    char kwCustom[32] = { 0 };
    if (g_shm && g_shm->scanKeyword[0]) lstrcpynA(kwCustom, g_shm->scanKeyword, sizeof(kwCustom));
    const char* kws[6];
    int kwCount = 6;
    if (kwCustom[0]) { kws[0] = kwCustom; kwCount = 1; }
    else { for (int d = 0; d < 6; ++d) kws[d] = kwsDefault[d]; }
    int total = 0;
    for (int k = 0; k < kwCount; ++k) {
        int used = (int)strlen(buf);
        total += il2::ScanClassesByKeyword(kws[k], buf + used, (int)sizeof(buf) - used);
    }
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\scan_objects.txt", ExeDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") == 0 && f) { fputs(buf, f); fclose(f); }
    if (g_shm) {
        lstrcpynA(g_shm->scanText, buf, sizeof(g_shm->scanText));
        InterlockedIncrement(&g_shm->scanDone);
    }
    diag::DLOGI("D081", "scan done, %d classes", total);
    BridgeLog("OK scan: %d classes", total);
}

// 调试写入：类名 + 偏移 + 值，写第一个实例
static void DoDebugWrite() {
    if (!g_shm) return;
    char cls[64] = { 0 };
    lstrcpynA(cls, g_shm->dbgClass, sizeof(cls));
    DWORD off = (DWORD)g_shm->dbgOffset;
    float val = (float)g_shm->dbgValueX100 / 100.0f;
    if (!cls[0]) { BridgeLog("ERR 请填类名"); return; }

    void* arr = il2::FindObjectsOfType(cls);
    if (!arr) { BridgeLog("ERR 找不到类 %s", cls); return; }
    DWORD len = 0, obj = 0;
    __try { len = *(DWORD*)((DWORD)arr + 0xC); obj = *(DWORD*)((DWORD)arr + 0x10); }
    __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog("ERR 读取实例失败"); return; }
    if (!len || !obj) { BridgeLog("ERR %s 无实例", cls); return; }

    DWORD addr = obj + off;
    bool ok = ptrmode::WriteFieldAuto(addr, val);
    float rb = ptrmode::ReadPlainF(addr);
    diag::DLOGI("D082", "调试写入 %s+0x%X = %.2f ok=%d 读回=%.3f", cls, off, val, (int)ok, rb);
    BridgeLog(ok ? "OK 写入 %s+0x%X=%.2f 读回 %.3f" : "ERR 写入失败", cls, off, val, rb);
}

// 调试读取：类名 + 偏移，同时给出「按 EncFloat 解」和「按明文 float 解」两个值
static void DoDebugRead() {
    if (!g_shm) return;
    char cls[64] = { 0 };
    lstrcpynA(cls, g_shm->dbgClass, sizeof(cls));
    DWORD off = (DWORD)g_shm->dbgOffset;
    if (!cls[0]) { BridgeLog("ERR 请填类名"); return; }

    void* arr = il2::FindObjectsOfType(cls);
    if (!arr) { BridgeLog("ERR 找不到类 %s", cls); return; }
    DWORD len = 0, obj = 0;
    __try { len = *(DWORD*)((DWORD)arr + 0xC); obj = *(DWORD*)((DWORD)arr + 0x10); }
    __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog("ERR 读取实例失败"); return; }
    if (!len || !obj) { BridgeLog("ERR %s 无实例", cls); return; }

    DWORD addr = obj + off;
    float plain = ptrmode::ReadPlainF(addr);
    float enc   = ptrmode::DecField(addr);
    g_shm->dbgReadX100 = (long)(enc * 100.0f);
    diag::DLOGI("D083", "调试读取 %s+0x%X enc=%.3f plain=%.3f", cls, off, enc, plain);
    BridgeLog("OK %s+0x%X enc=%.3f plain=%.3f", cls, off, enc, plain);
}

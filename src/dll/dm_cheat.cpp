// dm_cheat.cpp - 注入件主流程（指针模式，不调用任何 il2cpp API）
// ---------------------------------------------------------------------------
// 文件导航（按出现顺序；新增代码请放到对应区块内，不要插队）
//   1. 共享内存协议     BridgeInit / BridgeLog / BridgePoll / BridgePublish / TakeFlag / SetStage
//   2. 功能表与写入     FeatureDesc / ReadFeature / WriteFeature / ComputeValue / ApplyFeatures / RestoreAll
//   3. 导出与探测       DumpIl2cppMethods / DumpIl2cppMetadata / DumpBrms / DoDumpFields
//   4. 网络钩子         InstallNetHooks / PatchIatOf（IAT 级 send/WSASend/LoadLibrary）
//   5. 主线程钩子       Hook_PeekMessageW → MainThreadWork → ApplyFeatures
//   6. 自检与校准       SelfCheckOffsets / SelfTestFeatures / AutoCalibrate
//   7. 诊断探针         FieldWatch / AutoWriteProbe / AutoSweepMatch / ProbeRuntimeObjects
//   8. 反检测           PinSelf / HideCurrentThread / 擦 PE 头 / PEB 摘链
//   9. Worker 主循环     解析 → 阶段机 → 命令轮询 → 发布状态
//  10. DllMain          进程附加/分离
// 拆分建议见 docs/MAINTENANCE.md §五（技术债 #1）
// ---------------------------------------------------------------------------
#include "dm_ptr.h"
#include "dm_il2cpp.h"
#include "dm_meta.h"
#include "dm_move.h"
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
// 共享内存（GUI 状态/命令通道）
// ---------------------------------------------------------------------------
static HANDLE     g_shmMap = nullptr;
static DmmShared* g_shm = nullptr;
static volatile long g_paused = 0;      // 1 = 暂停功能写入（自检/校准时，RAII 自动复位）
static volatile long g_mtEnabled = 1;   // 主线程调度开关（设置页可关）
static volatile long g_mtAlive = 0;     // 主线程调度是否已就绪
static volatile long g_readOnly = 0;    // 1 = 共享内存布局/版本不匹配，只做只读诊断，不写游戏内存

// 自检/校准期间暂停写入用。之前手工置位，任何提前 return 都会把暂停永久留下，
// 导致之后所有功能"静默失效"（这是功能全无效的真正原因之一）。
struct PauseGuard {
    PauseGuard()  { InterlockedExchange(&g_paused, 1); }
    ~PauseGuard() { InterlockedExchange(&g_paused, 0); }
};
static HWND     g_gameWnd = nullptr;
static UINT_PTR g_mtTimer = 0;
static WNDPROC  g_origWndProc = nullptr;
static long       g_lastSeq = 0;
static DWORD      g_lastPublish = 0;

static void BridgeLog(const char* fmt, ...) {
    if (!g_shm) return;
    char body[160];
    va_list ap; va_start(ap, fmt); _vsnprintf(body, sizeof(body) - 1, fmt, ap); va_end(ap);
    body[sizeof(body) - 1] = 0;
    // 原子取槽位：两个线程（Worker / SettingsThread）都会写日志，非原子自增会互相覆盖
    uint32_t i = (uint32_t)InterlockedIncrement((volatile LONG*)&g_shm->logCount) - 1;
    char* slot = g_shm->log[i % 48];
    memset(slot, 0, sizeof(g_shm->log[0]));
    strncpy_s(slot, sizeof(g_shm->log[0]), body, _TRUNCATE);
}

static bool BridgeInit() {
    g_shmMap = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(DmmShared), DMM_SHM_NAME);
    if (!g_shmMap) return false;
    g_shm = (DmmShared*)MapViewOfFile(g_shmMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(DmmShared));
    if (!g_shm) return false;
    if (g_shm->magic == DMM_SHM_MAGIC) {
        uint32_t mine = DmmLayoutHash();
        if (g_shm->layoutHash == 0) {
            g_shm->layoutHash = mine;                 // GUI 还没写，先占位
        } else if (g_shm->layoutHash != mine) {
            diag::DLOGE("D009", "布局指纹不一致: DLL=%08X GUI=%08X（GUI/DLL 不是同一次编译）",
                        mine, g_shm->layoutHash);
            g_shm->stage = 9;
            return false;
        }
    }
    if (g_shm->magic == DMM_SHM_MAGIC && g_shm->version != DMM_SHM_VER) {
        diag::DLOGE("D009", "共享内存版本不匹配: DLL=%u GUI=%u", DMM_SHM_VER, g_shm->version);
        return false;
    }
    if (g_shm->magic != DMM_SHM_MAGIC) {
        memset(g_shm, 0, sizeof(DmmShared));
        g_shm->magic = DMM_SHM_MAGIC;
        g_shm->version = DMM_SHM_VER;
    }
    g_shm->pid = GetCurrentProcessId();
    return true;
}

static DmmCmd BridgePoll() {
    DmmCmd c = { 0 };
    if (!g_shm) return c;
    // 关键：功能开关是"状态"，必须每次读取当前值（电平触发）。
    // 之前只在 seq 变化时返回数据，导致 seq 被消费后后续全部返回空命令，
    // ApplyFeatures 看到 on[]=0 就把刚开启的功能当成关闭并还原 -> 功能永久无效。
    for (int f = 0; f < F_COUNT; ++f) {
        c.on[f]  = g_shm->cmd.on[f];
        c.val[f] = g_shm->cmd.val[f];
    }
    c.restoreAll = g_shm->cmd.restoreAll;
    c.seq = g_shm->cmd.seq;
    return c;
}

// 脉冲命令：原子取走，避免两个线程同时执行同一个动作、并发写同一个文件
static inline long TakeFlag(volatile long* p) { return InterlockedExchange(p, 0); }

static void BridgePublish(float life, float maxLife, float speed, float fog,
                          float baseSpeed, float baseFog) {
    if (!g_shm) return;
    g_shm->ready       = ptrmode::Inst() ? 1u : 0u;
    g_shm->keysOk      = (ptrmode::KeysPtr() != 0 && ptrmode::MaxIdx() != 0) ? 1u : 0u;
    g_shm->maxKeyIndex = ptrmode::MaxIdx();
    g_shm->selfAddr    = ptrmode::Inst();
    g_shm->selfLife    = life;
    g_shm->selfMaxLife = maxLife;
    g_shm->selfSpeed   = speed;
    g_shm->selfFog     = fog;
    g_shm->baseSpeed   = baseSpeed;
    g_shm->baseFog     = baseFog;
    InterlockedIncrement((volatile LONG*)&g_shm->frame);
}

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
            diag::DLOGI("D120", "PEB unlinked self=%p", (void*)self);
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// 主流程
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// 功能实现：base 值在首次开启时记录，关闭时还原
// ---------------------------------------------------------------------------
static float g_base[F_COUNT] = { 0 };
static bool  g_captured[F_COUNT] = { false };

// 偏移自检：四个 Properties 指针必须都可读，否则拒绝写入
static bool SelfCheckOffsets() {
    DWORD inst = ptrmode::Inst();
    if (!inst) { diag::DLOGE("D200", "自检失败: Inst 为空"); BridgeLog("ERR 偏移自检: 无玩家对象"); return false; }
    struct { const char* name; DWORD off; } chk[] = {
        { "MovementProperties", ptrmode::GetMoveOff()   },
        { "ViewProperties",     ptrmode::GetViewOff()   },
        { "BattleProperties",   ptrmode::GetBattleOff() },
        { "TalentProperties",   ptrmode::GetTalentOff() },
    };
    for (int i = 0; i < 4; ++i) {
        DWORD sub = ptrmode::ReadPtr(inst + chk[i].off);
        if (!sub) {
            diag::DLOGE("D201", "自检失败: %s @0x%X 为空", chk[i].name, chk[i].off);
            BridgeLog("ERR 偏移自检: %s 无效", chk[i].name);
            return false;
        }
    }
    diag::DLOGI("D202", "偏移自检通过 (0x%X/0x%X/0x%X/0x%X)",
                ptrmode::GetMoveOff(), ptrmode::GetViewOff(), ptrmode::GetBattleOff(), ptrmode::GetTalentOff());
    BridgeLog("OK 偏移自检通过");
    return true;
}

// ---------------------------------------------------------------------------
// 功能表：与 GUI 同源（dm_shared.h 的 DMM_FEATURES）
// ---------------------------------------------------------------------------
enum FieldKind { FK_ABS = 0, FK_PCT = 1 };
struct FeatureDesc { int id; DWORD objSlot; DWORD fieldOff; int kind; float lo, hi, def; int mode; };

#define DMM_AS_DESC(id, sec, label, unit, desc, slot, off, kind, lo, hi, def, mode) { id, slot, off, kind, lo, hi, def, mode },
static const FeatureDesc g_fd[] = { DMM_FEATURES(DMM_AS_DESC) };
static const int FD_N = (int)(sizeof(g_fd) / sizeof(g_fd[0]));

static const FeatureDesc* FindDesc(int id) {
    for (int i = 0; i < FD_N; ++i) if (g_fd[i].id == id) return &g_fd[i];
    return nullptr;
}

static bool  g_offsetsOk = false;      // 偏移自检结果

static float g_lastWritten[F_COUNT] = { 0 };
static int   g_failCount[F_COUNT] = { 0 };
static long  g_rbTotal[F_COUNT] = { 0 };     // 写入次数
static long  g_rbRevert[F_COUNT] = { 0 };    // 读回发现被游戏改回的次数
static DWORD g_rbLastReport = 0;
static volatile long g_writeTrace = 0;   // 1 = 记录前 20 次写入的 before/after
static long g_traceCount = 0;

static DWORD g_lastApply = 0;

// 还原所有已开启的功能（退出/安全模式用）
static void RestoreAllFeatures() {
    if (g_paused) {
        static DWORD pLast = 0;
        DWORD pNow = GetTickCount();
        if (pNow - pLast > 5000) { pLast = pNow; BridgeLog("WARN 功能写入被暂停（自检/校准未结束）"); }
        return;
    }
    DWORD self = ptrmode::Inst();
    if (!self || !g_offsetsOk) return;
    for (int i = 0; i < FD_N; ++i) {
        const FeatureDesc& d = g_fd[i];
        if (!g_captured[d.id]) continue;
        ptrmode::SetFieldOn(self, d.objSlot, d.fieldOff, g_base[d.id]);
        g_captured[d.id] = false;
        g_lastWritten[d.id] = 0;
    }
}

// 读当前值（按表）
static float ReadFeature(const FeatureDesc& d, DWORD pc) {
    if (d.objSlot == 0) return 0.0f;
    return ptrmode::GetFieldOn(pc, d.objSlot, d.fieldOff);
}
// 写当前值（按表，PCT 类自动乘基准）
// 全工程唯一的"功能写入"入口：只读模式下直接丢弃，底层 EncF 还有第二道闸
static void WriteFeature(const FeatureDesc& d, DWORD pc, float target) {
    if (d.objSlot == 0) return;
    if (g_readOnly || ptrmode::ReadOnly()) return;
    ptrmode::SetFieldOn(pc, d.objSlot, d.fieldOff, target);
}

// 计算最终写入值：百分比换算 → 限幅 → 抖动
static float ComputeValue(const FeatureDesc& d, float base, float want, float last) {
    float v = (d.kind == FK_PCT) ? base * (want / 100.0f) : want;
    // 无去抖：每次都写（去抖会让结果字段在被重算后"永远不写"）
    // 不加抖动：写死目标值，便于观察是否被游戏回写
    if (v < d.lo) v = d.lo;
    if (v > d.hi) v = d.hi;
    return v;
}

static void ApplyFeatures(const DmmCmd& cmd) {
    if (g_paused) {
        static DWORD pLast = 0;
        DWORD pNow = GetTickCount();
        if (pNow - pLast > 5000) { pLast = pNow; BridgeLog("WARN 功能写入被暂停（自检/校准未结束）"); }
        return;
    }
    DWORD self = ptrmode::Inst();
    if (g_readOnly) return;
    if (!self || !g_offsetsOk) return;

    if (cmd.restoreAll) {
        for (int i = 0; i < FD_N; ++i) {
            const FeatureDesc& d = g_fd[i];
            if (!g_captured[d.id]) continue;
            WriteFeature(d, self, g_base[d.id]);
            g_captured[d.id] = false;
            g_lastWritten[d.id] = 0;
            g_failCount[d.id] = 0;
        }
        if (g_shm) { g_shm->cmd.restoreAll = 0; for (int i = 0; i < F_COUNT; ++i) g_shm->cmd.on[i] = 0; }
        return;
    }

    DWORD now = GetTickCount();
    // 每 120ms 一轮：对被游戏重算的字段形成"持续压制"，同时统计被改回次数
    g_lastApply = now;   // 无节流：每次进入都写

    DWORD targets[1] = { self }; int tn = 1;


    for (int i = 0; i < FD_N; ++i) {
        const FeatureDesc& d = g_fd[i];

        if (!cmd.on[d.id]) {
            if (g_captured[d.id]) {
                WriteFeature(d, self, g_base[d.id]);
                g_captured[d.id] = false;
                g_lastWritten[d.id] = 0;
            }
            continue;
        }
        if (!g_captured[d.id]) {
            g_base[d.id] = ReadFeature(d, self);
            if (g_base[d.id] <= 0.0f) g_base[d.id] = 1.0f;
            g_captured[d.id] = true;
        }
        float want = (float)cmd.val[d.id];
        if (want <= 0.0f) want = d.def;

        if (d.mode == 1) {                         // 位置驱动的功能
            bool moved = move::Tick(want);
            static DWORD lastLog = 0;
            DWORD t = GetTickCount();
            if (t - lastLog > 3000) { lastLog = t; BridgeLog("MOVE 倍率=%d%% 推进=%s", (int)want, moved ? "是" : "否"); }
            continue;
        }
        float v = ComputeValue(d, g_base[d.id], want, g_lastWritten[d.id]);
        if (v < 0.0f) continue;
        float preRaw = ReadFeature(d, self);
        for (int t = 0; t < tn; ++t) WriteFeature(d, targets[t], v);
        // 读回统计
        {
            static float dummy;
            (void)dummy;
            float chk = ReadFeature(d, self);
            ++g_rbTotal[d.id];
            if ((chk > v ? chk - v : v - chk) > (v * 0.05f + 0.001f)) ++g_rbRevert[d.id];
        }
        if ((g_writeTrace || g_traceCount < 10) && g_traceCount < 20) {
            ++g_traceCount;
            float post = ReadFeature(d, self);
            BridgeLog("TRACE 功能%d obj+0x%X+0x%X: %.3f -> %.3f (读回 %.3f)",
                      d.id, d.objSlot, d.fieldOff, preRaw, v, post);
        }
        g_lastWritten[d.id] = v;

        // 读回校验：写进去没生效说明偏移/加密链路有问题，连续 3 次就自动关闭该功能
        float back = ReadFeature(d, self);
        float diff = back > v ? (back - v) : (v - back);
        float tol  = (v > 1.0f ? v : 1.0f) * 0.05f;    // 允许 5% 误差（游戏自身也在改）
        if (diff > tol) {
            if (++g_failCount[d.id] >= 10) {
                BridgeLog("WARN 功能 %d 读回不一致（已尝试 %d 次，继续尝试）", d.id, g_failCount[d.id]);
                diag::DLOGE("D190", "功能 %d 写入校验失败 %d 次，禁用", d.id, g_failCount[d.id]);
                g_captured[d.id] = false;
                g_failCount[d.id] = 0;
                if (g_shm) g_shm->cmd.on[d.id] = 0;
            }
        } else {
            g_failCount[d.id] = 0;
        }
    }
}



// ---------------------------------------------------------------------------
// 基础工具
// ---------------------------------------------------------------------------
// 导出目录：优先用 GUI 指定的 outDir，否则退回自身目录
static const char* OutDir() {
    static char d[MAX_PATH] = { 0 };
    if (d[0]) return d;
    if (g_shm && g_shm->outDir[0]) { strncpy_s(d, g_shm->outDir, _TRUNCATE); return d; }
    GetModuleFileNameA(nullptr, d, MAX_PATH);
    char* s = strrchr(d, '\\'); if (s) *s = 0;
    return d;
}

static const char* ExeDir() {
    static char d[MAX_PATH] = { 0 };
    if (d[0]) return d;
    GetModuleFileNameA(nullptr, d, MAX_PATH);
    char* s = strrchr(d, '\\');
    if (s) *s = 0;
    return d;
}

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
// 导出：BRMS（静态加密，只能运行时取）与 il2cpp 元数据
// ---------------------------------------------------------------------------
static void DumpBrms() {
    HMODULE brms = GetModuleHandleA("BRMS.dll");
    if (!brms) brms = GetModuleHandleA("brms.dll");
    if (!brms) { diag::DLOGE("D140", "BRMS 未加载"); BridgeLog("ERR BRMS 未加载"); return; }

    DWORD base = (DWORD)(uintptr_t)brms;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    DWORD size = nt->OptionalHeader.SizeOfImage;

    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\brms_dump_%lu.bin", OutDir(), GetCurrentProcessId());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "wb") != 0 || !f) { BridgeLog("ERR 无法创建 BRMS dump"); return; }
    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    DWORD written = 0;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        DWORD va = sec[i].VirtualAddress;
        DWORD vs = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        if (!vs || va >= size) continue;
        if (va + vs > size) vs = size - va;
        __try { fwrite((const void*)(base + va), 1, vs, f); written += vs; }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    fclose(f);
    diag::DLOGI("D145", "BRMS dump %u 字节", written);
    BridgeLog("OK BRMS 已导出 %u KB", written / 1024);
}

static void DumpIl2cppMetadata() {
    SYSTEM_INFO si; GetSystemInfo(&si);
    DWORD addr = (DWORD)(uintptr_t)si.lpMinimumApplicationAddress;
    DWORD maxA = (DWORD)(uintptr_t)si.lpMaximumApplicationAddress;
    while (addr < maxA) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi))) break;
        DWORD base = (DWORD)(uintptr_t)mbi.BaseAddress, size = (DWORD)mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && size > 0x100000) {
            __try {
                const BYTE* p = (const BYTE*)base;
                for (DWORD i = 0; i + 32 < size; i += 4) {
                    if (p[i] != 0xAF || p[i+1] != 0x1B || p[i+2] != 0xB1 || p[i+3] != 0xFA) continue;
                    int ver = *(const int*)(p + i + 4);
                    if (ver < 20 || ver > 40) continue;
                    DWORD len = size - i;
                    if (len > 96u * 1024 * 1024) len = 96u * 1024 * 1024;
                    char path[MAX_PATH];
                    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\il2cpp_meta_%lu.dat", OutDir(), GetCurrentProcessId());
                    FILE* f = nullptr;
                    if (fopen_s(&f, path, "wb") == 0 && f) {
                        fwrite(p + i, 1, len, f);
                        fclose(f);
                        diag::DLOGI("D150", "元数据 dump ver=%d %u 字节", ver, len);
                        BridgeLog("OK 元数据已导出 %u KB", len / 1024);
                        return;
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        DWORD next = base + size;
        if (next <= addr) break;
        addr = next;
    }
    diag::DLOGE("D151", "未找到 il2cpp 元数据特征");
    BridgeLog("ERR 未找到元数据特征");
}

// ---------------------------------------------------------------------------
// 热键线程（独立于 Worker 状态）
// ---------------------------------------------------------------------------
static volatile int g_dumpBrmsReq = 0, g_dumpMetaReq = 0;

static void SetStage(int stage, const char* note) {
    if (g_shm) { g_shm->stage = (uint32_t)stage; BridgeLog("%s", note); }
    diag::DLOGI("D160", "stage=%d %s", stage, note);
}


#if DM_DIAG
static void ProbeRuntimeObjects(DWORD pc);        // 定义在文件后部，按名查 m_Body/m_SpeedForAnimator 等
#endif
static void DoDumpFields() {
    char p1[MAX_PATH], p2[MAX_PATH];
    _snprintf_s(p1, sizeof(p1), _TRUNCATE, "%s\\fields_PlayerController.txt", OutDir());
    _snprintf_s(p2, sizeof(p2), _TRUNCATE, "%s\\fields_LocalPlayer.txt", OutDir());
    bool a = false;
    if (ptrmode::Inst()) a = ptrmode::DumpInstanceChain(p1);
    if (!a) a = ptrmode::DumpHeapInstances(p1);          // Inst 为空 -> 堆扫描
    if (!a) a = ptrmode::DumpClassFields("PlayerController", p1);
    if (ptrmode::Inst()) {
        char pp[MAX_PATH];
        _snprintf_s(pp, sizeof(pp), _TRUNCATE, "%s\\probe_subobjects.txt", OutDir());
        ptrmode::ProbeSubObjects(pp);
        BridgeLog("OK 子对象探测 -> probe_subobjects.txt");
    }
#if DM_DIAG
    if (ptrmode::Inst()) ProbeRuntimeObjects(ptrmode::Inst());   // 按字段名查运行时对象（meta 模块）
#endif
    bool b = ptrmode::DumpClassFields("LocalPlayerController", p2);
    if (!b) b = ptrmode::DumpClassFields("PlayerControllerLocal", p2);
    if (!b) b = ptrmode::DumpClassFields("SelfPlayerController", p2);
    if (a || b) BridgeLog("OK 字段表已导出");
    else        BridgeLog("ERR 字段表导出失败（类槽位未找到）");
}

// ---------------------------------------------------------------------------
// 网络钩子（IAT 级）：BRMS 上报拦截 + 游戏收发观测
// 不写 trampoline：直接改目标模块导入表，原指针保存后透传
// ---------------------------------------------------------------------------
typedef UINT_PTR DmmSocket;
struct DmmWSABuf { ULONG len; char* buf; };

typedef int (WINAPI* PFN_send)(DmmSocket, const char*, int, int);
typedef int (WINAPI* PFN_sendto)(DmmSocket, const char*, int, int, const void*, int);
typedef int (WINAPI* PFN_WSASend)(DmmSocket, DmmWSABuf*, ULONG, ULONG*, ULONG, void*, void*);
typedef int (WINAPI* PFN_WSASendTo)(DmmSocket, DmmWSABuf*, ULONG, ULONG*, ULONG, const void*, int, void*, void*);
typedef int (WINAPI* PFN_recv)(DmmSocket, char*, int, int);
typedef int (WINAPI* PFN_recvfrom)(DmmSocket, char*, int, int, void*, int*);
typedef int (WINAPI* PFN_WSARecvFrom)(DmmSocket, DmmWSABuf*, ULONG, ULONG*, ULONG*, void*, int*, void*, void*);
typedef int (WINAPI* PFN_WSARecv)(DmmSocket, DmmWSABuf*, ULONG, ULONG*, ULONG*, void*, void*);

static PFN_send     g_o_send = nullptr;
static PFN_sendto   g_o_sendto = nullptr;
static PFN_WSASend  g_o_WSASend = nullptr;
static PFN_WSASendTo g_o_WSASendTo = nullptr;
static PFN_recv     g_o_recv = nullptr;
static PFN_sendto   g_o_sendto2 = nullptr;
static PFN_recvfrom g_o_recvfrom = nullptr;
static PFN_WSARecvFrom g_o_WSARecvFrom = nullptr;
static PFN_WSASendTo g_o_WSASendTo2 = nullptr;
static PFN_WSARecv  g_o_WSARecv = nullptr;
// 真实函数统一从 ws2_32 导出解析：避免不同模块从不同 DLL(wsock32/mswsock) 导入时调错
static HMODULE g_ws2 = nullptr;
static int     g_ws2Ready = 0;

static void EnsureWs2() {
    if (g_ws2Ready) return;
    g_ws2 = LoadLibraryA("ws2_32.dll");
    if (g_ws2) {
        g_o_send      = (PFN_send)GetProcAddress(g_ws2, "send");
        g_o_sendto    = (PFN_sendto)GetProcAddress(g_ws2, "sendto");
        g_o_WSASend   = (PFN_WSASend)GetProcAddress(g_ws2, "WSASend");
        g_o_WSASendTo = (PFN_WSASendTo)GetProcAddress(g_ws2, "WSASendTo");
        g_o_recv      = (PFN_recv)GetProcAddress(g_ws2, "recv");
        g_o_recvfrom  = (PFN_recvfrom)GetProcAddress(g_ws2, "recvfrom");
        g_o_WSARecv   = (PFN_WSARecv)GetProcAddress(g_ws2, "WSARecv");
    }
    g_ws2Ready = 1;
}



static volatile long g_blockReport = 0;    // 1 = 丢弃 BRMS 出站包
static volatile long g_outHits = 0, g_inHits = 0;
static volatile long g_netLog = 1;         // 是否记录（默认开）

// 判断调用方是否是 BRMS（只拦它的出站包，别动游戏自己的流量）
static bool CallerIsBrms() {
    void* ra = _ReturnAddress();
    HMODULE m = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)ra, &m)) return false;
    char path[MAX_PATH] = { 0 };
    GetModuleFileNameA(m, path, MAX_PATH);
    const char* name = strrchr(path, 92);
    name = name ? name + 1 : path;
    return _stricmp(name, "brms.dll") == 0;
}

static void HexHead(const char* p, int n, char* out, int cap) {
    int w = 0;
    for (int i = 0; i < n && i < 8 && w + 3 < cap; ++i)
        w += _snprintf_s(out + w, cap - w, _TRUNCATE, "%02X ", (unsigned char)p[i]);
    out[w] = 0;
}

static int WINAPI Hook_send(DmmSocket s, const char* buf, int len, int flags) {
    EnsureWs2();
    InterlockedIncrement(&g_outHits);
    if (g_netLog && (g_outHits <= 5 || g_outHits % 40 == 0)) {
        char hx[40]; HexHead(buf, len, hx, sizeof(hx));
        BridgeLog("OUT send %d B [%s]", len, hx);
    }
    if (g_blockReport && CallerIsBrms()) return len;
    return g_o_send ? g_o_send(s, buf, len, flags) : -1;
}

static int WINAPI Hook_WSASend(DmmSocket s, DmmWSABuf* b, ULONG n, ULONG* sent,
                               ULONG fl, void* ov, void* fn) {
    InterlockedIncrement(&g_outHits);
    if (g_netLog && (g_outHits <= 5 || g_outHits % 40 == 0)) {
        ULONG total = 0;
        for (ULONG i = 0; i < n; ++i) total += b[i].len;
        char hx[40]; HexHead(b[0].buf, (int)b[0].len, hx, sizeof(hx));
        BridgeLog("OUT wsasend %u B [%s]", total, hx);
    }
    if (g_blockReport && CallerIsBrms()) {
        if (ov == nullptr) {                       // 同步调用：可直接伪装成功
            ULONG total = 0;
            for (ULONG i = 0; i < n; ++i) total += b[i].len;
            if (sent) *sent = total;
            return 0;
        }
        // overlapped：不透传也不伪造完成事件，避免调用方等 IOCP 卡死
        BridgeLog("WARN overlapped WSASend 放行（拦截模式仅支持同步发送）");
    }
    return g_o_WSASend ? g_o_WSASend(s, b, n, sent, fl, ov, fn) : -1;
}

static int WINAPI Hook_sendto(DmmSocket s, const char* buf, int len, int fl, const void* to, int tolen) {
    EnsureWs2();
    InterlockedIncrement(&g_outHits);
    if (g_netLog && (g_outHits <= 5 || g_outHits % 40 == 0)) {
        char hx[40]; HexHead(buf, len, hx, sizeof(hx));
        BridgeLog("OUT sendto %d B [%s]", len, hx);
    }
    return g_o_sendto2 ? g_o_sendto2(s, buf, len, fl, to, tolen) : -1;
}

static int WINAPI Hook_WSASendTo(DmmSocket s, DmmWSABuf* b, ULONG n, ULONG* sent, ULONG fl,
                                 const void* to, int tolen, void* ov, void* fn) {
    EnsureWs2();
    InterlockedIncrement(&g_outHits);
    if (g_netLog && (g_outHits <= 5 || g_outHits % 40 == 0)) {
        ULONG total = 0;
        for (ULONG i = 0; i < n; ++i) total += b[i].len;
        char hx[40]; HexHead(b[0].buf, (int)b[0].len, hx, sizeof(hx));
        BridgeLog("OUT wsasendto %u B [%s]", total, hx);
    }
    return g_o_WSASendTo2 ? g_o_WSASendTo2(s, b, n, sent, fl, to, tolen, ov, fn) : -1;
}

static int WINAPI Hook_recvfrom(DmmSocket s, char* buf, int len, int fl, void* from, int* fromlen) {
    EnsureWs2();
    int r = g_o_recvfrom ? g_o_recvfrom(s, buf, len, fl, from, fromlen) : -1;
    InterlockedIncrement(&g_inHits);
    if (g_netLog && r > 0 && (g_inHits <= 5 || g_inHits % 60 == 0)) {
        char hx[40]; HexHead(buf, r, hx, sizeof(hx));
        BridgeLog("IN  recvfrom %d B [%s]", r, hx);
    }
    return r;
}

static int WINAPI Hook_recv(DmmSocket s, char* buf, int len, int flags) {
    EnsureWs2();
    int r = g_o_recv ? g_o_recv(s, buf, len, flags) : -1;
    InterlockedIncrement(&g_inHits);
    if (g_netLog && r > 0 && (g_inHits <= 5 || g_inHits % 60 == 0)) {
        char hx[40]; HexHead(buf, r, hx, sizeof(hx));
        BridgeLog("IN  recv %d B [%s]", r, hx);
    }
    return r;
}

static int WINAPI Hook_WSARecv(DmmSocket s, DmmWSABuf* b, ULONG n, ULONG* got,
                               ULONG* fl, void* ov, void* fn) {
    EnsureWs2();
    int r = g_o_WSARecv ? g_o_WSARecv(s, b, n, got, fl, ov, fn) : -1;
    InterlockedIncrement(&g_inHits);
    if (g_netLog && got && *got && (g_inHits <= 5 || g_inHits % 60 == 0))
        BridgeLog("IN  wsarecv %u B", *got);
    return r;
}

// 在模块导入表里替换函数
static int PatchIatOf(HMODULE mod, const char* dll, const char* fn, void* hook, void** orig) {
    DWORD base = (DWORD)(uintptr_t)mod;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    DWORD impRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!impRva) return 0;
    int patched = 0;
    IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + impRva);
    for (; imp->Name; ++imp) {
        const char* dn = (const char*)(base + imp->Name);
        if (_stricmp(dn, dll) != 0) continue;
        IMAGE_THUNK_DATA* th = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        IMAGE_THUNK_DATA* iat = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; th->u1.AddressOfData; ++th, ++iat) {
            if (th->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
            IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + th->u1.AddressOfData);
            if (strcmp((const char*)ibn->Name, fn) != 0) continue;
            DWORD old = 0;
            if (!VirtualProtect(&iat->u1.Function, 4, PAGE_READWRITE, &old)) continue;
            if (orig && !*orig) *orig = (void*)(uintptr_t)iat->u1.Function;
            iat->u1.Function = (DWORD)(uintptr_t)hook;
            VirtualProtect(&iat->u1.Function, 4, old, &old);
            ++patched;
        }
    }
    return patched;
}

static void PatchModule(HMODULE m, int* total) {
    if (!m) return;
    const char* dlls[] = { "WS2_32.dll", "ws2_32.dll", "WSOCK32.dll", "wsock32.dll", "MSWSOCK.dll", "mswsock.dll" };
    for (int i = 0; i < 6; ++i) {
        *total += PatchIatOf(m, dlls[i], "send",       (void*)Hook_send,       (void**)&g_o_send);
        *total += PatchIatOf(m, dlls[i], "WSASend",    (void*)Hook_WSASend,    (void**)&g_o_WSASend);
        *total += PatchIatOf(m, dlls[i], "recv",       (void*)Hook_recv,       (void**)&g_o_recv);
        *total += PatchIatOf(m, dlls[i], "WSARecv",    (void*)Hook_WSARecv,    (void**)&g_o_WSARecv);
        *total += PatchIatOf(m, dlls[i], "sendto",     (void*)Hook_sendto,     (void**)&g_o_sendto2);
        *total += PatchIatOf(m, dlls[i], "WSASendTo",  (void*)Hook_WSASendTo,  (void**)&g_o_WSASendTo2);
        *total += PatchIatOf(m, dlls[i], "recvfrom",   (void*)Hook_recvfrom,   (void**)&g_o_recvfrom);
    }
}

static void InstallNetHooks() {
    int total = 0, mods = 0;

    // 1) 先扫已知重点模块
    const char* named[] = { "BRMS.dll", "brms.dll", "GameAssembly.dll", "UnityPlayer.dll" };
    for (int i = 0; i < 4; ++i) {
        HMODULE m = GetModuleHandleA(named[i]);
        if (m) { PatchModule(m, &total); ++mods; }
    }
    PatchModule(GetModuleHandleA(nullptr), &total); ++mods;

    // 2) 再扫全部已加载模块（动态解析/延迟加载的情况只有这样才能覆盖）
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W me = { sizeof(me) };
        if (Module32FirstW(snap, &me)) {
            do { PatchModule((HMODULE)me.modBaseAddr, &total); ++mods; } while (Module32NextW(snap, &me));
        }
        CloseHandle(snap);
    }

    diag::DLOGI("D180", "网络钩子安装 %d 处，扫描 %d 个模块", total, mods);
    if (total) BridgeLog("OK 网络钩子 %d 处（%d 模块）", total, mods);
    else       BridgeLog("ERR 全部模块都没有 ws2_32/wsock32 导入（走动态解析）");
}

static void AutoCalibrate();
static void SelfTestFeatures(bool writeTest);
static void ProbeBrmsImports();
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
// 方案A 骨架：按"值域特征"自动识别 Movement / Battle 子对象
// ---------------------------------------------------------------------------
static void AutoCalibrate() {
    PauseGuard pg;
    DWORD inst = ptrmode::Inst();
    if (!inst) { BridgeLog("ERR 校准失败：Inst 为空"); return; }

    int foundMv = -1, foundBt = -1;
    float mvSpeed = 0, btLife = 0, btMax = 0;

    for (DWORD off = 0x80; off <= 0x140; off += 4) {
        DWORD sub = ptrmode::ReadPtr(inst + off);
        if (!sub) continue;
        float f8  = ptrmode::DecField(sub + 0x10);   // 生命（实测 +0x10）
        float f10 = ptrmode::DecField(sub + 0x18);   // 上限（实测 +0x18）
        float f18 = 0.0f;

        // Movement：+0x08 是速度（1~20），且 +0x28 是跳跃初速（3~15）
        float jv = ptrmode::DecField(sub + 0x28);
        if (foundMv < 0 && f8 > 1.0f && f8 < 20.0f && jv > 2.0f && jv < 16.0f) {
            foundMv = (int)off; mvSpeed = f8;
        }
        // Battle：+0x08 与 +0x10 都在 10~2000 且接近（生命/上限）
        if (foundBt < 0 && f8 > 10.0f && f8 < 2000.0f && f10 > 10.0f && f10 < 2000.0f) {
            float d = f8 > f10 ? f8 - f10 : f10 - f8;
            if (d < f10 * 0.5f) { foundBt = (int)off; btLife = f8; btMax = f10; }
        }
    }

    // 在 Battle 里找 life / maxLife 的具体偏移（两个相近值）
    DWORD lifeOff = 0x10, maxOff = 0x18;
    if (foundBt >= 0) {
        DWORD sub = ptrmode::ReadPtr(inst + foundBt);
        float best = 1e9f;
        for (DWORD o = 0x10; o <= 0x40; o += 8) {
            float a = ptrmode::DecField(sub + o);
            float b2 = ptrmode::DecField(sub + o + 8);
            if (a <= 1.0f || a > 5000.0f || b2 <= 1.0f || b2 > 5000.0f) continue;
            float d = a > b2 ? a - b2 : b2 - a;
            if (d < a * 0.3f && d < best) { best = d; lifeOff = o; maxOff = o + 8; }
        }
    }

    if (foundMv >= 0 && foundBt >= 0) {
        ptrmode::SetOffsets((DWORD)foundMv, 0, (DWORD)foundBt, 0, lifeOff, maxOff);
        if (g_shm) {
            g_shm->offMove = foundMv; g_shm->offBattle = foundBt;
            g_shm->offLife = (long)lifeOff; g_shm->offMax = (long)maxOff;
        }
        BridgeLog("OK 校准完成: mv=0x%X bt=0x%X life=0x%X max=0x%X", foundMv, foundBt, lifeOff, maxOff);
    } else if (foundMv >= 0) {
        ptrmode::SetOffsets((DWORD)foundMv, 0, 0, 0, 0, 0);
        if (g_shm) g_shm->offMove = foundMv;
        BridgeLog("OK 校准: Movement @0x%X (speed=%.2f)", foundMv, mvSpeed);
    } else if (foundBt >= 0) {
        ptrmode::SetOffsets(0, 0, (DWORD)foundBt, 0, lifeOff, maxOff);
        if (g_shm) { g_shm->offBattle = foundBt; g_shm->offLife = (long)lifeOff; g_shm->offMax = (long)maxOff; }
        BridgeLog("OK 校准: Battle @0x%X (life=%.0f max=%.0f)", foundBt, btLife, btMax);
    } else {
        BridgeLog("ERR 校准: 未识别到子对象（请进对局后再试）");
    }
    g_offsetsOk = false;                 // 触发用新偏移重新自检
}


// ---------------------------------------------------------------------------
// 功能自检：逐个试写 → 读回 → 还原，报告每个功能是否真的能写进内存
// ---------------------------------------------------------------------------
// writeTest=false：只验证指针链与字段可读（不写内存，零风险）
// writeTest=true ：试写 5% 后立即还原（能确认偏移是否真的对，但有写入痕迹）
static void SelfTestFeatures(bool writeTest) {
    PauseGuard pg;                                 // 自动复位
    DWORD self = ptrmode::Inst();
    if (!self) { BridgeLog("ERR 自检失败：Inst 为空"); return; }
    int ok = 0, bad = 0;
    for (int i = 0; i < FD_N; ++i) {
        const FeatureDesc& d = g_fd[i];
        float before = ReadFeature(d, self);
        if (!writeTest) {
            bool readable = (before != 0.0f) || (d.objSlot && ptrmode::ReadPtr(self + d.objSlot));
            if (readable) { ++ok;  BridgeLog("OK 只读 功能%d: %.2f", d.id, before); }
            else          { ++bad; BridgeLog("ERR 只读 功能%d: 不可读", d.id); }
            continue;
        }
        float target = (d.kind == FK_PCT)
                     ? (before > 0 ? before * 1.05f : d.def)   // 只动 5%，安全
                     : (before > 0 ? before * 1.05f : d.def);
        WriteFeature(d, self, target);
        Sleep(20);
        float after = ReadFeature(d, self);
        WriteFeature(d, self, before);                          // 立即还原
        Sleep(10);
        bool changed = (after > before ? after - before : before - after) > (before * 0.01f + 0.001f);
        if (changed) { ++ok;  BridgeLog("OK 自检 功能%d: %.2f -> %.2f 可写", d.id, before, after); }
        else         { ++bad; BridgeLog("ERR 自检 功能%d: %.2f 未变化", d.id, before); }
    }
    BridgeLog("自检完成：可写 %d 个，失败 %d 个", ok, bad);
}


// ---------------------------------------------------------------------------
// 探测 BRMS 的运行时导入表（内存里已解密，静态文件是密文）
// 只读，不改任何字节；用于判定"拦截上报"该挂在哪一层
// ---------------------------------------------------------------------------
static void ProbeBrmsImports() {
    HMODULE brms = GetModuleHandleA("BRMS.dll");
    if (!brms) brms = GetModuleHandleA("brms.dll");
    if (!brms) { BridgeLog("ERR BRMS 未加载"); return; }

    DWORD base = (DWORD)(uintptr_t)brms;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) { BridgeLog("ERR BRMS 头异常"); return; }
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    DWORD impRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!impRva) { BridgeLog("ERR BRMS 无导入表"); return; }

    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\brms_imports.txt", OutDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") != 0 || !f) return;

    int dllCount = 0, fnCount = 0;
    const char* want[] = { "EncryptMessage", "InitializeSecurityContextW", "AcquireCredentialsHandleW",
                           "getaddrinfo", "connect", "send", "WSASend", "LoadLibraryA", "LoadLibraryW",
                           "InternetOpenW", "WinHttpSendRequest" };
    int wantHit[11] = { 0 };

    __try {
        IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + impRva);
        for (; imp->Name; ++imp) {
            const char* dll = (const char*)(base + imp->Name);
            if (!dll || (DWORD)dll < base) break;
            fprintf(f, "\n[%s]\n", dll);
            ++dllCount;
            IMAGE_THUNK_DATA* th = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
            for (; th->u1.AddressOfData; ++th) {
                if (th->u1.Ordinal & IMAGE_ORDINAL_FLAG) { fprintf(f, "  #%d\n", (int)(th->u1.Ordinal & 0xFFFF)); continue; }
                IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + th->u1.AddressOfData);
                const char* fn = (const char*)ibn->Name;
                if ((DWORD)fn < base) break;
                fprintf(f, "  %s\n", fn);
                ++fnCount;
                for (int k = 0; k < 11; ++k)
                    if (strcmp(fn, want[k]) == 0) wantHit[k] = 1;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fprintf(f, "\n[异常] 读取导入表失败\n");
    }
    fclose(f);
    diag::DLOGI("D240", "BRMS 导入: %d 个 DLL, %d 个函数 -> %s", dllCount, fnCount, path);

    // 结论汇总到顶栏
    BridgeLog("BRMS 导入 %d 库 %d 函数", dllCount, fnCount);
    const char* label[11] = { "EncryptMessage(schannel)", "InitSecContext", "AcquireCred",
                             "getaddrinfo", "connect", "send", "WSASend",
                             "LoadLibraryA", "LoadLibraryW", "InternetOpenW", "WinHttp" };
    for (int k = 0; k < 11; ++k)
        if (wantHit[k]) BridgeLog("  命中: %s", label[k]);
}


// ---------------------------------------------------------------------------
// BRMS 动态解析拦截
// 证据：brms_imports.txt 显示 BRMS 只静态导入 kernel32!LoadLibraryA，
//       网络/加密 API 全部 GetProcAddress 动态取 -> IAT 钩 ws2_32 根本无效
// 做法：钩 BRMS 自己的 LoadLibraryA/W 与 GetProcAddress（这两个是静态导入的）
// ---------------------------------------------------------------------------
typedef HMODULE (WINAPI* PFN_LLA)(LPCSTR);
typedef HMODULE (WINAPI* PFN_LLW)(LPCWSTR);
typedef FARPROC (WINAPI* PFN_GPA)(HMODULE, LPCSTR);

static PFN_LLA g_o_LLA = nullptr;
static PFN_LLW g_o_LLW = nullptr;
static PFN_GPA g_o_GPA = nullptr;
static volatile long g_resolveHits = 0;

static const char* kWhitelist[] = {
    "send", "sendto", "WSASend", "WSASendTo", "recv", "recvfrom", "WSARecv",
    "getaddrinfo", "GetAddrInfoW", "connect", "WSAConnect", "WSAIoctl",
    "EncryptMessage", "InitializeSecurityContextW", "InitializeSecurityContextA",
};
static const int kWhiteN = sizeof(kWhitelist) / sizeof(kWhitelist[0]);

static FARPROC WINAPI Hook_GetProcAddress(HMODULE mod, LPCSTR name) {
    FARPROC r = g_o_GPA ? g_o_GPA(mod, name) : nullptr;
    if (!name) return r;
    for (int i = 0; i < kWhiteN; ++i) {
        if (strcmp(name, kWhitelist[i]) == 0) {
            InterlockedIncrement(&g_resolveHits);
            if (g_resolveHits <= 20)
                BridgeLog("BRMS 解析: %s -> %08X", name, (DWORD)(uintptr_t)r);
            break;
        }
    }
    return r;
}

static HMODULE WINAPI Hook_LoadLibraryA(LPCSTR path) {
    HMODULE m = g_o_LLA ? g_o_LLA(path) : nullptr;
    if (path && (g_resolveHits < 20))
        BridgeLog("BRMS 加载: %s", path);
    return m;
}

static HMODULE WINAPI Hook_LoadLibraryW(LPCWSTR path) {
    HMODULE m = g_o_LLW ? g_o_LLW(path) : nullptr;
    if (path && (g_resolveHits < 20)) {
        char b[128] = { 0 };
        WideCharToMultiByte(CP_ACP, 0, path, -1, b, 127, nullptr, nullptr);
        BridgeLog("BRMS 加载: %s", b);
    }
    return m;
}

static void InstallBrmsResolveHooks() {
    HMODULE brms = GetModuleHandleA("BRMS.dll");
    if (!brms) brms = GetModuleHandleA("brms.dll");
    if (!brms) { BridgeLog("ERR BRMS 未加载"); return; }
    int n = 0;
    n += PatchIatOf(brms, "kernel32.dll", "LoadLibraryA",   (void*)Hook_LoadLibraryA, (void**)&g_o_LLA);
    n += PatchIatOf(brms, "KERNEL32.dll", "LoadLibraryA",   (void*)Hook_LoadLibraryA, (void**)&g_o_LLA);
    n += PatchIatOf(brms, "kernel32.dll", "LoadLibraryW",   (void*)Hook_LoadLibraryW, (void**)&g_o_LLW);
    n += PatchIatOf(brms, "KERNEL32.dll", "LoadLibraryW",   (void*)Hook_LoadLibraryW, (void**)&g_o_LLW);
    n += PatchIatOf(brms, "kernel32.dll", "GetProcAddress", (void*)Hook_GetProcAddress, (void**)&g_o_GPA);
    n += PatchIatOf(brms, "KERNEL32.dll", "GetProcAddress", (void*)Hook_GetProcAddress, (void**)&g_o_GPA);
    diag::DLOGI("D250", "BRMS 动态解析钩子 %d 处", n);
    BridgeLog(n ? "OK 已钩住 BRMS 的 LoadLibrary/GetProcAddress" : "ERR BRMS 解析钩子未挂上");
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

static void ApplyFeatures(const DmmCmd& cmd);   // 前置声明

static void MainThreadWork() {
    if (!g_shm) return;
    if (g_shm->cmd.quit) return;       // GUI 正在退出，不再动内存
    DmmCmd cmd = BridgePoll();
    ApplyFeatures(cmd);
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
    diag::DLOGI("D272", "主线程调度(窗口) hwnd=%p timer=%u", g_gameWnd, (unsigned)g_mtTimer);
    BridgeLog("OK 主线程调度已就绪（窗口 WM_TIMER，无 IAT 修改）");
}


// ---------------------------------------------------------------------------
// 自动写入探针：就绪 3 秒后，DLL 自己写一次再读回，不需要用户点任何按钮。
// 目的：把"命令通道没通" 与 "写入通道坏了" 两种可能彻底分开。
// ---------------------------------------------------------------------------
static DWORD g_probedInst = 0;      // 已探测过的实例（换局重探）

#if DM_DIAG
static void AutoWriteProbe() {
    DWORD self = ptrmode::Inst();
    if (!self || !g_offsetsOk) { BridgeLog("PROBE 跳过：Inst/偏移未就绪"); return; }

    BridgeLog("PROBE 对局态: inst=%08X life=%.1f/%.1f speed=%.2f",
              self, ptrmode::Life(), ptrmode::MaxLife(), ptrmode::SpeedResult());
    for (int i = 0; i < FD_N && i < 4; ++i) {
        const FeatureDesc& d = g_fd[i];
        float before = ReadFeature(d, self);
        if (before <= 0.0f) { BridgeLog("PROBE 功能%d 基准值=0，跳过", d.id); continue; }
        float target = before * 1.25f;
        PauseGuard pg;                       // 期间主循环不插手
        WriteFeature(d, self, target);
        Sleep(30);
        float after = ReadFeature(d, self);
        WriteFeature(d, self, before);       // 立即还原
        Sleep(10);
        bool ok = (after > before ? after - before : before - after) > before * 0.02f;
        BridgeLog("PROBE 功能%d slot=0x%X off=0x%X: %.3f -> %.3f (读回 %.3f) %s",
                  d.id, d.objSlot, d.fieldOff, before, target, after, ok ? "写入有效" : "写入被覆盖/无效");
        diag::DLOGI("D275", "PROBE 功能%d %.3f->%.3f 读回 %.3f", d.id, before, target, after);
    }
    BridgeLog("PROBE 结束：若上面显示'写入被覆盖'，说明该字段每帧重算；若'写入有效'但游戏无感，说明字段选错");
}


// ---------------------------------------------------------------------------
// 自动偏移扫描：进入对局后，逐个候选字段写入 base*1.5，按时间采样读回，
// 自动分类为「可持续 / 被重算 / 无响应」，并观察速度结果值是否跟着变。
// 全程自动，不需要用户操作；每局推进若干个候选，结果写 autotest.txt。
// ---------------------------------------------------------------------------
struct SweepCand { DWORD slot; DWORD off; const char* name; };
static const SweepCand kSweep[] = {
    { 0x9C, 0x08, "Movement.speed(result)"  },
    { 0x9C, 0x10, "Movement.rate1"          },
    { 0x9C, 0x18, "Movement.rate2"          },
    { 0x9C, 0x20, "Movement.rate3"          },
    { 0x9C, 0x28, "Movement.jumpPower"      },
    { 0x9C, 0x30, "Movement.jumpGap"        },
    { 0x9C, 0x38, "Movement.jumpInterval"   },
    { 0xA0, 0x08, "View.v8"                 },
    { 0xA0, 0x10, "View.v10"                },
    { 0xA0, 0x18, "View.v18"                },
    { 0xA8, 0x08, "Talent.v8"               },
};
static const int kSweepN = sizeof(kSweep) / sizeof(kSweep[0]);
static int g_sweepIdx = 0;
static DWORD g_sweepInst = 0;

static void SweepReport(const char* line) {
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\autotest.txt", OutDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "a") == 0 && f) { fputs(line, f); fputc('\n', f); fclose(f); }
    BridgeLog("%s", line);
}

#endif
#if DM_DIAG
static void AutoSweepMatch() {
    DWORD pc = ptrmode::Inst();
    if (!pc) return;
    if (g_sweepInst != pc) {
        g_sweepInst = pc; g_sweepIdx = 0;
        char head[192];
        _snprintf_s(head, sizeof(head), _TRUNCATE,
                    "=== 对局开始 inst=%08X life=%.1f speed=%.2f ===",
                    pc, ptrmode::Life(), ptrmode::SpeedResult());
        SweepReport(head);
    }
    if (g_sweepIdx >= kSweepN) return;

    const SweepCand& k = kSweep[g_sweepIdx++];
    float base = ptrmode::GetFieldOn(pc, k.slot, k.off);
    if (base <= 0.0f || base > 100000.0f) {
        char l[192];
        _snprintf_s(l, sizeof(l), _TRUNCATE, "%-24s slot=0x%X off=0x%02X 基准=%.3f 跳过(值不合理)", k.name, k.slot, k.off, base);
        SweepReport(l);
        return;
    }
    float target = base * 1.5f;
    float spd0 = ptrmode::SpeedResult();

    PauseGuard pg;                                  // 独占写入，主循环不插手
    ptrmode::SetFieldOn(pc, k.slot, k.off, target);
    Sleep(50);  float r50  = ptrmode::GetFieldOn(pc, k.slot, k.off);
    Sleep(450); float r500 = ptrmode::GetFieldOn(pc, k.slot, k.off);
    Sleep(1500); float r2s = ptrmode::GetFieldOn(pc, k.slot, k.off);
    float spd1 = ptrmode::SpeedResult();
    ptrmode::SetFieldOn(pc, k.slot, k.off, base);   // 立即还原
    Sleep(20);

    bool keep = (r2s > target * 0.9f && r2s < target * 1.1f);
    bool partial = (!keep && (r500 > target * 0.9f));
    const char* cls = keep ? "可持续(上游候选)" : (partial ? "半衰(部分重算)" : "被重算(结果字段)");

    char line[256];
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "%-24s slot=0x%X off=0x%02X base=%8.3f -> %8.3f | r50=%8.3f r500=%8.3f r2s=%8.3f | speed %.3f->%.3f | %s",
                k.name, k.slot, k.off, base, target, r50, r500, r2s, spd0, spd1, cls);
    SweepReport(line);
    diag::DLOGI("D276", "sweep %d/%d slot=0x%X off=0x%02X %s", g_sweepIdx, kSweepN, k.slot, k.off, cls);
}


// ---------------------------------------------------------------------------
// 字段变化监视：每 400ms 采样 Movement/Battle 的若干字段，
// 只有变化超过 5% 才记录（谁跟着人物动，一眼可见）
// ---------------------------------------------------------------------------
#endif
#if DM_DIAG
static void FieldWatch() {
    static float last[16] = { 0 };
    static bool  inited = false;
    DWORD pc = ptrmode::Inst();
    if (!pc) return;

    struct S { DWORD slot; DWORD off; };
    static const S tabs[16] = {
        {0x9C,0x08},{0x9C,0x10},{0x9C,0x18},{0x9C,0x20},
        {0x9C,0x28},{0x9C,0x30},{0x9C,0x38},{0x9C,0x40},
        {0xA0,0x08},{0xA0,0x10},{0xA0,0x18},{0xA0,0x20},
        {0xA4,0x10},{0xA4,0x18},{0xA8,0x08},{0xA8,0x30},
    };
    for (int i = 0; i < 16; ++i) {
        float v = ptrmode::GetFieldOn(pc, tabs[i].slot, tabs[i].off);
        if (!inited) { last[i] = v; continue; }
        float d = v - last[i];
        if (d < 0) d = -d;
        float ref = (last[i] < 0 ? -last[i] : last[i]);
        if (ref > 0.0001f && d > ref * 0.05f) {
            diag::DLOGI("D277", "变化 slot=0x%X off=0x%02X  %.3f -> %.3f",
                        tabs[i].slot, tabs[i].off, last[i], v);
            last[i] = v;
        }
    }
    inited = true;
}


// ---------------------------------------------------------------------------
// 运行时移动对象探针：m_Body / m_SpeedForAnimator / m_PlayerForceMove
// 这三个是玩家身上的"运行时"对象，不是配置快照
// ---------------------------------------------------------------------------
#endif
#if DM_DIAG
static void ProbeRuntimeObjects(DWORD pc) {
    if (!pc) return;
    const char* names[3] = { "m_Body", "m_SpeedForAnimator", "m_PlayerForceMove" };
    for (int i = 0; i < 3; ++i) {
        DWORD off = meta::FieldOffset("PlayerController", names[i], nullptr);
        if (!off) { BridgeLog("OBJ %s: 未找到偏移", names[i]); continue; }
        DWORD val = 0; __try { val = *(DWORD*)(pc + off); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        float f = meta::ReadF(pc, off);
        BridgeLog("OBJ %s @0x%X 值=%08X (float %.3f)", names[i], off, val, f);

        if (!val || val < 0x10000) continue;
        void* k = il2::ObjectClass((void*)val);
        if (!k) continue;
        char path[MAX_PATH];
        _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\fields_%s.txt", OutDir(), names[i]);
        int n = il2::DumpFieldsFull(k, path);
        BridgeLog("OBJ %s 类=%s 字段 %d 个 -> fields_%s.txt", names[i], il2::ClassName(k), n, names[i]);
    }
}

#endif   // DM_DIAG 段结束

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
            ApplyFeatures(cmd);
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

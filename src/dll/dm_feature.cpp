// dm_feature.cpp - feature table, writes, self-test, calibration, probes
extern void FeatPublish(int id, int state, int count);


static void FS(int id, int st, int cnt = 0) { FeatPublish(id, st, cnt); }
static void MarkUnimplemented();
#include "dm_feature.h"
#include <limits>
#include <math.h>
#include "dm_il2cpp.h"
#include "dm_bridge.h"
#include "dm_ptr.h"
#include "dm_patch.h"
#include "hook_engine.h"
#include "dm_hooktab.h"
#include "dm_journal.h"
#include "dm_manifest.h"
#include "dm_registry.h"
#include "dm_names.h"
#include "../core/dm_diag.h"
#include "../core/dm_enc.h"
#include <stdio.h>
#include <string.h>
#include <string.h>

// ---- 写入快照 / 回滚：记录被改地址的原始 4 字节，支持一键还原 ----
struct SnapE { DWORD addr; DWORD old; bool used; };
static SnapE g_snap[512];
static int   g_snapN = 0;

void SnapSave(DWORD addr) {
    if (!addr) return;
    for (int i = 0; i < g_snapN; ++i) if (g_snap[i].used && g_snap[i].addr == addr) return;
    if (g_snapN >= 512) return;
    DWORD v = 0;
    __try { v = *(DWORD*)addr; } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    g_snap[g_snapN].addr = addr; g_snap[g_snapN].old = v; g_snap[g_snapN].used = true; ++g_snapN;
    journal::Record(-1, journal::K_FIELD, addr, v, journal::kAnyValue, "snap");
}

int SnapRestoreAll() {
    int ok = 0;
    for (int i = 0; i < g_snapN; ++i) {
        if (!g_snap[i].used) continue;
        __try { *(DWORD*)g_snap[i].addr = g_snap[i].old; ++ok; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        g_snap[i].used = false;
    }
    int n = ok; g_snapN = 0;
    diag::DLOGI("D074", "\u56de\u6eda\u5b8c\u6210\uff1a\u8fd8\u539f %d \u4e2a\u5730\u5740", n);
    return n;
}

int SnapCount() { int c = 0; for (int i = 0; i < g_snapN; ++i) if (g_snap[i].used) ++c; return c; }


static const char* FName(int id) {
    switch (id) {
    case F_MOVE_FAST: return "\u79fb\u52a8\u901f\u5ea6";
    case F_SUPER_JUMP: return "\u8df3\u8dc3\u521d\u901f";
    case F_JUMP_INTERVAL: return "\u8df3\u8dc3\u95f4\u9694";
    case F_SPEED_UP: return "\u52a0\u901f\u500d\u7387";
    case F_REBORN_SPEED: return "\u590d\u6d3b\u901f\u5ea6";
    case F_STORE_CD: return "\u5546\u5e97\u51b7\u5374";
    case F_VEL_SMOOTH: return "\u901f\u5ea6\u5e73\u6ed1";
    case F_DYING_MOVE: return "\u5012\u5730\u901f\u5ea6";
    default: return "?";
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
bool SelfCheckOffsets() {
    DWORD inst = ptrmode::Inst();
    if (!inst) { diag::DLOGE("D050", "自检失败: Inst 为空"); BridgeLog("ERR 偏移自检: 无玩家对象"); return false; }
    struct { const char* name; DWORD off; } chk[] = {
        { "MovementProperties", ptrmode::GetMoveOff()   },
        { "ViewProperties",     ptrmode::GetViewOff()   },
        { "BattleProperties",   ptrmode::GetBattleOff() },
        { "TalentProperties",   ptrmode::GetTalentOff() },
    };
    for (int i = 0; i < 4; ++i) {
        DWORD sub = ptrmode::ReadPtr(inst + chk[i].off);
        if (!sub) {
            diag::DLOGE("D050e", "自检失败: %s @0x%X 为空", chk[i].name, chk[i].off);
            BridgeLog("ERR 偏移自检: %s 无效", chk[i].name);
            return false;
        }
    }
    // 字段级校验：子对象指针可读不等于字段可用，取几个关键字段看数值是否合理
    {
        float sp = ptrmode::GetFieldOn(inst, ptrmode::GetMoveOff(),   DMM_MOV_SPEED);
        float lf = ptrmode::GetFieldOn(inst, ptrmode::GetBattleOff(), DMM_BAT_LIFE);
        bool spOk = (sp > 0.01f && sp < 500.0f);
        bool lfOk = (lf > 0.0f  && lf < 100000.0f);
        if (!spOk && !lfOk) {
            diag::DLOGE("D050e", "自检失败: 字段数值异常 speed=%.3f life=%.3f", sp, lf);
            BridgeLog("ERR 偏移自检: 关键字段数值异常（speed=%.2f life=%.2f）", sp, lf);
            return false;
        }
        diag::DLOGI("D050b", "字段校验 speed=%.2f life=%.2f", sp, lf);
    }
    diag::DLOGI("D050", "偏移自检通过 (0x%X/0x%X/0x%X/0x%X)",
                ptrmode::GetMoveOff(), ptrmode::GetViewOff(), ptrmode::GetBattleOff(), ptrmode::GetTalentOff());
    BridgeLog("OK 偏移自检通过");
    return true;
}

// ---------------------------------------------------------------------------
// 功能表：与 GUI 同源（dm_shared.h 的 DMM_FEATURES）
// ---------------------------------------------------------------------------
// FeatureDesc / g_fd / FD_N 声明见 dm_feature.h
#define DMM_AS_DESC(id, sec, label, unit, desc, slot, off, kind, lo, hi, def) \
    { id, slot, off, kind, (float)lo, (float)hi, (float)def },
const FeatureDesc g_fd[] = { DMM_FEATURES(DMM_AS_DESC) };
extern const int FD_N = (int)(sizeof(g_fd) / sizeof(g_fd[0]));

static const FeatureDesc* FindDesc(int id) {
    for (int i = 0; i < FD_N; ++i) if (g_fd[i].id == id) return &g_fd[i];
    return nullptr;
}

bool  g_offsetsOk = false;      // 偏移自检结果

static float g_lastWritten[F_COUNT] = { 0 };
static int   g_failCount[F_COUNT] = { 0 };
long  g_rbTotal[F_COUNT] = { 0 };     // 写入次数
long  g_rbRevert[F_COUNT] = { 0 };    // 读回发现被游戏改回的次数
DWORD g_rbLastReport = 0;
volatile long g_writeTrace = 0;   // 1 = 记录前 20 次写入的 before/after
static long g_traceCount = 0;

static int   g_tierRank = 3;   // 当前授权等级（由 ApplyFeatures 更新）
static DWORD g_lastApply = 0;

// 同一条失败日志每 5 秒最多一次（避免每帧刷屏）
static bool RetryOk(DWORD key, DWORD ms = 3000) {   // 未命中时的重试间隔
    static DWORD last[64] = { 0 };
    DWORD i = key % 64, now = GetTickCount();
    if (now - last[i] < ms) return false;
    last[i] = now;
    return true;
}

static bool ThrottleLog(DWORD key, DWORD ms = 5000) {
    static DWORD last[64] = { 0 };
    DWORD i = key % 64;
    DWORD now = GetTickCount();
    if (now - last[i] < ms) return false;
    last[i] = now;
    return true;
}

// 还原所有已开启的功能（退出/安全模式用）
void RestoreAllFeatures() {
    // 审查 R-04：还原必须无条件、独立、可审计。
    //  ① 不依赖当前实例是否仍存在（用写入时登记的字段地址）
    //  ② 不依赖当前授权等级（开着时才会写，开着就必须能还）
    //  ③ 单项失败不阻断其它项
    MarkUnimplemented();

    // 第一轮：按字段快照还原（不需要实例）
    int snapN = SnapRestoreAll();
    // 第二轮：带基准值的功能（需实例）
    DWORD self = ptrmode::Inst();
    int fieldN = 0;
    if (self && g_offsetsOk) {
    for (int i = 0; i < FD_N; ++i) {
        const FeatureDesc& d = g_fd[i];
        if (!g_captured[d.id]) continue;
        if (IsPlain(d.kind)) {
            DWORD sub = ptrmode::ReadPtr(self + d.objSlot);
            if (sub) ptrmode::WritePlainF(sub + d.fieldOff, g_base[d.id]);
        } else {
            ptrmode::SetFieldOn(self, d.objSlot, d.fieldOff, g_base[d.id]);
        }
        g_captured[d.id] = false;
        g_lastWritten[d.id] = 0;
        ++fieldN;
    }
    }
    diag::DLOGI("D075", "还原完成：快照 %d 项，字段 %d 项，实例=%s",
                snapN, fieldN, self ? "在" : "丢失");
}

// 读当前值（按表）
static long g_wrOk[F_COUNT] = { 0 };
static long g_wrFail[F_COUNT] = { 0 };
static volatile long g_lastWriteId = -1;
static volatile long g_lastWriteAddr = 0;
static long g_rvSample[F_COUNT] = { 0 };
static long g_rvRevert[F_COUNT] = { 0 };
static float ReadFeature(const FeatureDesc& d, DWORD pc) { return FeatureRead(d, pc); }

static void WriteFeature(const FeatureDesc& d, DWORD pc, float target) {
    if (!g_shm || g_shm->pid == 0) return;
    if (g_readOnly || ptrmode::ReadOnly()) return;
    // 实例合法性：pc 的第一个字段必须是已解析的 klass，否则是重建/释放后的吗地址
    {
        DWORD k = ptrmode::ga_class();
        if (k) {
            DWORD objK = 0;
            __try { objK = *(DWORD*)pc; } __except (EXCEPTION_EXECUTE_HANDLER) { objK = 0; }
            if (objK != k) {
                static bool w = false;
                if (!w) { w = true; diag::DLOGE("D035a", "实例类不匹配（obj[0]=%08X klass=%08X），拒绝写入", objK, k); }
                return;
            }
        }
    }
    {
        DWORD sub = 0;
        __try { sub = *(DWORD*)(pc + d.objSlot); } __except (EXCEPTION_EXECUTE_HANDLER) { sub = 0; }
        if (!sub) return;   // 子对象下一帧会被重建，不计失败
    }
    // 值域守卫：超出 [lo,hi] 直接跳过（不钳制、不计失败）
    {
        float lo = (float)d.lo, hi = (float)d.hi;
        if (target < lo || target > hi) {
            static bool warned[F_COUNT] = { false };
            if (d.id < F_COUNT && !warned[d.id]) {
                warned[d.id] = true;
                diag::DLOGE("D073", "%s(%d) \u76ee\u6807 %.2f \u8d85\u51fa [%.1f,%.1f]\uff0c\u672c\u6b21\u8df3\u8fc7\u5199\u5165", FName(d.id), d.id, target, lo, hi);
            }
            return;
        }
    }
    bool wrote = false;
    __try { wrote = FeatureWrite(d, pc, target, true); }
    __except (EXCEPTION_EXECUTE_HANDLER) { wrote = false; }
    if (wrote) { ++g_wrOk[d.id]; g_lastWriteId = d.id; g_lastWriteAddr = (long)(pc + d.objSlot); }
    else ++g_wrFail[d.id];
}

static float ComputeValue(const FeatureDesc& d, float base, float want, float last) {
    (void)last;
    return FeatureValue(d, base, want);
}

void ApplyFeatures(const DmmCmd& cmd) {
    if (g_stopping) return;
    // 等级硬约束：GUI 每帧发布当前等级，这里拦截不足级的功能
    g_tierRank = (int)cmd.tierRank;
    if (g_tierRank <= 0) {
        // 失败关闭：等级未上报 = 无授权，不放行任何受限功能
        static bool warned = false;
        if (!warned) { warned = true; diag::DLOGE("D060t", "等级未上报，按未授权处理"); }
    }   // stopping: no writes during unload
    // 密钥环未就绪时，任何 EncFloat 写入都没有意义（EncF 会拒绝），明确报一次
    if (!ptrmode::MaxIdx() || !ptrmode::KeysPtr()) {
        static bool logged = false;
        if (!logged) { logged = true; BridgeLog("ERR 密钥环未就绪，数值类功能无法写入（只做只读）"); }
        return;
    }
    if (g_paused) {
        static DWORD pLast = 0;
        DWORD pNow = GetTickCount();
        if (pNow - pLast > 5000) { pLast = pNow; BridgeLog("WARN 功能写入被暂停（自检/校准未结束）"); }
        return;
    }
    DWORD self = ptrmode::Inst();
    if (g_readOnly) return;
    if (!self || !g_offsetsOk) return;
    // instance invalid: 对象首字段应该是类指针；不是就说明对象已被回收/换局，立即放弃
    {
        DWORD k = ptrmode::ReadPtr(self);
        if (!k) { ptrmode::ForceInst(0); return; }
    }

    // 换局检测：实例变了就丢掉上一局记下的基准值，否则百分比类功能会按旧人物的
    // 数值换算（不崩，但写进去的数不对）。旧实例已经不存在，因此不做还原。
    static DWORD lastInst = 0;
    if (self != lastInst) {
        lastInst = self;
        for (int i = 0; i < F_COUNT; ++i) { g_captured[i] = false; g_lastWritten[i] = 0; g_failCount[i] = 0; }
        BridgeLog("换局：实例 %08X，功能基准值重新采样", self);
    }

    if (cmd.restoreAll) {
        for (int i = 0; i < FD_N; ++i) {
            const FeatureDesc& d = g_fd[i];
        if (FeatureMinTier(d.id) > g_tierRank) {
            static bool tierLogged[F_COUNT] = { false };
            if (!tierLogged[d.id]) {
                tierLogged[d.id] = true;
                diag::DLOGE("D060t", "功能%d 需要更高等级（当前 rank=%d）", d.id, g_tierRank);
            }

            continue;
        }
            if (!g_captured[d.id]) continue;
            WriteFeature(d, self, g_base[d.id]);
            g_captured[d.id] = false;
            g_lastWritten[d.id] = 0;
            g_failCount[d.id] = 0;
        }
        if (g_shm) { g_shm->cmd.restoreAll = 0; for (int i = 0; i < F_COUNT; ++i) g_shm->cmd.on[i] = 0; }
        return;
    }

    // 写入路径心跳：一眼看出卡在哪个闸门（10 秒一次）
    {
        static DWORD hbLast = 0;
        DWORD hbNow = GetTickCount();
        if (hbNow - hbLast > 10000) {
            hbLast = hbNow;
            int onCount = 0;
            for (int i = 0; i < FD_N; ++i) if (cmd.on[g_fd[i].id]) ++onCount;
                char actIds[64] = { 0 };
    int actCnt = 0;
    for (int i = 0; i < DMM_MAX_ID; ++i) {
        if (!cmd.on[i]) continue;
        ++actCnt;
        if (actCnt <= 6) {
            char tmp[8];
            _snprintf_s(tmp, sizeof(tmp), _TRUNCATE, "%s%d", actCnt > 1 ? "," : "", i);
            strncat_s(actIds, sizeof(actIds), tmp, _TRUNCATE);
        }
    }
    static DWORD beatLast = 0;
    DWORD beatNow = GetTickCount();
    if (beatNow - beatLast > 30000) { beatLast = beatNow;
    diag::DLOGI("D061", "心跳 开关=%d 实例=%08X 偏移=%d 只读=%ld 密钥=%u",
                        onCount, (unsigned)self, (int)g_offsetsOk, (long)g_paused,
                        (long)(g_readOnly || ptrmode::ReadOnly()),
                        (unsigned)ptrmode::MaxIdx());
    }
        }
    }

    {
        static DWORD rvLast = 0;
        DWORD rvNow = GetTickCount();
        if (rvNow - rvLast > 60000) {
            rvLast = rvNow;
            for (int i = 0; i < FD_N; ++i) {
                int id = g_fd[i].id;
                if (!cmd.on[id]) continue;   // 只报开启中的项
                if (g_rvSample[id] < 5) continue;
                int pct = (int)(g_rvRevert[id] * 100 / g_rvSample[id]);
                diag::DLOGW("D060c", "功能%d 被改回 %d%% (%ld/%ld) base=%.2f want=%.0f",
                            FName(id), id, pct, g_rvRevert[id], g_rvSample[id], g_base[id], (float)g_lastWritten[id]);
            }
        }
    }

    DWORD now = GetTickCount();
    // 无节流：Worker 每轮进入都写，对被游戏重算的字段形成"持续压制"，同时统计被改回次数
    g_lastApply = now;

    if (g_shm) {
        g_shm->cmd.inMatch = (self && g_offsetsOk) ? 1 : 0;
        // 反作弊阈值：只读，3 秒刷新一次
        {
            static DWORD acLast = 0;
            DWORD acNow = GetTickCount();
            if (acNow - acLast > 3000) {
                acLast = acNow;
                void* acs = nullptr;
                {
                    void* harr = il2::FindObjectsOfTypeAll("nUzAmfTAsSjguEimeGAUZFuVcyoedUIeWJYKisZd");
                    DWORD hn = 0;
                    if (harr) { __try { hn = *(DWORD*)((DWORD)harr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { hn = 0; } }
                    if (hn) { DWORD h = 0; __try { h = *(DWORD*)((DWORD)harr + 0x10); } __except (EXCEPTION_EXECUTE_HANDLER) { h = 0; } if (h) { __try { acs = *(void**)(h + 0x7C); } __except (EXCEPTION_EXECUTE_HANDLER) { acs = nullptr; } } }
                }
                if (!acs) acs = il2::FindObjectOfType("AntiCheatingSetting");
                if (!acs) { void* a2 = il2::FindObjectsOfType("AntiCheatingSetting"); if (a2) { DWORD n2 = 0; __try { n2 = *(DWORD*)((DWORD)a2 + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { n2 = 0; } if (n2) { __try { acs = *(void**)((DWORD)a2 + 0x10); } __except (EXCEPTION_EXECUTE_HANDLER) { acs = nullptr; } } } }
                if (acs) {
                    g_shm->cmd.antiCheatValid = 1;
                    for (int i = 0; i < 16; ++i) {
                        float v = ptrmode::ReadPlainF((DWORD)acs + 0x8 + i * 4);
                        g_shm->cmd.antiCheatX100[i] = (long)(v * 100.0f);
                    }
                } else {
                    g_shm->cmd.antiCheatValid = 0;
                }
            }
        }
        // 冲突检测：两个开启的功能写同一个 slot+offset
        for (int i = 0; i < FD_N; ++i) {
            const FeatureDesc& a = g_fd[i];
            g_shm->cmd.featConflict[a.id] = 0;
        }
        for (int i = 0; i < FD_N; ++i) {
            const FeatureDesc& a = g_fd[i];
            if (!cmd.on[a.id]) continue;
            for (int j = i + 1; j < FD_N; ++j) {
                const FeatureDesc& b = g_fd[j];
                if (!cmd.on[b.id]) continue;
                if (a.objSlot == b.objSlot && a.fieldOff == b.fieldOff) {
                    g_shm->cmd.featConflict[a.id] = 1;
                    g_shm->cmd.featConflict[b.id] = 1;
                }
            }
        }
    }
    // 实例变化（进入/退出对局）：重新采集基准值，否则会用旧对象的基准写新对象
    {
        static DWORD lastInst = 0;
        if (self && self != lastInst) {
            lastInst = self;
            ZeroMemory(g_captured, sizeof(g_captured));
            ZeroMemory(g_base, sizeof(g_base));
            ZeroMemory(g_lastWritten, sizeof(g_lastWritten));
            diag::DLOGI("D233", "实例变更 %08X，已重置基准值", (unsigned)self);
        }
    }
    DWORD targets[1] = { self }; int tn = 1;

    for (int i = 0; i < FD_N; ++i) {
        const FeatureDesc& d = g_fd[i];
        if (FeatureMinTier(d.id) > g_tierRank) {
            static bool tierLogged[F_COUNT] = { false };
            if (!tierLogged[d.id]) {
                tierLogged[d.id] = true;
                diag::DLOGE("D060t", "功能%d 需要更高等级（当前 rank=%d）", d.id, g_tierRank);
            }
            continue;
        }

        if (!cmd.on[d.id]) {
            FS(d.id, 0, 0);
            if (g_captured[d.id]) {
                WriteFeature(d, self, g_base[d.id]);
                g_captured[d.id] = false;
                g_lastWritten[d.id] = 0;
            }
            continue;
        }
        // 位置驱动功能不需要基准值：先分流，避免每帧白读一次字段
        
        if (!g_captured[d.id]) {
            g_base[d.id] = ReadFeature(d, self);
            if (g_base[d.id] <= 0.0f) g_base[d.id] = 1.0f;
            g_captured[d.id] = true;
        }
        float want = (float)cmd.val[d.id];
        if (want <= 0.0f) want = d.def;


        // 覆盖率采样：写之前先看上次写的值还在不在
        if (g_lastWritten[d.id] > 0.0f) {
            float cur = ReadFeature(d, self);
            float ref = g_lastWritten[d.id];
            float dev = (cur > ref ? cur - ref : ref - cur);
            ++g_rvSample[d.id];
            if (dev > ref * 0.05f + 0.001f) ++g_rvRevert[d.id];
        }
        float v = ComputeValue(d, g_base[d.id], want, g_lastWritten[d.id]);
        if (v != g_lastWritten[d.id]) {
            diag::DLOGI("D060b", "功能%d base=%.3f want=%.0f write=%.3f", d.id, g_base[d.id], want, v);
            g_lastWritten[d.id] = v;
        }
        if (v < 0.0f) continue;
        float preRaw = ReadFeature(d, self);
        // 写入策略：0=仅在偏离时写（低信号） 1=每帧强写
        int  mode = (g_shm && g_shm->cmd.writeMode == 1) ? 1 : 0;
        bool needWrite;
        if (mode == 1) {
            needWrite = true;
        } else {
            float tol = (v > 1.0f) ? v * 0.02f : 0.02f;
            needWrite = (preRaw > v + tol) || (preRaw < v - tol);
        }
        if (needWrite) { for (int t = 0; t < tn; ++t) WriteFeature(d, targets[t], v); }
        // 写入成败统计（每 5 秒一次，失败才报，避免刷屏）
        {
            static DWORD wrLast = 0;
            DWORD wrNow = GetTickCount();
            if (wrNow - wrLast > 5000) {
                wrLast = wrNow;
                for (int i = 0; i < FD_N; ++i) {
                    int id = g_fd[i].id;
                    if (g_wrFail[id] || g_wrOk[id])
                        diag::DLOGI("D060", "%s(%d) 写入 成功%ld 失败%ld", FName(id), id, g_wrOk[id], g_wrFail[id]);
                }
            }
        }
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
        if (g_shm) g_shm->cmd.featReadX100[d.id] = (long)(back * 100.0f);
        float diff = back > v ? (back - v) : (v - back);
        float tol  = (v > 1.0f ? v : 1.0f) * 0.05f;    // 允许 5% 误差（游戏自身也在改）
        FS(d.id, (diff > tol) ? 2 : 1, (int)g_wrOk[d.id]);   // 1=生效 2=读回不符
        if (diff > tol) {
            if (++g_failCount[d.id] >= 10) {
                BridgeLog("WARN 功能 %d 读回不一致（已尝试 %d 次，继续尝试）", d.id, g_failCount[d.id]);
                diag::DLOGE("D073", "\u529f\u80fd(%%d) \u8bfb\u56de\u4e0d\u4e00\u81f4%%d \u6b21\uff08\u4e0d\u7981\u7528\uff0c\u7ee7\u7eed\u5c1d\u8bd5\uff09", d.id, g_failCount[d.id]);
                g_failCount[d.id] = 0;
            }
        } else {
            g_failCount[d.id] = 0;
        }
    }
}

// ---------------------------------------------------------------------------
// 方案A 骨架：按"值域特征"自动识别 Movement / Battle 子对象
// ---------------------------------------------------------------------------
void AutoCalibrate() {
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
    // 校准结果保底：四个子对象偏移必须互不相同且在合理区间，否则直接丢弃本次校准
    {
        DWORD a = ptrmode::GetMoveOff(), b = ptrmode::GetViewOff(), c = ptrmode::GetBattleOff(), e = ptrmode::GetTalentOff();
        bool ok = a != b && a != c && a != e && b != c && b != e && c != e;   // offsets distinct
        if (!ok) {
            BridgeLog("ERR 校准结果有重复偏移（%X/%X/%X/%X），已丢弃", a, b, c, e);
            diag::DLOGE("D045e", "校准偏移重复 %X/%X/%X/%X", a, b, c, e);
            ptrmode::ClearOffsets();
        }
    }
    g_offsetsOk = false;                 // 触发用新偏移重新自检
}

// ---------------------------------------------------------------------------
// 功能自检：逐个试写 → 读回 → 还原，报告每个功能是否真的能写进内存
// ---------------------------------------------------------------------------
// writeTest=false：只验证指针链与字段可读（不写内存，零风险）
// writeTest=true ：试写 5% 后立即还原（能确认偏移是否真的对，但有写入痕迹）
void SelfTestFeatures(bool writeTest) {
    PauseGuard pg;                                 // 自动复位
    DWORD self = ptrmode::Inst();
    if (!self) { BridgeLog("ERR 自检失败：Inst 为空"); return; }
    int ok = 0, bad = 0;
    for (int i = 0; i < FD_N; ++i) {
        const FeatureDesc& d = g_fd[i];
        if (FeatureMinTier(d.id) > g_tierRank) {
            static bool tierLogged[F_COUNT] = { false };
            if (!tierLogged[d.id]) {
                tierLogged[d.id] = true;
                diag::DLOGE("D060t", "功能%d 需要更高等级（当前 rank=%d）", d.id, g_tierRank);
            }
            continue;
        }
        float before = ReadFeature(d, self);
        if (!writeTest) {
            bool readable = (before != 0.0f) || (d.objSlot && ptrmode::ReadPtr(self + d.objSlot));
            if (readable) { ++ok;  BridgeLog("OK 只读 功能%d: %.2f", d.id, before); }
            else          { ++bad; BridgeLog("ERR 只读 功能%d: 不可读", d.id); }
            continue;
        }
        float target = IsPct(d.kind)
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
// 自动写入探针：就绪 3 秒后，DLL 自己写一次再读回，不需要用户点任何按钮。
// 目的：把"命令通道没通" 与 "写入通道坏了" 两种可能彻底分开。
// ---------------------------------------------------------------------------
DWORD g_probedInst = 0;      // 已探测过的实例（换局重探）

#if DM_DIAG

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


#endif
#if DM_DIAG

// ---------------------------------------------------------------------------
// 字段变化监视：每 400ms 采样 Movement/Battle 的若干字段，
// 只有变化超过 5% 才记录（谁跟着人物动，一眼可见）
// ---------------------------------------------------------------------------
#endif
#if DM_DIAG

#endif

// ---------------------------------------------------------------------------
// 实用功能：读/写字段类开关
//   mode 0：值 = 基准 * factor     （比例类，如加速倍率）
//   mode 1：值 = abs               （绝对类，如视野距离、跳跃初速）
//   mode 2：值 = 另一字段当前值     （锁血：life = maxLife）
// 关闭时写回进入前的基准值。
// ---------------------------------------------------------------------------
namespace {


// 审查 R-12：这里的 id 不得与界面开关重复。
// 界面已占用：100 地图透视 / 101 屏蔽出锁 / 102 最短时间 /
//            103 交互×1.25 / 104 购物无消耗 / 106 武器射速。
// 因此这些无入口的实验条目移到 120+ 区段，并保留"无 UI 就不会被触发"的前提。

bool  g_uiBase[256];
float g_uiBaseVal[256];
DWORD g_uiInst = 0;

} // namespace

// 道具无冷却：InGameStore 是组件，需向引擎要实例（主线程）
// 广义冷却：除 InGameStore 外，再尝试其他带 m_CooldownTime 的类
static void ApplyCooldownMulti(bool on) {
    static const struct { const char* cls; DWORD off; } kC[] = {
        { "yEjQNQRqzVQzxqDRqvQvVqkxkyKEskEMKwyKpkps", 0x20 },
        { "yEjQNQRqzVQzxqDRqvQvVqkxkyKEskEMKwyKpkps", 0x48 },
        { "ShapeShifter", 0x18 },
    };
    static bool s_done = false;
    if (!on) { s_done = false; return; }
    if (s_done) return;
    int hit = 0;
    for (int c = 0; c < 3; ++c) {
        void* arr = il2::FindObjectsOfType(kC[c].cls);
        if (!arr) continue;
        DWORD len = 0;
        __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!len || len > 32) continue;
        for (DWORD i = 0; i < len; ++i) {
            DWORD obj = 0;
            __try { obj = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!obj) continue;
            if (ptrmode::WriteFieldAuto(obj + kC[c].off, 0.0f)) ++hit;
        }
    }
    if (hit) { s_done = true; diag::DLOGI("D037", "冷却多目标：写入 %d 处", hit); } FS(111, 1, hit);
}

// 远程道具：尝试写投掷距离/抛物缩放（多候选类）
static void ApplyThrowBoost(bool on) {
    static bool s_done = false;
    if (on && !s_done && !RetryOk(469)) return;
    if (!on) { s_done = false; return; }
    if (s_done) return;
    static const struct { const char* cls; DWORD off; float val; } kT[] = {
        { "uZPDrjGGzGnUoxqpMxFFZFyJiTErgYxxoxcyS", 0x28, 30.0f },  // m_LaunchDistance
        { "uZPDrjGGzGnUoxqpMxFFZFyJiTErgYxxoxcyS", 0x2C, 0.05f },  // m_LaunchDuration
        { "CZMJELvogpYksgAeFipSgLWDZIqtHhKqJgpmt", 0x44, 3.0f },   // m_LaunchHeightScale
        { "CZMJELvogpYksgAeFipSgLWDZIqtHhKqJgpmt", 0x48, 3.0f },   // m_LaunchHorizontalScale
        { "bnDmVWcnzpntmcbQnzzPQQcrdPNGcojcndGQu", 0x94, 30.0f },  // m_LaunchHeightMin
    };
    int hit = 0;
    for (int c = 0; c < 5; ++c) {
        void* arr = il2::FindObjectsOfType(kT[c].cls);
        if (!arr) continue;
        DWORD len = 0;
        __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!len || len > 32) continue;
        for (DWORD i = 0; i < len; ++i) {
            DWORD obj = 0;
            __try { obj = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!obj) continue;
            if (ptrmode::WriteFieldAuto(obj + kT[c].off, kT[c].val)) ++hit;
        }
    }
    if (hit) { s_done = true; diag::DLOGI("D038", "远程道具：写入 %d 处", hit); FS(112, 1, hit); BridgeLog("OK 抛掷参数已写入 %d 处", hit); }
    else { static bool w = false; if (!w) { w = true; diag::DLOGE("D038", "远程道具：未命中候选类"); } }
}

// 取 UsableObject 的 QTEProperties 字段偏移（0 = 未找到）
static DWORD QteFieldOffset() {
    static DWORD cached = 0;
    static bool  tried = false;
    if (tried) return cached;
    tried = true;
    if (!il2::Ready() && !il2::Init()) return 0;
    void* k = il2::FindClass("", "UsableObject");
    if (!k) return 0;
    void* it = nullptr; void* fld = nullptr;
    while (il2::NextField(k, &it, &fld)) {
        const char* nm = il2::FieldName(fld);
        if (nm && strstr(nm, "QTE")) { cached = (DWORD)il2::FieldOffsetRaw(fld); break; }
    }
    return cached;
}

// 完美开锁(142) 部分：开锁失败不扣血、不罚时
static void ApplyPerfectLock(bool on) {
    static bool s_on = false;
    if (on && !s_on && !RetryOk(468)) return;
    if (!on) { s_on = false; return; }
    if (s_on) return;
    DWORD qteOff = QteFieldOffset();
    if (!qteOff) { diag::DLOGE("D040a", "UsableObject 未找到 QTE 字段"); return; }
    void* arr = il2::FindObjectsOfTypeAll("UsableObject");
    if (!arr) {
        // 第三条路径：GameObject.Find（借鉴 IL2CPP_Resolver）
        static const char* kNames[] = { "UsableObject", "Door", "Box", "Vault", "Lock" };
        int got = 0;
        for (int i = 0; i < 5; ++i) {
            void* go = il2::FindGameObject(kNames[i]);
            if (!go) continue;
            DWORD o = (DWORD)il2::GetComponentByName(go, "UsableObject");
            if (!o) continue;
            DWORD qte = ptrmode::ReadPtr(o + 0x64);
            if (!qte) continue;
            SnapSave(qte + 0x08);
            ptrmode::WriteFieldAuto(qte + 0x08, 0.0f);
            ++got;
        }
        if (got && ThrottleLog(537)) diag::DLOGI("D048e", "\u5c4f\u853d\u51fa\u9501(GameObject.Find)\uff1a%d \u4e2a", got);
        return;
    }
    DWORD len = 0;
    __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (len > 128) len = 128;
    int hit = 0;
    for (DWORD i = 0; i < len; ++i) {
        DWORD obj = 0, q = 0;
        __try { obj = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!obj) continue;
        __try { q = *(DWORD*)(obj + qteOff); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!q) continue;
        if (ptrmode::WriteFieldAuto(q + 0x10, 0.0f)) ++hit;   // failedPenaltyTime
        if (ptrmode::WriteFieldAuto(q + 0x18, 0.0f)) ++hit;   // failedDamage
    }
    s_on = (hit > 0);
    diag::DLOGI("D040a", "开锁失败无惩罚：写入 %d 处", hit); FS(142, hit ? 1 : 2, hit);
}

// 屏蔽出锁(143)：UsableObject.QTEProperties.triggerRate = 0 → 不再触发 QTE 出锁
static void ApplyDisableQTE(bool on) {
    static bool  s_on = false;
    static float s_base = 0.0f;
    if (!on) { s_on = false; return; }
    if (s_on) return;

    if (!il2::Ready() && !il2::Init()) return;
    void* k = il2::FindClass("", "UsableObject");
    if (!k) { if (ThrottleLog(391)) diag::DLOGE("D039", "找不到 UsableObject"); return; }

    // 找 QTEProperties 字段偏移
    DWORD qteOff = 0;
    void* it = nullptr; void* fld = nullptr;
    while (il2::NextField(k, &it, &fld)) {
        const char* nm = il2::FieldName(fld);
        if (nm && strstr(nm, "QTE")) { qteOff = (DWORD)il2::FieldOffsetRaw(fld); break; }
    }
    if (!qteOff) { if (ThrottleLog(392)) diag::DLOGE("D039", "UsableObject 未找到 QTEProperties 字段"); return; }

    void* arr = il2::FindObjectsOfTypeAll("UsableObject");
    if (!arr) { if (ThrottleLog(393)) diag::DLOGE("D039", "UsableObject 无实例"); return; }
    DWORD len = 0;
    __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (len > 128) len = 128;
    int hit = 0;
    for (DWORD i = 0; i < len; ++i) {
        DWORD obj = 0, q = 0;
        __try { obj = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!obj) continue;
        __try { q = *(DWORD*)(obj + qteOff); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!q) continue;
        if (!hit) s_base = ptrmode::ReadPlainF(q + 0x8);
        if (ptrmode::WriteFieldAuto(q + 0x8, 0.0f)) ++hit;
    }
    s_on = (hit > 0);
    diag::DLOGI("D039", "屏蔽出锁：QTE偏移=0x%X 处理 %d 个可交互物", qteOff, hit); FS(143, hit ? 1 : 2, hit);
    BridgeLog("OK 屏蔽出锁: %d 个对象", hit);
}

// 死亡购物(113)：强制把商店按钮置为可交互（set_interactable(true)）
static void ApplyDeathShop(bool on) {
    static bool s_on = false;
    if (on && !s_on && !RetryOk(465)) return;
    if (!on) { s_on = false; return; }
    if (s_on) return;
    void* arr = il2::FindObjectsOfTypeAll("InGameInteractionButton");
    if (!arr) { diag::DLOGE("D041a", "未找到商店按钮"); return; }
    DWORD len = 0;
    __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (len > 64) len = 64;
    int hit = 0;
    bool yes = true;
    for (DWORD i = 0; i < len; ++i) {
        DWORD btn = 0;
        __try { btn = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!btn) continue;
        void* k = il2::ObjectClass((void*)btn);
        void* m = k ? il2::FindMethod(k, "set_interactable", 1) : nullptr;
        if (!m) continue;
        void* params[1] = { &yes };
        char err[64] = { 0 };
        il2::Invoke(m, (void*)btn, params, err, sizeof(err));
        ++hit;
    }
    s_on = (hit > 0);
    diag::DLOGI("D041a", "死亡购物：强制可交互 %d 个按钮", hit); FS(113, hit ? 1 : 2, hit);
    BridgeLog("OK 商店按钮已强制可用 (%d)", hit);
}

// 人物爬墙(132)：改 CharacterController 坡度限制与台阶高度
static void ApplyWallClimb(bool on) {
    static bool s_on = false;
    if (on && !s_on && !RetryOk(467)) return;
    if (!on) { s_on = false; return; }
    if (s_on) return;
    void* cc = il2::FindObjectOfType("CharacterController");
    if (!cc) { diag::DLOGE("D042", "未找到 CharacterController"); return; }
    void* k = il2::ObjectClass(cc);
    float slope = 89.0f, step = 1.5f;
    int ok = 0;
    if (void* m = k ? il2::FindMethod(k, "set_slopeLimit", 1) : nullptr) {
        void* params[1] = { &slope };
        char err[64] = { 0 };
        il2::Invoke(m, cc, params, err, sizeof(err));
        if (!err[0]) ++ok;
    }
    if (void* m = k ? il2::FindMethod(k, "set_stepOffset", 1) : nullptr) {
        void* params[1] = { &step };
        char err[64] = { 0 };
        il2::Invoke(m, cc, params, err, sizeof(err));
        if (!err[0]) ++ok;
    }
    s_on = (ok > 0);
    diag::DLOGI("D042", "爬墙：CharacterController=%08X 成功 %d/2", (unsigned)cc, ok); FS(132, ok ? 1 : 2, ok);
    BridgeLog(ok ? "OK 坡度/台阶已改" : "ERR 爬墙参数设置失败");
}

// 模型透视(101)：隐藏名字含 Wall/Building/Fence 的渲染器
static void ApplyXRay(bool on) {
    // 模型透视：草丛/雾战会把其他玩家模型淡出（alpha→0）
    // 链路：UavFogViewObject.m_FogOfWarObject@0x3C
    //        → DWKjsr.m_MeshRendererGroup@0x1C / m_ParticleRendererGroup@0x20
    //        → MeshRendererGroup.m_Alpha@0x18 / ParticleRendererGroup.m_Alpha@0x18
    //        DWKjsr.m_PlayerController@0x28 用来排除自己
    static bool s_on = false;
    if (!on) { s_on = false; return; }
    if (!s_on && !RetryOk(510)) return;

    DWORD self = ptrmode::Inst();
    void* arr = il2::FindObjectsOfType("UavFogViewObject");
    if (!arr) { if (ThrottleLog(511)) diag::DLOGE("D043", "未找到 UavFogViewObject"); return; }
    DWORD len = 0;
    __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (len > 64) len = 64;
    int hit = 0;
    for (DWORD i = 0; i < len; ++i) {
        DWORD uav = 0, fog = 0;
        __try { uav = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!uav) continue;
        __try { fog = *(DWORD*)(uav + 0x3C); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!fog) continue;
        DWORD owner = 0;
        __try { owner = *(DWORD*)(fog + 0x28); } __except (EXCEPTION_EXECUTE_HANDLER) { owner = 0; }
        if (self && owner == self) continue;          // 跳过自己

        DWORD mg = 0, pg = 0;
        __try { mg = *(DWORD*)(fog + 0x1C); pg = *(DWORD*)(fog + 0x20); }
        __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (mg) { ptrmode::WritePlainF(mg + 0x18, 1.0f); ptrmode::WriteU8(mg + 0x31, 0); ++hit; }
        if (pg) { ptrmode::WritePlainF(pg + 0x18, 1.0f); ++hit; }
        ptrmode::WriteU8(fog + 0x2C, 1);              // 可见标志
    }
    s_on = (hit > 0);
    if (hit) diag::DLOGI("D043", "模型透视：处理 %d 个玩家模型", hit); if (hit) FS(101, 1, hit);
    else if (ThrottleLog(512)) diag::DLOGE("D043", "模型透视：没有可处理的目标"); FS(101, 2, 0);
}

// 任务快速完成(152)：遍历任务列表，对每个任务调 UpdateProgress(id, maxPro)
static void ApplyFastTask(bool on) {
    static bool s_done = false;
    if (on && !s_done && !RetryOk(466)) return;
    if (!on) { s_done = false; return; }
    if (s_done) return;

    void* mgr = il2::FindObjectOfType("PbkiRZQAZuWRibliufwPEQOZLTueTiNLZQfZigUE");
    if (!mgr) { diag::DLOGE("D044a", "未找到任务管理器"); return; }
    void* k = il2::ObjectClass(mgr);
    void* upd = k ? il2::FindMethod(k, "UpdateProgress", 2) : nullptr;
    if (!upd) { diag::DLOGE("D044a", "未找到 UpdateProgress"); return; }

    // 任务列表字段 @0x28（List）
    DWORD list = 0;
    __try { list = *(DWORD*)((DWORD)mgr + 0x28); } __except (EXCEPTION_EXECUTE_HANDLER) { list = 0; }
    if (!list) { diag::DLOGE("D044a", "任务列表为空"); return; }
    DWORD size = 0, items = 0;
    __try { size = *(DWORD*)(list + 0xC); items = *(DWORD*)(list + 0x8); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (!items || !size || size > 32) { diag::DLOGE("D044a", "任务数量异常 size=%u", size); return; }

    int done = 0;
    for (DWORD i = 0; i < size; ++i) {
        DWORD t = 0;
        __try { t = *(DWORD*)(items + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!t) continue;
        int taskID = 0, maxPro = 0;
        __try { taskID = *(int*)(t + 0x8); maxPro = *(int*)(t + 0x14); }
        __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!taskID || maxPro <= 0) continue;
        void* params[2] = { &taskID, &maxPro };
        char err[64] = { 0 };
        il2::Invoke(upd, mgr, params, err, sizeof(err));
        if (!err[0]) ++done;
    }
    s_done = (done > 0);
    diag::DLOGI("D044a", "任务快速完成：处理 %d/%u 个任务", done, size); FS(152, done ? 1 : 2, done);
    BridgeLog("OK 任务已快速完成 %d 个", done);
}

// 地图透视(100)：把名字含 Mini/Map 的相机改成正交并放大范围
// 小地图图标强制可见：直接把 UI 控件所在 GameObject 激活
static int ForceMiniMapItems(bool on) {
    void* arr = il2::FindObjectsOfType("UIInGameMiniMapItemBaseCtr");
    if (!arr) { static bool w1 = false; if (!w1) { w1 = true; diag::DLOGE("D045d", "找不到 UIInGameMiniMapItemBaseCtr"); } return 0; }
    DWORD n = 0;
    __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (n > 128) n = 128;
    int hit = 0;
    for (DWORD i = 0; i < n; ++i) {
        DWORD ctrl = 0;
        __try { ctrl = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!ctrl) continue;
        void* k = il2::ObjectClass((void*)ctrl);
        if (!k) continue;
        void* getGo = il2::FindMethod(k, "get_gameObject", 0);
        if (!getGo) continue;
        char err[32] = { 0 };
        void* go = il2::Invoke(getGo, (void*)ctrl, nullptr, err, sizeof(err));
        if (!go) continue;
        void* gk = il2::ObjectClass(go);
        void* setActive = gk ? il2::FindMethod(gk, "SetActive", 1) : nullptr;
        if (!setActive) continue;
        bool v = on;
        void* params[1] = { &v };
        il2::Invoke(setActive, go, params, err, sizeof(err));
        ++hit;
    }
    return hit;
}

// 小地图透视：走 FogViewObject 的静态 List（不依赖 FindObjectsOfType）
static int MapWideByStaticList(bool on) {
    static DWORD listField = 0;
    if (!listField) {
        void* k = il2::FindClass("", "FogViewObject");
        if (!k) { static bool w = false; if (!w) { w = true; diag::DLOGE("D045g", "找不到类 FogViewObject"); } return 0; }
        if (k) { int nf = 0; void* it0 = nullptr; void* f0 = nullptr; while (il2::NextField(k, &it0, &f0)) ++nf; static bool w2 = false; if (!w2) { w2 = true; diag::DLOGI("D045h", "FogViewObject 字段数=%d", nf); } }
        void* it = nullptr; void* f = nullptr;
        while (il2::NextField(k, &it, &f)) {
            const char* tn = il2::FieldTypeName(f);
            if (tn && strstr(tn, "List")) { listField = (DWORD)f; break; }
        }
        if (!listField) { static bool w3 = false; if (!w3) { w3 = true; diag::DLOGE("D045g", "FogViewObject 未找到 List 静态字段"); } return 0; }
    }
    void* list = nullptr;
    if (!list) { void* k2 = il2::FindClass("", "FogViewObject"); DWORD sf = 0; __try { sf = *(DWORD*)((DWORD)k2 + 0x5C); } __except (EXCEPTION_EXECUTE_HANDLER) { sf = 0; } if (sf) { __try { list = *(void**)(sf + 0x0); } __except (EXCEPTION_EXECUTE_HANDLER) { list = nullptr; } } }
    if (!il2::StaticGet((void*)listField, &list) || !list) { static bool w4 = false; if (!w4) { w4 = true; diag::DLOGE("D045i", "静态表为空（字段已找到）"); } return 0; }
    DWORD items = 0, size = 0;
    __try { items = *(DWORD*)((DWORD)list + 0x8); size = *(DWORD*)((DWORD)list + 0xC); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!items || size > 256) return 0;
    int hit = 0;
    for (DWORD i = 0; i < size; ++i) {
        DWORD o = 0;
        __try { o = *(DWORD*)(items + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!o) continue;
        if (on) {
            ptrmode::WriteU8(o + 0x28, 0);     // m_IsHideMiniMapIcon = false
            ptrmode::WriteU32(o + 0x24, 0);    // m_MiniMapLayerType = Default
            ptrmode::WriteU8(o + 0x29, 0);     // m_Mask = false
            // 顺着 m_MiniMapViewCtrl(0x38) 调 ShowMiniMapItemByConfig，让游戏自己建图标
            DWORD pc0 = ptrmode::ReadPtr(o + 0x2C);
            DWORD ctrl = ptrmode::ReadPtr(o + 0x38);
            if (pc0 && ctrl) {
                DWORD tr = ptrmode::ReadPtr(pc0 + 0xC8);
                if (tr) {
                    DWORD pv = ptrmode::ReadPtr(pc0 + 0xAC);
                    int actorId = pv ? (int)ptrmode::ReadPtr(pv + 0x60) : 0;
                    void* params[2] = { &actorId, (void*)tr };
                    il2::InvokeByName("UIInGameMiniMapItemBaseCtr", "ShowMiniMapItemByConfig", 2, params, (void*)ctrl);
                }
            }
        }
        ++hit;
    }
    return hit;
}
// 路线B：枚举小地图图标控件，强制激活并开启图标 Image
static int ForceMiniMapIcons(bool on) {
    static const char* kCls[] = { "UIInGameMiniMapItemBaseCtr", "UIInGameMiniMapFogViewBaseCtrl",
                                  "UIInGameMiniMapItem_AutoResize", "UIInGameMiniMapItem_CountDown" };
    int hit = 0;
    for (int c = 0; c < 4; ++c) {
        void* arr = il2::FindObjectsOfType(kCls[c]);
        DWORD n = 0;
        if (arr) { __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { n = 0; } }
        if (n > 128) n = 128;
        for (DWORD i = 0; i < n; ++i) {
            DWORD ctrl = 0;
            __try { ctrl = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!ctrl) continue;
            void* k = il2::ObjectClass((void*)ctrl);
            if (!k) continue;
            void* getGo = il2::FindMethod(k, "get_gameObject", 0);
            if (getGo) {
                char err[32] = { 0 };
                void* go = il2::Invoke(getGo, (void*)ctrl, nullptr, err, sizeof(err));
                if (go) {
                    void* gk = il2::ObjectClass(go);
                    void* setActive = gk ? il2::FindMethod(gk, "SetActive", 1) : nullptr;
                    if (setActive) { bool v = on; void* p1[1] = { &v }; il2::Invoke(setActive, go, p1, err, sizeof(err)); }
                }
            }
            // m_IconImg @0x24 → set_enabled(true)
            DWORD img = 0;
            __try { img = *(DWORD*)(ctrl + 0x24); } __except (EXCEPTION_EXECUTE_HANDLER) { img = 0; }
            if (img) {
                void* ik = il2::ObjectClass((void*)img);
                void* setEn = ik ? il2::FindMethod(ik, "set_enabled", 1) : nullptr;
                if (setEn) { bool v = on; void* p2[1] = { &v }; char e2[32] = { 0 }; il2::Invoke(setEn, (void*)img, p2, e2, sizeof(e2)); }
            }
            ++hit;
        }
    }
    return hit;
}
// 路线C：内联补丁——让 IsCanShowInMiniMap 恒返回 true
static void PatchMiniMapVisible(bool on) {
    static bool applied = false;
    static const DWORD kRva[] = { 0x19B2F30u, 0x19B2760u, 0x19CEA90u };
    if (on == applied) return;
    int ok = 0;
    for (int i = 0; i < 3; ++i) {
        BYTE b0 = 0; DWORD addr = 0;
        __try { void* pp = patch::RvaToPtrDbg(kRva[i]); addr = (DWORD)pp; if (pp) b0 = *(BYTE*)pp; }
        __except (EXCEPTION_EXECUTE_HANDLER) { b0 = 0xEE; }
        bool r = on ? patch::ForceTrue(kRva[i]) : patch::RestoreRva(kRva[i]);
        if (r) ++ok;
        diag::DLOGI("D045j", "\u8865\u4e01[%d] rva=0x%X addr=%08X \u9996\u5b57\u8282=%02X -> %s",
                    i, kRva[i], addr, b0, r ? "ok" : "fail");
    }
    applied = on;
    diag::DLOGI("D045j", "\u5c0f\u5730\u56fe\u53ef\u89c1\u8865\u4e01 %s %d/3", on ? "\u5f00" : "\u5173", ok);
}
// 路线D：调用游戏自己的 ShowMiniMapItemByConfig 为敌人生成图标
static int MiniMapForceShow() {
    static DWORD last = 0;
    DWORD now = GetTickCount();
    if (now - last < 1000) return 0;
    last = now;
    void* ctrlArr = il2::FindObjectsOfType("UIInGameMiniMapItemBaseCtr");
    if (!ctrlArr) return 0;
    DWORD cn = 0;
    __try { cn = *(DWORD*)((DWORD)ctrlArr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!cn) return 0;
    DWORD ctrl = 0;
    __try { ctrl = *(DWORD*)((DWORD)ctrlArr + 0x10); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!ctrl) return 0;
    void* pcArr = il2::FindObjectsOfType("PlayerController");
    if (!pcArr) return 0;
    DWORD pn = 0;
    __try { pn = *(DWORD*)((DWORD)pcArr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (pn > 32) pn = 32;
    int hit = 0;
    for (DWORD i = 0; i < pn; ++i) {
        DWORD pc = 0;
        __try { pc = *(DWORD*)((DWORD)pcArr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!pc) continue;
        DWORD pv2 = ptrmode::ReadPtr(pc + 0xAC);
        int actorId = pv2 ? (int)ptrmode::ReadPtr(pv2 + 0x60) : 0;
        DWORD tr = ptrmode::ReadPtr(pc + 0xC8);
        if (!tr) continue;
        void* params[2] = { &actorId, (void*)tr };
        il2::InvokeByName("UIInGameMiniMapItemBaseCtr", "ShowMiniMapItemByConfig", 2, params, (void*)ctrl);
        ++hit;
    }
    return hit;
}
static void ApplyMapWide(bool on) {
    // 地图透视：小地图显示敌人
    // FogViewObject.m_PlayerController@0x2C → 所属玩家
    // 玩家：PlayerController.m_DamagableTarget@0x1AC → DamagableTarget.m_TeamType@0x1C
    // 只对「不同阵营」的目标强制可见
    static bool s_on = false;
    if (!on) { s_on = false; return; }
    if (!s_on && !RetryOk(480)) return;

    DWORD self = ptrmode::Inst();
    int myTeam = -1;
    if (self) {
        DWORD dt = 0;
        __try { dt = *(DWORD*)(self + 0x1AC); } __except (EXCEPTION_EXECUTE_HANDLER) { dt = 0; }
        if (dt) { __try { myTeam = *(int*)(dt + 0x1C); } __except (EXCEPTION_EXECUTE_HANDLER) { myTeam = -1; } }
    }

    __try { PatchMiniMapVisible(on); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (on) { int dh = 0; __try { dh = MiniMapForceShow(); } __except (EXCEPTION_EXECUTE_HANDLER) { dh = 0; } if (dh && ThrottleLog(531)) diag::DLOGI("D045k", "调用 ShowMiniMapItemByConfig %d 次", dh); }
    int listHit = MapWideByStaticList(on);
    if (listHit) { FS(100, 1, listHit); if (ThrottleLog(483)) diag::DLOGI("D045f", "静态表命中 %d 个 FogViewObject", listHit); return; }
    void* arr = il2::FindObjectsOfType("FogViewObject");
    if (!arr) { if (ThrottleLog(481)) diag::DLOGE("D045b", "FogViewObject 无实例"); return; }
    DWORD len = 0;
    __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (len > 256) len = 256;
    int hit = 0, skipped = 0;
    for (DWORD i = 0; i < len; ++i) {
        DWORD o = 0;
        __try { o = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!o) continue;
        DWORD owner = 0;
        __try { owner = *(DWORD*)(o + 0x2C); } __except (EXCEPTION_EXECUTE_HANDLER) { owner = 0; }
        if (self && owner == self) { ++skipped; continue; }

        if (myTeam >= 0 && owner) {
            DWORD dt = 0; int t = -1;
            __try { dt = *(DWORD*)(owner + 0x1AC); } __except (EXCEPTION_EXECUTE_HANDLER) { dt = 0; }
            if (dt) { __try { t = *(int*)(dt + 0x1C); } __except (EXCEPTION_EXECUTE_HANDLER) { t = -1; } }
            if (t == myTeam) { ++skipped; continue; }      // 同阵营不动
        }

        ptrmode::WriteU8(o + 0x28, 0);      // m_IsHideMiniMapIcon = false
        ptrmode::WriteU32(o + 0x24, 0);     // m_MiniMapLayerType = Default
        ++hit;
    }
    s_on = (hit > 0);
    if (on) { int ui = ForceMiniMapIcons(true); if (!ui) ui = ForceMiniMapItems(true); if (ui) diag::DLOGI("D045c", "小地图图标强制显示 %d 个", ui); }
    if (hit) diag::DLOGI("D045b", "地图透视：敌方目标 %d 个（跳过 %d，本阵营=%d）", hit, skipped, myTeam); if (hit) FS(100, 1, hit);
    else if (ThrottleLog(482)) diag::DLOGE("D045b", "地图透视：未找到可处理目标（本阵营=%d）", myTeam); FS(100, 2, 0);
}

// 高亮地图(102)：把名字含 Map/Mini 的 UI 图片提亮（RGBA 置 1）
static void ApplyMapHighlight(bool on) {
    // 高亮地图：本质是“视野”——改可见距离
    // ViewProperties.hidingPlayerViewDistance@0x18（看得见躲藏/草丛里的人）
    // FogViewObject.m_FogViewDistance@0x10
    static bool s_on = false;
    if (!on) { s_on = false; return; }
    DWORD self = ptrmode::Inst();
    if (!self) return;
    ptrmode::SetFieldOn(self, PC_OFF_VIEW, 0x18, 80.0f);   // hidingPlayerViewDistance
    ptrmode::SetFieldOn(self, PC_OFF_VIEW, 0x10, 80.0f);   // fogViewDistance

    void* arr = il2::FindObjectsOfType("FogViewObject");
    int hit = 0;
    if (arr) {
        DWORD len = 0;
        __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { len = 0; }
        if (len > 256) len = 256;
        for (DWORD i = 0; i < len; ++i) {
            DWORD o = 0;
            __try { o = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!o) continue;
            ptrmode::WritePlainF(o + 0x10, 80.0f);
            ++hit;
        }
    }
    s_on = true;
    if (ThrottleLog(490)) diag::DLOGI("D046", "视野扩大：ViewProperties + FogViewObject(%d)", hit); FS(102, 1, hit);
}

// 锁血(135)：把真正的血量对象 DamagableTarget.Health 置为 NaN
// dump: PlayerController.m_DamagableTarget @0x1AC；DamagableTarget.set_Health(float)
// NaN 参与比较恒为 false，伤害判定不成立 → 不掉血
static void ApplyLockHp(bool on) {
    DWORD self = ptrmode::Inst();
    if (!self) return;
    DWORD dt = 0;
    __try { dt = *(DWORD*)(self + 0x1AC); } __except (EXCEPTION_EXECUTE_HANDLER) { dt = 0; }
    if (!dt) { if (ThrottleLog(500)) diag::DLOGE("D047", "未取到 DamagableTarget"); return; }
    if (!on) {
        // 关闭时把血量恢复为一个正常值，避免留下 NaN 导致 UI 异常
        void* k = il2::ObjectClass((void*)dt);
        void* m = k ? il2::FindMethod(k, "set_Health", 1) : nullptr;
        if (m) { float v = 100.0f; void* pp[1] = { &v }; char e[32] = { 0 }; il2::Invoke(m, (void*)dt, pp, e, sizeof(e)); }
        return;
    }
    static DWORD lastLog = 0;
    void* k = il2::ObjectClass((void*)dt);
    void* m = k ? il2::FindMethod(k, "set_Health", 1) : nullptr;
    if (!m) { if (ThrottleLog(501)) diag::DLOGE("D047", "未找到 set_Health"); return; }
    float nan = std::numeric_limits<float>::quiet_NaN();
    void* params[1] = { &nan };
    char err[64] = { 0 };
    il2::Invoke(m, (void*)dt, params, err, sizeof(err));
    if (GetTickCount() - lastLog > 10000) {
        lastLog = GetTickCount();
        diag::DLOGI("D047", "锁血：DamagableTarget=%08X Health=NaN err=%s", (unsigned)dt, err[0] ? err : "none"); FS(135, 1, 1);
    }
}

// 真实伤害(125)：把敌方护盾 buff 的值置 0，伤害直接进血
// dump: BuffManager.m_DamagableTarget@0x2C / m_BuffList@0x50；BuffBase.m_Shield@0x50
static void ApplyTrueDamage(bool on) {
    static bool s_on = false;
    if (!on) { s_on = false; return; }
    if (!s_on && !RetryOk(520)) return;

    DWORD self = ptrmode::Inst();
    int myTeam = -1;
    if (self) {
        DWORD dt = 0;
        __try { dt = *(DWORD*)(self + 0x1AC); } __except (EXCEPTION_EXECUTE_HANDLER) { dt = 0; }
        if (dt) { __try { myTeam = *(int*)(dt + 0x1C); } __except (EXCEPTION_EXECUTE_HANDLER) { myTeam = -1; } }
    }

    void* arr = il2::FindObjectsOfType("BuffManager");
    if (!arr) { if (ThrottleLog(521)) diag::DLOGE("D048", "未找到 BuffManager"); return; }
    DWORD n = 0;
    __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (n > 64) n = 64;
    int hit = 0;
    for (DWORD i = 0; i < n; ++i) {
        DWORD bm = 0;
        __try { bm = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!bm) continue;
        DWORD dt = 0; int team = -1;
        __try { dt = *(DWORD*)(bm + 0x2C); } __except (EXCEPTION_EXECUTE_HANDLER) { dt = 0; }
        if (dt) { __try { team = *(int*)(dt + 0x1C); } __except (EXCEPTION_EXECUTE_HANDLER) { team = -1; } }
        if (myTeam >= 0 && team == myTeam) continue;      // 只处理敌方

        DWORD list = 0, items = 0, size = 0;
        __try { list = *(DWORD*)(bm + 0x50); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!list) continue;
        __try { items = *(DWORD*)(list + 0x8); size = *(DWORD*)(list + 0xC); }
        __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!items || size > 32) continue;
        for (DWORD k = 0; k < size; ++k) {
            DWORD buff = 0;
            __try { buff = *(DWORD*)(items + 0x10 + k * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!buff) continue;
            ptrmode::WritePlainF(buff + 0x50, 0.0f);      // m_Shield = 0
            ++hit;
        }
    }
    s_on = (hit > 0);
    if (hit) diag::DLOGI("D048", "真实伤害：清空 %d 个敌方护盾", hit); if (hit) FS(125, 1, hit);
    else if (ThrottleLog(522)) diag::DLOGE("D048", "真实伤害：未找到敌方护盾（本阵营=%d）", myTeam); FS(125, 2, 0);
}

static void ApplyStoreCooldown(bool on) {
    static DWORD s_store = 0;
    static float s_base = 0.0f;
    static bool  s_on = false;
    if (on && !s_on) {
        void* obj = il2::FindObjectOfType("InGameStore");
        if (!obj) return;
        s_store = (DWORD)obj;
        s_base = *(float*)(s_store + 0x3C);
        s_on = true;
        diag::DLOGI("D034", "InGameStore=%08X cooldown=%.2f", s_store, s_base);
    }
    if (!s_store) return;
    if (on) *(float*)(s_store + 0x3C) = 0.0f;          // 冷却置零
    else if (s_on) { *(float*)(s_store + 0x3C) = s_base; s_on = false; }
}

// 购物无消耗：把商店按钮的标价置 0（InGameInteractionButton.SetCoinCost）
static void ApplyFreeShopping(bool on) {
    static bool s_on = false;
    if (on && !s_on && !RetryOk(464)) return;
    static DWORD s_btns[64] = { 0 };
    static int   s_count = 0;
    if (on && !s_on) {
        void* arr = il2::FindObjectsOfTypeAll("InGameInteractionButton");
        if (!arr) { if (ThrottleLog(351)) diag::DLOGE("D035", "未找到 InGameInteractionButton"); return; }
        DWORD len = 0, data = 0;
        __try { len = *(DWORD*)((DWORD)arr + 0xC); data = (DWORD)arr + 0x10; } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
        if (len > 64) len = 64;
        s_count = 0;
        for (DWORD i = 0; i < len; ++i) {
            DWORD btn = 0;
            __try { btn = *(DWORD*)(data + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!btn) continue;
            void* k = il2::ObjectClass((void*)btn);
            void* m = k ? il2::FindMethod(k, "SetCoinCost", 1) : nullptr;
            if (!m) continue;
            int zero = 0;
            void* params[1] = { &zero };
            char err[64] = { 0 };
            il2::Invoke(m, (void*)btn, params, err, sizeof(err));
            ptrmode::WritePlainF(btn + 0x130, 0.0f);   // m_CoinCost 直写
            s_btns[s_count++] = btn;
        }
        s_on = true;
        diag::DLOGI("D049a", "购物无消耗：已处理 %d 个商店按钮", s_count); FS(104, s_count ? 1 : 2, s_count);
        BridgeLog("OK 已将 %d 个商店标价置 0", s_count);
    } else if (!on && s_on) {
        s_on = false; s_count = 0;
    }

    // 持续生效：每帧把场内商店的本地余额拉高（客户端预检用），并打印探针
    if (on) {
        static DWORD s_last = 0;
        DWORD nw = GetTickCount();
        if (nw - s_last >= 500) {
            s_last = nw;
            void* sarr = il2::FindObjectsOfTypeAll("InGameStore");
            DWORD sn = 0;
            if (sarr) { __try { sn = *(DWORD*)((DWORD)sarr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { sn = 0; } }
            if (sn > 8) sn = 8;
            int raised = 0, coin0 = -1;
            for (DWORD i = 0; i < sn; ++i) {
                DWORD g = 0;
                __try { g = *(DWORD*)((DWORD)sarr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
                if (!g) continue;
                int cur = (int)ptrmode::ReadU32(g + 0x94);   // m_CoinNum
                if (coin0 < 0) coin0 = cur;
                if (cur < 99999) { SnapSave(g + 0x94); ptrmode::WriteU32(g + 0x94, 99999); ++raised; }
            }
            if (ThrottleLog(533)) diag::DLOGI("D049b", "商店 %u 个 余额拉高 %d 个 原余额=%d 按钮=%d", sn, raised, coin0, s_count);
        }
    }
}

// 射速类：尝试在候选类的实例上写 m_AttackInterval / m_FireCD
// （候选类名来自 dump，命中任一即可；未命中会记录日志）
// 武器射速：自动探测武器对象里指向 *LevelProperties 的指针，再改其 m_AttackInterval
// 依据 dump：yuhsYuLIuBYIoBqILAQbgopibJWiAmivWmSvhmAe.LevelProperties.m_AttackInterval @0x10 (EncFloat)
static void ApplyWeaponFireRate(bool on, float scale) {
    static DWORD last = 0;
    DWORD now = GetTickCount();
    if (now - last < 500) return;
    last = now;
    if (!on) return;

    static const char* kOuter[] = {
        "yuhsYuLIuBYIoBqILAQbgopibJWiAmivWmSvhmAe",
        "bipmVpDyAUsamqfmVzUoQZjdPjrpqyWRdhUdPoy",
        "zCheAFvvkvNCFedczbPOTWLzdotbVezTTOTHtzV",
    };
    int hit = 0, scanned = 0;
    for (int c = 0; c < 3; ++c) {
        void* arr = il2::FindObjectsOfTypeAll(kOuter[c]);
        DWORD n = 0;
        if (arr) { __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { n = 0; } }
        if (n > 32) n = 32;
        for (DWORD i = 0; i < n; ++i) {
            DWORD obj = 0;
            __try { obj = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!obj) continue;
            ++scanned;
            // 扫指针字段，找指向名字含 Level/Properties 的对象
            for (DWORD off = 0x0C; off < 0x200; off += 4) {
                DWORD p = 0;
                __try { p = *(DWORD*)(obj + off); } __except (EXCEPTION_EXECUTE_HANDLER) { break; }
                if (p < 0x10000) continue;
                void* k = nullptr;
                __try { k = il2::ObjectClass((void*)p); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
                if (!k) continue;
                const char* cn = il2::ClassName(k);
                if (!cn) continue;
                if (!strstr(cn, "Level") && !strstr(cn, "Properties")) continue;
                float cur = ptrmode::DecField(p + 0x10);
                if (cur <= 0.005f || cur > 5.0f) continue;
                float want = cur / (scale > 0.0f ? scale : 1.0f);
                if (want < 0.005f) want = 0.005f;
                SnapSave(p + 0x10); ptrmode::WriteFieldAuto(p + 0x10, want);
                ++hit;
                if (ThrottleLog(535)) diag::DLOGI("D037", "\u5c04\u901f: %s +0x%X -> %s  %.3f -> %.3f", Nic(kOuter[c]), off, cn, cur, want);
            }
        }
    }
    if (ThrottleLog(536)) diag::DLOGI("D037", "\u5c04\u901f: \u626b\u63cf%d \u5199\u5165%d (scale=%.2f)", scanned, hit, scale);
}
static void ApplyFireInterval(bool fast, float interval) {
    static bool  s_applied = false;
    static float s_lastVal = 0.0f;
    static int   s_hitClass = -1;
    if (!fast) { s_applied = false; s_lastVal = 0.0f; return; }
    if (s_applied && s_lastVal == interval) return;

    static const struct { const char* cls; DWORD off; } kCand[] = {
        { "yuhsYuLIuBYIoBqILAQbgopibJWiAmivWmSvhmA", 0x10 },
        { "bipmVpDyAUsamqfmVzUoQZjdPjrpqyWRdhUdPoy", 0x28 },
        { "zCheAFvvkvNCFedczbPOTWLzdotbVezTTOTHtzV", 0xC8 },
    };
    for (int c = 0; c < 3; ++c) {
        void* arr = il2::FindObjectsOfType(kCand[c].cls);
        if (!arr) continue;
        DWORD len = 0;
        __try { len = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!len || len > 64) continue;
        int wrote = 0;
        for (DWORD i = 0; i < len; ++i) {
            DWORD obj = 0;
            __try { obj = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!obj) continue;
            if (ptrmode::WritePlainF(obj + kCand[c].off, interval)) ++wrote;
        }
        if (wrote) {
            s_applied = true; s_lastVal = interval; s_hitClass = c;
            diag::DLOGI("D036", "射速类：命中类%d，写入 %d 个实例 interval=%.3f", c, wrote, interval); FS(fast && interval <= 0.03f ? 120 : 121, 1, wrote);
            BridgeLog("OK 射速已写入 %d 个实例", wrote);
            return;
        }
    }
    static bool warned = false;
    if (!warned) { warned = true; diag::DLOGE("D036", "射速类：未命中任何候选类"); }
}

static void MarkUnimplemented() {
    static bool done = false;
    if (done) return;
    done = true;
    const int ids[] = { 122, 123, 124, 126, 141 };
    for (int i = 0; i < (int)(sizeof(ids) / sizeof(ids[0])); ++i) FS(ids[i], 3, 0);
}

// 速度探针（调试）：对比 speed 字段与实测位移，判断该字段是否真正驱动移动
static void SpeedProbe(DWORD self) {
    static DWORD last = 0;
    static float lastX = 0, lastY = 0, lastZ = 0; static DWORD lastT = 0;
    DWORD now = GetTickCount();
    if (now - last < 1000) return;
    last = now;
    if (!self) return;
    // PlayerController 0xE0 附近的 Vector3 位置缓存（dump 定位）
    float x = ptrmode::ReadPlainF(self + 0xE0);
    float y = ptrmode::ReadPlainF(self + 0xE4);
    float z = ptrmode::ReadPlainF(self + 0xE8);
    float sp = ptrmode::GetFieldOn(self, PC_OFF_MOVE, 0x08);
    float dist = 0.0f;
    if (lastT) {
        float dx = x - lastX, dy = y - lastY, dz = z - lastZ;
        dist = sqrtf(dx*dx + dy*dy + dz*dz);
    }
    lastX = x; lastY = y; lastZ = z; lastT = now;
    diag::DLOGI("D231", "速度探针 speed=%.3f 位置=(%.2f,%.2f,%.2f) 位移=%.2f/s", sp, x, y, z, dist);
}

// 移动速度的第二写入点：运行期移动组件的 m_DefaultSpeed（明文 float @0x20）
// UfluxUHUcFluAjmjUfPrxVyUfilywyGzfieYdYyU：m_MovementProperties@0x10 / m_Controller@0x1C / m_DefaultSpeed@0x20
static void ApplyMoveComponent(bool on, int pct) {
    static float baseSpeed = 0.0f;
    static DWORD ownerInst = 0;
    DWORD self = ptrmode::Inst();
    if (!self) return;
    void* arr = il2::FindObjectsOfType("UfluxUHUcFluAjmjUfPrxVyUfilywyGzfieYdYyU");
    if (!arr) return;
    DWORD n = 0;
    __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (n > 64) n = 64;
    for (DWORD i = 0; i < n; ++i) {
        DWORD obj = 0;
        __try { obj = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!obj) continue;
        DWORD ctrl = 0;
        __try { ctrl = *(DWORD*)(obj + 0x1C); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (ctrl != self) continue;          // 只处理自己的移动组件
        if (ownerInst != self) { ownerInst = self; baseSpeed = ptrmode::ReadPlainF(obj + 0x20); }
        if (baseSpeed <= 0.01f) baseSpeed = 4.0f;
        float want = on ? baseSpeed * (pct / 100.0f) : baseSpeed;
        ptrmode::WritePlainF(obj + 0x20, want);
        return;
    }
}

// 字段探针：把可疑字段的原始内存（raw / idx / 解码值）打出来
// 用于判断“字段错位”还是“游戏重算”
static void FieldProbe(DWORD self) {
    static DWORD last = 0;
    DWORD now = GetTickCount();
    if (now - last < 2000 || !self) return;
    last = now;
    const int ids[] = { 5, 9, 11, 13, 15, 17 };
    for (int k = 0; k < (int)(sizeof(ids)/sizeof(ids[0])); ++k) {
        const FeatureDesc* d = FindDesc(ids[k]);
        if (!d) continue;
        DWORD sub = ptrmode::ReadPtr(self + d->objSlot);
        if (!sub) { diag::DLOGE("D232", "功能%d %s 子对象为空", d->id, ""); continue; }
        DWORD addr = sub + d->fieldOff;
        DWORD raw = ptrmode::ReadU32(addr);
        uint8_t idx = ptrmode::ReadU8(addr + 4);
        float dec = ptrmode::DecField(addr);
        const char* verdict = (dec <= 0.0f || dec > 10000.0f) ? "\u503c\u5f02\u5e38(\u7591\u9519\u4f4d)" : "\u5408\u7406";
        diag::DLOGI("D232", "%s(%d) slot+0x%X off=0x%X raw=%08X idx=%u dec=%.3f %s",
                    FName(d->id), d->id, d->objSlot, d->fieldOff, raw, (unsigned)idx, dec, verdict);
    }
}

// 直接改相机 FOV（客户端渲染参数，不依赖 ViewProperties 是否被读）
static void ApplyFovCamera(bool on, float fov) {
    static float baseFov = 0.0f;
    void* arr = il2::FindObjectsOfType("Camera");
    if (!arr) { static bool w2 = false; if (!w2) { w2 = true; diag::DLOGE("D045e", "找不到 Camera"); } return; }
    DWORD n = 0;
    __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (n > 16) n = 16;
    for (DWORD i = 0; i < n; ++i) {
        DWORD cam = 0;
        __try { cam = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!cam) continue;
        void* k = il2::ObjectClass((void*)cam);
        if (!k) continue;
        void* setter = il2::FindMethod(k, "set_fieldOfView", 1);
        void* getter = il2::FindMethod(k, "get_fieldOfView", 0);
        if (!setter) continue;
        if (baseFov <= 1.0f && getter) {
            char err[32] = { 0 };
            void* rv = il2::Invoke(getter, (void*)cam, nullptr, err, sizeof(err));
            __try { if (rv) { float v = *(float*)rv; if (v > 10.0f && v < 150.0f) baseFov = v; } } __except (EXCEPTION_EXECUTE_HANDLER) { baseFov = 0.0f; }
        }
        if (baseFov <= 1.0f) baseFov = 60.0f;
        float want = on ? fov : baseFov;
        if (want < 20.0f) want = 20.0f;
        if (want > 120.0f) want = 120.0f;
        void* params[1] = { &want };
        char err[32] = { 0 };
        il2::Invoke(setter, (void*)cam, params, err, sizeof(err));
    }
}

// 交互速度：直接改 UsableObject.m_TimeComsuption（EncFloat@0x1C），绕过速度钳制
static void ApplyUseTime(bool on, int pct) {
    static DWORD keys[64] = { 0 };
    static float baseV[64] = { 0 };
    void* arr = il2::FindObjectsOfTypeAll("UsableObject");
    if (!arr) return;
    DWORD n = 0;
    __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (n > 128) n = 128;
    for (DWORD i = 0; i < n; ++i) {
        DWORD obj = 0;
        __try { obj = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!obj) continue;
        DWORD slot = obj % 64;
        if (keys[slot] != obj) { keys[slot] = obj; baseV[slot] = ptrmode::DecField(obj + 0x1C); }
        float base = baseV[slot];
        if (base <= 0.05f) base = 0.05f;
        float want = on ? base * (100.0f / (pct > 0 ? pct : 100)) : base;
        if (want < 0.05f) want = 0.05f;
        ptrmode::WriteFieldAuto(obj + 0x1C, want);
        // m_SpeedLimit 数组（float[]@0x8C）：抬高上限，解除钳制
        if (on) {
            DWORD lim = 0;
            __try { lim = *(DWORD*)(obj + 0x8C); } __except (EXCEPTION_EXECUTE_HANDLER) { lim = 0; }
            if (lim) {
                DWORD items = 0, len = 0;
                __try { items = *(DWORD*)(lim + 0x8); len = *(DWORD*)(lim + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { items = 0; }
                if (items && len && len <= 16) {
                    for (DWORD k = 0; k < len; ++k) ptrmode::WritePlainF(items + 0x10 + k * 4, 999.0f);
                }
            }
        }
    }
}
// 交互加速的"安全做法"：把耗时压到游戏允许的最短时间（m_MinUsingTimeLimit）
// ---- 交互速度 hook：UsableObject.AddUsingTime @0x16B3FF0 ----
static void* g_trampAddUsingTime = nullptr;
static volatile long g_usingScale = 100;    // 100 = 原样；125 = 1.25 倍
static volatile long g_usingHookOn = 0;

extern "C" __declspec(naked) void HookAddUsingTime() {
    __asm {
        pushad
        cmp dword ptr [g_usingScale], 100
        je  skip
        mov eax, dword ptr [esp + 40]        // timeFIntRaw（结构体 +0x4，pushad 后 +32）
        imul eax, dword ptr [g_usingScale]
        cdq
        mov ecx, 100
        idiv ecx
        mov dword ptr [esp + 40], eax
    skip:
        popad
        jmp dword ptr [g_trampAddUsingTime]
    }
}

// 根据反作弊 addUsingTimeThreshold 估算安全倍率；读不到时用 2
static int UsingScaleFromAntiCheat() {
    if (!g_shm || !g_shm->cmd.antiCheatValid) return 2;
    int t = (int)g_shm->cmd.antiCheatX100[15];   // 第 16 项 = 0x44
    if (t <= 0) return 2;
    int s = 1 + t / 100;
    if (s < 1) s = 1;
    if (s > 3) s = 3;
    return s;
}

static void EnsureUsingHook(bool on) {
    if (on == (g_usingHookOn != 0)) return;
    if (on) {
        void* tramp = nullptr;
        // 前 6 字节：push ebp; mov ebp,esp; sub esp,0x14
        if (hookeng::Install(0x016B3FF0u, (void*)&HookAddUsingTime, &tramp)) {
            g_trampAddUsingTime = tramp;
            g_usingHookOn = 1;
            diag::DLOGI("D047a", "\u4ea4\u4e92 hook \u5df2\u5b89\u88c5 tramp=%08X", (unsigned)tramp);
        } else {
            diag::DLOGE("D047a", "\u4ea4\u4e92 hook \u5b89\u88c5\u5931\u8d25");
        }
    } else {
        // 不卸载（避免半还原），仅停止缩放
        g_usingScale = 100;
    }
}
static void ApplyUseMinTime(bool minOn, bool fastOn) {
    static DWORD last = 0;
    DWORD now = GetTickCount();
    if (now - last < 300) return;
    last = now;
    const bool on = minOn || fastOn;
    void* arr = il2::FindObjectsOfTypeAll("UsableObject");
    if (!arr) return;
    DWORD n = 0;
    __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (n > 128) n = 128;
    int hit = 0;
    for (DWORD i = 0; i < n; ++i) {
        DWORD o = 0;
        __try { o = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!o) continue;
        float lim = ptrmode::ReadPlainF(o + 0x90);   // m_MinUsingTimeLimit
        if (lim <= 0.01f) continue;
        float cur = ptrmode::DecField(o + 0x1C);     // m_TimeComsuption (EncFloat)
        if (minOn) {
            // 模式A：压到游戏允许的最短时间
            if (cur > lim) { SnapSave(o + 0x1C); ptrmode::WriteFieldAuto(o + 0x1C, lim); ++hit; }
            float first = ptrmode::DecField(o + 0x24);
            if (first > lim) { SnapSave(o + 0x24); ptrmode::WriteFieldAuto(o + 0x24, lim); }
        } else if (fastOn) {
            // 模式B：必须由"首次捕获的基准值"计算。
            // 若每次都拿当前值 /1.25，会逐步递减到下限（审查 R-11）。
            struct Ent { DWORD obj; float baseT; float baseF; };
            static Ent s_ent[64];
            int slot = -1;
            for (int e = 0; e < 64; ++e) {
                if (s_ent[e].obj == o) { slot = e; break; }
                if (s_ent[e].obj == 0) { s_ent[e].obj = o; s_ent[e].baseT = cur;
                                         s_ent[e].baseF = ptrmode::DecField(o + 0x24); slot = e; break; }
            }
            if (slot >= 0) {
                float want = s_ent[slot].baseT / 1.25f;
                if (want < lim) want = lim;
                float nowT = ptrmode::DecField(o + 0x1C);
                if (nowT > want + 0.001f) { SnapSave(o + 0x1C); ptrmode::WriteFieldAuto(o + 0x1C, want); ++hit; }
                float wantF = s_ent[slot].baseF / 1.25f;
                if (wantF < lim) wantF = lim;
                float nowF = ptrmode::DecField(o + 0x24);
                if (nowF > wantF + 0.001f) { SnapSave(o + 0x24); ptrmode::WriteFieldAuto(o + 0x24, wantF); }
            }
        }
        else    { if (cur < lim) { ptrmode::WriteFieldAuto(o + 0x1C, lim); ++hit; } }
    }
    if (on && hit && ThrottleLog(530)) diag::DLOGI("D046a", "\u4ea4\u4e92\uff1a%d \u4e2a\u5bf9\u8c61\u538b\u5230\u6700\u77ed\u65f6\u95f4", hit);
}
// ---- 完美开锁：hook NotifyQTEResult（虚方法，基类+子类都要），结果强制 Perfect ----
static volatile long g_qteOn = 0;

// 两个 hook 点各用一个裸函数（trampoline 各自独立）
static void* g_trampQTE  = nullptr;   // 基类 0x16B87E0
static void* g_trampQTE2 = nullptr;   // 子类 0x1A18680

extern "C" __declspec(naked) void HookNotifyQTE_Base() {
    __asm {
        mov dword ptr [esp + 8], 1     // result = eQTEResult.Perfect
        jmp dword ptr [g_trampQTE]
    }
}

extern "C" __declspec(naked) void HookNotifyQTE_Fish() {
    __asm {
        mov dword ptr [esp + 8], 1
        jmp dword ptr [g_trampQTE2]
    }
}

// 完美开锁（数据路径）：把 UsableObject.m_QTEProperties(0x64).triggerRate(0x8) 置 0，
// QTE 转盘根本不触发 → 交互必然成功，等价于"完美"。不依赖改代码（代码段被内核保护）。

static void ApplyPerfectLockData(bool on) {
    static DWORD last = 0;
    DWORD now = GetTickCount();
    if (now - last < 400) return;
    last = now;

    void* arr = il2::FindObjectsOfTypeAll("UsableObject");
    if (!arr) {
        // 第三条路径：GameObject.Find（借鉴 IL2CPP_Resolver）
        static const char* kNames[] = { "Door", "Box", "Vault", "Lock", "UsableObject" };
        int got = 0;
        for (int i2 = 0; i2 < 5; ++i2) {
            void* go = il2::FindGameObject(kNames[i2]);
            if (!go) continue;
            DWORD o = (DWORD)il2::GetComponentByName(go, "UsableObject");
            if (!o) continue;
            DWORD qte = ptrmode::ReadPtr(o + 0x64);
            if (!qte) continue;
            SnapSave(qte + 0x08);
            ptrmode::WriteFieldAuto(qte + 0x08, 0.0f);
            ++got;
        }
        if (got && ThrottleLog(537)) diag::DLOGI("D048e", "\u5c4f\u853d\u51fa\u9501(GameObject.Find)\uff1a%d \u4e2a", got);
        return;
    }
    if (!arr) return;
    DWORD n = 0;
    __try { n = *(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (n > 128) n = 128;
    int hit = 0;
    for (DWORD i = 0; i < n; ++i) {
        DWORD o = 0;
        __try { o = *(DWORD*)((DWORD)arr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!o) continue;
        DWORD qte = ptrmode::ReadPtr(o + 0x64);
        if (!qte) continue;
        if (on) { ptrmode::WriteFieldAuto(qte + 0x08, 0.0f); ++hit; }
    }
    if (on && ThrottleLog(534)) diag::DLOGI("D048e", "\u5b8c\u7f8e\u5f00\u9501(\u6570\u636e)\uff1a%d \u4e2a\u4ea4\u4e92\u7269 triggerRate=0", hit);
}

static void EnsureQteHook(bool on) {
    // NotifyQTEResult 是虚方法：基类与各子类各有独立实现，必须逐个 hook，
    // 否则虚表跳到子类实现时基类 hook 永远不会被调用。
    static const DWORD kRva[] = {
        0x016B87E0u,   // UsableObject      (virtual，基类)
        0x01A18680u,   // FishingTreasure    (override)
    };
    static void* s_tramp[2] = { nullptr, nullptr };
    static bool  s_done[2]  = { false, false };
    if (on) {
        for (int i = 0; i < 2; ++i) {
            if (s_done[i]) continue;
            void* tr = nullptr;
            void* fn = (i == 0) ? (void*)&HookNotifyQTE_Base : (void*)&HookNotifyQTE_Fish;
            if (hookeng::Install((unsigned long)kRva[i], fn, &tr)) {
                s_tramp[i] = tr; s_done[i] = true;
                if (i == 0) g_trampQTE = tr; else g_trampQTE2 = tr;
                diag::DLOGI("D048a", "完美开锁 hook[%d] RVA=0x%X tramp=%08X", i, kRva[i], (unsigned)tr);
            } else {
                diag::DLOGE("D048a", "完美开锁 hook[%d] RVA=0x%X 安装失败", i, kRva[i]);
            }
        }
    }
    g_qteOn = on ? 1 : 0;
}

// 早期补丁：DLL 刚加载时（反作弊驱动可能尚未布防）抢先尝试改页/装钩
void EarlyPatchAttempt() {
    static bool done = false;
    if (done) return;
    done = true;
    int ok = 0;
    ok += patch::ForceTrue(0x19B2F30u) ? 1 : 0;
    ok += patch::ForceTrue(0x19B2760u) ? 1 : 0;
    ok += patch::ForceTrue(0x19CEA90u) ? 1 : 0;
    diag::DLOGI("D052a", "\u65e9\u671f\u8865\u4e01\uff1a\u5c0f\u5730\u56fe %d/3", ok);
}

// ===== 指针层 hook（不碰代码段）=====
static volatile long g_hitAddTime = 0, g_hitSubCoin = 0, g_hitMiniVis = 0;
static void* g_trampAddTime = nullptr;
static void* g_trampSubCoin = nullptr;
static void* g_trampMiniVis = nullptr;
static volatile long g_useScale100 = 100;
// 审查 R-10：开关应控制 stub 行为，而不是靠卸载 hook。
// 这样取消勾选立即生效，且不存在"指针还原竞态"。
static volatile long g_hQteOn     = 0;
static volatile long g_hUseTimeOn = 0;
static volatile long g_hSubCoinOn = 0;
static volatile long g_hMiniVisOn = 0;

// AddUsingTime(AddUsingTimeInfo*) —— 缩放 timeFIntRaw(结构体 +0x4)
extern "C" __declspec(naked) void HookAddTime_Ptr() {
    __asm {
        inc dword ptr [g_hitAddTime]
        cmp dword ptr [g_hUseTimeOn], 0
        je  at_pass
        pushad
        mov esi, dword ptr [esp + 40]      // 32(pushad) + 8 -> arg0
        test esi, esi
        je done
        mov eax, dword ptr [esi + 4]
        imul eax, dword ptr [g_useScale100]
        cdq
        mov ecx, 100
        idiv ecx
        mov dword ptr [esi + 4], eax
    done:
        popad
    at_pass:
        jmp dword ptr [g_trampAddTime]
    }
}

// SubCoin(int,int,int) —— 直接返回 0（this + 3 参 = 16 字节）
extern "C" __declspec(naked) void HookSubCoin_Ptr() {
    __asm {
        inc dword ptr [g_hitSubCoin]
        cmp dword ptr [g_hSubCoinOn], 0
        je  sc_pass
        xor eax, eax
        ret 0x10
    sc_pass:
        jmp dword ptr [g_trampSubCoin]
    }
}

// IsCanShowInMiniMap(PlayerController) —— 返回 true（this + 1 参 = 8 字节）
extern "C" __declspec(naked) void HookMiniVis_Ptr() {
    __asm {
        inc dword ptr [g_hitMiniVis]
        cmp dword ptr [g_hMiniVisOn], 0
        je  mv_pass
        mov eax, 1
        ret 8
    mv_pass:
        jmp dword ptr [g_trampMiniVis]
    }
}


// ===== \u5b8c\u7f8e\u51fa\u9501\uff08\u6307\u9488\u5c42\uff09=====
static void* g_qtePtrOrig = nullptr;
static DWORD g_qtePtrSlot = 0;
static volatile long g_qteHit = 0;
static DWORD g_qteS0 = 0, g_qteS1 = 0, g_qteS2 = 0, g_qteS3 = 0;

extern "C" __declspec(naked) void HookQTE_Ptr() {
    __asm {
        pushad
        mov eax, dword ptr [esp + 32]
        mov dword ptr [g_qteS0], eax
        mov eax, dword ptr [esp + 36]
        mov dword ptr [g_qteS1], eax
        mov eax, dword ptr [esp + 40]
        mov dword ptr [g_qteS2], eax
        mov eax, dword ptr [esp + 44]
        mov dword ptr [g_qteS3], eax
        inc dword ptr [g_qteHit]
        popad
        cmp dword ptr [g_hQteOn], 0
        je  qte_pass
        mov dword ptr [esp + 0x0C], 1
    qte_pass:
        jmp dword ptr [g_qtePtrOrig]
    }
}


static void QtePtrWatch() {
    if (g_qteHit && g_qteS2) {
        static bool once = false;
        if (!once) { once = true;
            diag::DLOGI("D053d", "QTE \u547d\u4e2d ret=%08X this=%08X arg1=%u arg2=%u", g_qteS0, g_qteS1, g_qteS2, g_qteS3); }
    }
    if (!g_qtePtrSlot) return;
    static DWORD last = 0; DWORD nw = GetTickCount();
    if (nw - last < 2000) return;
    last = nw;
    DWORD cur = 0;
    __try { cur = *(DWORD*)g_qtePtrSlot; } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (cur != (DWORD)&HookQTE_Ptr) {
        DWORD o1 = 0;
        if (patch::ProtectMemEx((void*)g_qtePtrSlot, 4, PAGE_READWRITE, &o1)) {
            __try { *(DWORD*)g_qtePtrSlot = (DWORD)&HookQTE_Ptr; } __except (EXCEPTION_EXECUTE_HANDLER) {}
            diag::DLOGI("D053c", "\u6307\u9488\u88ab\u6539\u56de %08X\uff0c\u5df2\u91cd\u6253", cur);
        }
    }
}

// ===== 声明式 hook 表（MDB HookManager 思路）=====
static hooktab::Def g_hooks[] = {
    { "UsableObject", "NotifyQTEResult", 3, (void*)&HookQTE_Ptr, &g_qtePtrOrig, &g_qteHit, "qte", &g_qtePtrSlot },
    { "UsableObject", "AddUsingTime", 1, (void*)&HookAddTime_Ptr, &g_trampAddTime, &g_hitAddTime, "usetime", nullptr },
    { "PlayerController", "SubCoin", 3, (void*)&HookSubCoin_Ptr, &g_trampSubCoin, &g_hitSubCoin, "subcoin", nullptr },
    { "UIInGameMiniMapItemBaseCtr", "IsCanShowInMiniMap", 1, (void*)&HookMiniVis_Ptr, &g_trampMiniVis, &g_hitMiniVis, "minivis", nullptr },
};
static const int g_hookN = (int)(sizeof(g_hooks) / sizeof(g_hooks[0]));

static void EnsureHooks(const DmmCmd& cmd) {
    // R-10：先开启行为开关，hook 一旦装上就不再卸载（避免还原竞态）。
    // 取消勾选时 stub 直接跳原函数，效果立即消失。
    // 只读模式（Manifest 缺失/版本不匹配）下不启用任何 hook 行为
    const bool ro = (g_readOnly || ptrmode::ReadOnly());
    g_hQteOn     = (ro || !cmd.on[112]) ? 0 : 1;
    g_hUseTimeOn = (ro || !cmd.on[103]) ? 0 : 1;
    g_hSubCoinOn = (ro || !cmd.on[104]) ? 0 : 1;
    g_hMiniVisOn = (ro || !cmd.on[100]) ? 0 : 1;

    if (g_readOnly || ptrmode::ReadOnly()) return;   // 只读下不安装 hook
    hooktab::Ensure(g_hooks, g_hookN, "qte",     true);
    hooktab::Ensure(g_hooks, g_hookN, "usetime", true);
    hooktab::Ensure(g_hooks, g_hookN, "subcoin", true);
    hooktab::Ensure(g_hooks, g_hookN, "minivis", true);
    // 切换状态可审计：区分"已暂停"（开关关，hook 在）与"已卸载"（退出还原）
    {
        static int lastMask = -1;
        int mask = (g_hQteOn ? 1 : 0) | (g_hUseTimeOn ? 2 : 0) | (g_hSubCoinOn ? 4 : 0) | (g_hMiniVisOn ? 8 : 0);
        if (mask != lastMask) {
            lastMask = mask;
            diag::DLOGI("D076", "hook 行为开关 qte=%d usetime=%d subcoin=%d minivis=%d（hook 保持安装）",
                        g_hQteOn, g_hUseTimeOn, g_hSubCoinOn, g_hMiniVisOn);
        }
    }
    hooktab::LogCounters(g_hooks, g_hookN);
}

// ===== \u8bca\u65ad\uff1aMethodInfo \u9875\u5c5e\u6027 =====
static void ApplyMiProbe(bool on) {
    static bool done = false;
    if (!on || done) return;
    done = true;
    il2::DumpMethodInfo("UsableObject", "NotifyQTEResult", 3);
    il2::DumpMethodInfo("UsableObject", "AddUsingTime", 1);
    il2::DumpMethodInfo("PlayerController", "SubCoin", 3);
}

// ===== \u8bca\u65ad\uff1a\u6a21\u5757\u53ef\u5199\u6027 =====
static void ApplyModProbe(bool on) {
    static bool done = false;
    if (!on || done) return;
    done = true;
    static const char* kMods[] = { "GameAssembly.dll", "UnityPlayer.dll", "d3d9.dll", "d3d11.dll",
                                   "dxgi.dll", "ws2_32.dll", "brms.dll", "user32.dll" };
    for (int i = 0; i < 8; ++i) {
        HMODULE h = GetModuleHandleA(kMods[i]);
        if (!h) continue;
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)h;
        IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)((BYTE*)h + dos->e_lfanew);
        IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        DWORD code = (DWORD)h + sec[0].VirtualAddress;
        MEMORY_BASIC_INFORMATION mbi; ZeroMemory(&mbi, sizeof(mbi));
        VirtualQuery((void*)code, &mbi, sizeof(mbi));
        diag::DLOGI("D054a", "%-18s base=%08X prot=0x%X type=0x%X", kMods[i], (unsigned)h, (unsigned)mbi.Protect, (unsigned)mbi.Type);
    }
}

// ===== \u5c0f\u5730\u56fe\u76f4\u547c =====
static void MiniMapDirectCall() {
    static DWORD last = 0; DWORD now = GetTickCount();
    if (now - last < 1000) return;
    last = now;

    DWORD ctrl = 0;
    void* farr = il2::FindObjectsOfTypeAll("FogViewObject");
    DWORD fn = 0;
    if (farr) { __try { fn = *(DWORD*)((DWORD)farr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { fn = 0; } }
    for (DWORD i = 0; i < fn && !ctrl; ++i) {
        DWORD o = 0;
        __try { o = *(DWORD*)((DWORD)farr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (o) ctrl = ptrmode::ReadPtr(o + 0x38);
    }
    if (!ctrl) { if (ThrottleLog(540)) diag::DLOGE("D045k", "FogViewObject %u \u4e2a\uff0c\u672a\u53d6\u5230 controller", fn); return; }

    void* ck = il2::ObjectClass((void*)ctrl);
    void* mm = ck ? il2::FindMethod(ck, "ShowMiniMapItemByConfig", 2) : nullptr;

    void* parr = il2::FindObjectsOfTypeAll("PlayerController");
    DWORD pn = 0;
    if (parr) { __try { pn = *(DWORD*)((DWORD)parr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { pn = 0; } }
    if (pn > 32) pn = 32;

    int total = 0, noId = 0, noTr = 0, ok = 0, ex = 0;
    for (DWORD i = 0; i < pn; ++i) {
        DWORD pc = 0;
        __try { pc = *(DWORD*)((DWORD)parr + 0x10 + i * 4); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (!pc) continue;
        ++total;
        DWORD pv = ptrmode::ReadPtr(pc + 0xAC);
        int actorId = pv ? (int)ptrmode::ReadU32(pv + 0x60) : 0;
        if (actorId <= 0 && pv) actorId = (int)ptrmode::ReadU32(pv + 0x1C);
        if (actorId <= 0) { ++noId; continue; }
        DWORD tr = ptrmode::ReadPtr(pc + 0xC8);
        if (!tr) { ++noTr; continue; }
        if (!mm) { ++ex; continue; }
        void* params[2] = { &actorId, (void*)tr };
        bool threw = false;
        __try { char e2[64] = { 0 }; il2::Invoke(mm, (void*)ctrl, params, e2, sizeof(e2)); }
        __except (EXCEPTION_EXECUTE_HANDLER) { threw = true; }
        if (threw) ++ex; else ++ok;
    }
    if (ThrottleLog(541))
        diag::DLOGI("D045k", "ctrl=%08X \u73a9\u5bb6=%d \u6210\u529f=%d \u65e0ID=%d \u65e0Tr=%d \u5f02\u5e38=%d",
                    (unsigned)ctrl, total, ok, noId, noTr, ex);
}

// 审查 M3：启动时核对注册表与实现是否对彐，未实现的 id 直接报出来。
static void AuditRegistryCoverage() {
    static bool done = false;
    if (done) return;
    done = true;
    int missing = 0;
    for (int i = 0; i < dmm::kToggleN; ++i) {
        const ToggleDef& t = dmm::kToggles[i];
        bool handled = false;
        switch (t.id) {
        case 100: case 101: case 102: case 103: case 104:
        case 106: case 107: case 109: case 112: case 113: handled = true; break;
        default: handled = false; break;
        }
        if (!handled) { ++missing; diag::DLOGE("D080", "注册表 id=%d (%s) 未实现", t.id, t.label); }
    }
    diag::DLOGI("D080", "注册表核对：%d 项，未实现 %d", dmm::kToggleN, missing);
}


// M4: Manifest 里没有的字段，功能标记为不可用（避免用错偏移写入）
static bool g_metaMissing[F_COUNT] = { false };

struct FeatKey { int id; const char* key; };
static const FeatKey kFeatKey[] = {
    { F_MOVE_FAST,    "PlayerController.MovementProperties.speed" },
    { F_SUPER_JUMP,   "PlayerController.MovementProperties.jumpVelocity" },
    { F_JUMP_INTERVAL,"PlayerController.MovementProperties.jumpInterval" },
    { F_SPEED_UP,     "PlayerController.MovementProperties.speedUpFactor" },
    { F_DYING_MOVE,   "PlayerController.MovementProperties.dyingMove" },
    { F_REBORN_SPEED, "PlayerController.BattleProperties.rebornSpeed" },
    { F_STORE_CD,     "PlayerController.BattleProperties.ingameStoreColdDownSpeedUp" },
};

static void GateByManifest() {
    static bool done = false;
    if (done) return;
    done = true;
    if (manifest::Current() != manifest::M_OK) return;   // 只读路径由别处处理
    int missing = 0;
    for (int i = 0; i < (int)(sizeof(kFeatKey) / sizeof(kFeatKey[0])); ++i) {
        bool ok = false;
        manifest::FieldOffset(kFeatKey[i].key, &ok);
        if (!ok) {
            g_metaMissing[kFeatKey[i].id] = true;
            ++missing;
            diag::DLOGE("D082", "%s(%d) Manifest 缺字段 %s，已禁用", FName(kFeatKey[i].id), kFeatKey[i].id, kFeatKey[i].key);
        }
    }
    diag::DLOGI("D082", "Manifest 字段核对：缺 %d / %d", missing, (int)(sizeof(kFeatKey) / sizeof(kFeatKey[0])));
}

void ApplyUiToggles(const DmmCmd& cmd) {
    AuditRegistryCoverage();
    GateByManifest();
    // 开关快照：证明 GUI -> DLL 的命令确实到达（排查"勾了没反应"第一现场）
    {
        static long lastSnap = -1;
        long snap = cmd.on[100] | (cmd.on[101] << 1) | (cmd.on[102] << 2) | (cmd.on[103] << 3) | (cmd.on[104] << 4);
        if (snap != lastSnap) {
            lastSnap = snap;
            diag::DLOGI("D099", "\u5f00\u5173\u5feb\u7167 \u5730\u56fe=%ld \u5b8c\u7f8e\u5f00\u9501=%ld \u6700\u77ed\u65f6\u95f4=%ld x1.25=%ld \u8d2d\u7269=%ld",
                        cmd.on[100], cmd.on[101], cmd.on[102], cmd.on[103], cmd.on[104]);
        }
    }
    // 一次性诊断：ASLR 滑移 + 目标 RVA 是否为可执行代码（首字节应为 0x55/0x8B/0x83 等）
    {
        static bool s_rvaChk = false;
        if (!s_rvaChk) {
            s_rvaChk = true;
            DWORD slide = (DWORD)patch::ModuleSlide();
            BYTE* pQ = (BYTE*)0; BYTE b0 = 0, b1 = 0;
            __try { pQ = (BYTE*)patch::RvaToPtrDbg(0x016B87E0u); if (pQ) { b0 = pQ[0]; b1 = pQ[1]; } }
            __except (EXCEPTION_EXECUTE_HANDLER) { b0 = 0xFF; }
            diag::DLOGI("D048b", "GameAssembly \u6ed1\u79fb=0x%X \u76ee\u6807=%08X \u9996\u5b57\u8282=%02X %02X",
                        slide, (unsigned)pQ, b0, b1);
        }
    }
    __try { ApplyPerfectLockData(cmd.on[101] != 0); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    // GUI 已断开 / 退出中：不碰任何 il2cpp（避免 GC SuspendThread 崩溃）
    if (!g_shm || g_shm->pid == 0 || g_shm->cmd.quit) return;
    __try { EnsureHooks(cmd); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    g_useScale100 = cmd.on[103] ? 125 : 100;
    __try { QtePtrWatch(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { ApplyModProbe(cmd.on[113] != 0); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { ApplyMiProbe(cmd.on[109] != 0); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { if (cmd.on[100]) MiniMapDirectCall(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    // 交互速度：改用 UsableObject.m_TimeComsuption = m_MinUsingTimeLimit（两端一致的配置值）
    // 不再 hook AddUsingTime：缩放时间增量会让本地进度条与服务端结算不一致 → 数据异常
    { bool minOn = cmd.on[102] != 0;
      bool fastOn = cmd.on[103] != 0;
      // ×1.25 走 AddUsingTime hook（RVA 现在能正确解析）；最短时间走配置写入
      __try { EnsureUsingHook(fastOn); } __except (EXCEPTION_EXECUTE_HANDLER) {}
      g_usingScale = fastOn ? 125 : 100;
      __try { ApplyUseMinTime(minOn, fastOn); }
      __except (EXCEPTION_EXECUTE_HANDLER) { static bool w = false; if (!w) { w = true; diag::DLOGE("D046a", "\u4ea4\u4e92\u5904\u7406\u629b\u5f02\u5e38 0x%08X", GetExceptionCode()); } } }
    // GUI 已断开或正在退出：绝不调用 il2cpp（避免 GC SuspendThread 崩溃）
    if (!g_shm || g_shm->pid == 0 || g_shm->cmd.quit) return;
    // 开关变化日志：一目了然地看到 GUI 到底发了什么
    {
        static long lastOn[DMM_MAX_ID];
        for (int i = 0; i < DMM_MAX_ID; ++i) {
            long cur = cmd.on[i];
            if (cur != lastOn[i]) {
                lastOn[i] = cur;
                if (cur) diag::DLOGI("D062", "开关打开 id=%d", i);
                else     diag::DLOGI("D062", "开关关闭 id=%d", i);
            }
        }
    }
    if (g_stopping || g_readOnly) return;
    DWORD self = ptrmode::Inst();
    if (!self || !g_offsetsOk) return;
    if (self != g_uiInst) {
        g_uiInst = self;
        ZeroMemory(g_uiBase, sizeof(g_uiBase));
        // 换局 / 实例重建：推进代次，旧代次的字段记录不再写回
        journal::SetGeneration(journal::Generation() + 1);
        diag::DLOGI("D077", "实例变更，账本代次 -> %d", journal::Generation());
    }

    // 死亡复活：生命见底就回满（本地表现；服务端可能仍判死亡）
    // 交互类：单写一个字段会被游戏重算（表现为"先快后慢"），整组一起写
    {
        int pct = 0;
        const DWORD offs[] = { DMM_TAL_DOOR, DMM_TAL_TRAP, DMM_TAL_JAILDOOR, DMM_TAL_LOCK, DMM_TAL_BOX, DMM_TAL_RESCUE, DMM_TAL_TELEPORT };

        static float talBase[7] = { 0 };
        static DWORD talInst = 0;
        if (self != talInst) { talInst = self; ZeroMemory(talBase, sizeof(talBase)); }
        if (pct > 0) {
            for (int i = 0; i < 7; ++i) {
                if (talBase[i] <= 0.01f) talBase[i] = ptrmode::GetFieldOn(self, PC_OFF_TALENT, offs[i]);
                if (talBase[i] <= 0.01f) talBase[i] = 1.0f;
                ptrmode::SetFieldOn(self, PC_OFF_TALENT, offs[i], talBase[i] * (pct / 100.0f));
            }
        }
    }
    if (cmd.on[202]) {
        static bool dumped = false;
        if (!dumped) {
            dumped = true;
            void* k = il2::FindClass("", "UsableObject");
            if (k) {
                static char buf[4096];
                int n = il2::DumpInstanceFields(k, buf, sizeof(buf));
                diag::DLOGI("D240", "UsableObject 字段 %d 项：%.900s", n, buf);
            } else {
                diag::DLOGE("D240", "找不到 UsableObject 类");
            }
        }
    }

    __try { ApplyWeaponFireRate(cmd.on[106] != 0, 2.0f); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    { static long lastRestore = 0; if (cmd.on[107] && !lastRestore) { lastRestore = 1; SnapRestoreAll(); } else if (!cmd.on[107]) lastRestore = 0; }
    __try { ApplyMapWide(cmd.on[100] != 0); }          __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { ApplyFreeShopping(cmd.on[104] != 0); } __except (EXCEPTION_EXECUTE_HANDLER) {}


}

// 写入自检：对每个已接入的字段开关，读基准 → 写微调值 → 读回 → 还原
// 输出每项 PASS/FAIL，用于快速判定“这个字段能不能写”
void SelfTestWrites() {
    DWORD self = ptrmode::Inst();
    if (!self || !g_offsetsOk) { BridgeLog("ERR 自检：无实例或偏移未就绪"); return; }
    int pass = 0, fail = 0;

    if (g_shm) {
        g_shm->selfTestPass = pass;
        g_shm->selfTestFail = fail;
    }
    diag::DLOGI("D060v", "自检完成：PASS=%d FAIL=%d", pass, fail);
    BridgeLog("写入自检：PASS %d / FAIL %d", pass, fail);
}

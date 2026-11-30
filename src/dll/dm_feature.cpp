// dm_feature.cpp - feature table, writes, self-test, calibration, probes
#include "dm_feature.h"
#include "dm_bridge.h"
#include "dm_ptr.h"
#include "dm_motion.h"
#include "../core/dm_diag.h"
#include "../core/dm_enc.h"
#include <stdio.h>
#include <string.h>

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
// FeatureDesc / g_fd / FD_N 声明见 dm_feature.h
#define DMM_AS_DESC(id, sec, label, unit, desc, slot, off, kind, lo, hi, def, mode) \
    { id, slot, off, kind, (float)lo, (float)hi, (float)def, mode },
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

static DWORD g_lastApply = 0;

// 还原所有已开启的功能（退出/安全模式用）
void RestoreAllFeatures() {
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

void ApplyFeatures(const DmmCmd& cmd) {
    if (g_paused) {
        static DWORD pLast = 0;
        DWORD pNow = GetTickCount();
        if (pNow - pLast > 5000) { pLast = pNow; BridgeLog("WARN 功能写入被暂停（自检/校准未结束）"); }
        return;
    }
    DWORD self = ptrmode::Inst();
    if (g_readOnly) return;
    if (!self || !g_offsetsOk) return;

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
    // 无节流：Worker 每轮进入都写，对被游戏重算的字段形成"持续压制"，同时统计被改回次数
    g_lastApply = now;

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
// 自动写入探针：就绪 3 秒后，DLL 自己写一次再读回，不需要用户点任何按钮。
// 目的：把"命令通道没通" 与 "写入通道坏了" 两种可能彻底分开。
// ---------------------------------------------------------------------------
DWORD g_probedInst = 0;      // 已探测过的实例（换局重探）

#if DM_DIAG
void AutoWriteProbe() {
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
void AutoSweepMatch() {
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
void FieldWatch() {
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

#endif

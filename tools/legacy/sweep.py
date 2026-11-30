import io

# ---------- 1) shm 开关 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p1, encoding='utf-8').read()
if "autoSweep" not in s:
    s = s.replace("    volatile long mtHook;", "    volatile long mtHook;\n    volatile long autoSweep;   // 1 = 进入对局后自动扫描候选偏移")
    io.open(p1, 'w', encoding='utf-8').write(s)

# ---------- 2) DLL：自动扫描 ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()

if "AutoSweepMatch" not in c:
    sweep = r'''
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
    { 0xA4, 0x10, "Battle.life"             },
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

'''
    c = c.replace("static DWORD WINAPI Worker(LPVOID) {", sweep + "static DWORD WINAPI Worker(LPVOID) {")

    # 触发：对局中每 6 秒推进一个候选
    c = c.replace('''        // 对局探针：只有进入对局（血量>0 且实例有效）才跑，每局一次''',
'''        // 自动扫描：进入对局后逐个候选推进（每 6 秒一个）
        {
            static DWORD swLast = 0;
            if (g_shm && g_shm->cmd.autoSweep && ptrmode::Inst() && ptrmode::Life() > 0.0f
                && rbNow - swLast > 6000) {
                swLast = rbNow;
                __try { AutoSweepMatch(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog("SWEEP 异常"); }
            }
        }
        // 对局探针：只有进入对局（血量>0 且实例有效）才跑，每局一次''')
    c = c.replace("            g_mtEnabled = g_shm->cmd.mtHook ? 1 : 0;",
                  "            g_mtEnabled = g_shm->cmd.mtHook ? 1 : 0;")
    io.open(p2, 'w', encoding='utf-8').write(c)
    print("auto sweep added")

# ---------- 3) GUI 开关 ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
if "autoSweep" not in g:
    g = g.replace('''            bool wt = g_writeTrace != 0;''',
'''            bool sw = g_autoSweep != 0;
            if (ImGui::Checkbox("自动偏移扫描（进对局后）", &sw)) {
                g_autoSweep = sw ? 1 : 0;
                if (g_shm) { g_shm->cmd.autoSweep = g_autoSweep; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
                Toast2(sw ? L"已开启：进对局后自动扫描候选偏移" : L"已关闭自动扫描");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("每 6 秒试一个候选字段（写 1.5 倍再还原）\\n自动判定「可持续/半衰/被重算」并写 autotest.txt");

            bool wt = g_writeTrace != 0;''')
    g = g.replace("static int   g_writeTrace = 0;", "static int   g_writeTrace = 0;\nstatic int   g_autoSweep = 1;")
    g = g.replace('{ "settings", "wtrace", 0,  &g_writeTrace },', '{ "settings", "wtrace", 0,  &g_writeTrace },\n    { "settings", "sweep", 1,   &g_autoSweep },')
    g = g.replace('g_shm->cmd.writeTrace = g_writeTrace; g_shm->cmd.mtHook = g_mtHook;',
                  'g_shm->cmd.writeTrace = g_writeTrace; g_shm->cmd.mtHook = g_mtHook; g_shm->cmd.autoSweep = g_autoSweep;')
    io.open(p3, 'w', encoding='utf-8').write(g)
    print("gui toggle added")

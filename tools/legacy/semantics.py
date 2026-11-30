import io, re

# ---------- 1) 功能表按真实语义重写 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p1, encoding='utf-8').read()
start = s.index("#define DMM_FEATURES(X)")
end = s.index("#define DMM_AS_ENUM")
feats = [
 ("F_MOVE_FAST",     "人物", "移动速度", "%", "移动速度倍率（相对当前基准，100% 为原速）",              "PC_OFF_MOVE", "0x08", "1", "100", "250", "150"),
 ("F_SUPER_JUMP",    "人物", "跳跃初速", "",  "起跳初速度，决定跳跃高度",                                "PC_OFF_MOVE", "0x28", "0", "3",   "15",  "9"),
 ("F_JUMP_INTERVAL", "人物", "跳跃间隔", "s", "连续起跳的最小间隔，越小连跳越快",                        "PC_OFF_MOVE", "0x38", "0", "0.1", "2",   "1"),
 ("F_SPEED_UP",      "人物", "加速倍率", "%", "冲刺/加速状态的倍率（实测基准约 20）",                    "PC_OFF_MOVE", "0x10", "1", "100", "400", "150"),
]
lines = ["#define DMM_FEATURES(X) \\"]
for i, f in enumerate(feats):
    cont = " \\" if i < len(feats) - 1 else ""
    lines.append('    X(%-16s "%s", "%s", "%s", "%s", \\' % ('%s,' % f[0], f[1], f[2], f[3], f[4]))
    lines.append('      %s, %s, %s, %s, %s, %s)%s' % (f[5], f[6], f[7], f[8], f[9], f[10], cont))
macro = "\n".join(lines) + "\n"
macro += '''
// 待定位功能（语义已确认，但偏移未验证，暂不提供开关）
//   完美开锁   —— 让开锁结算为"完美"，不是加快开锁速度
//   开物加速   —— 对"所有可交互物"加速（门、箱子、道具…），不是只加快开门
//   视野雾距   —— 需改 Camera 相关字段，与 ViewProperties 无关
//   满级天赋   —— 需写 TalentProperties 多个字段，当前偏移未验证
'''
s = s[:start] + macro + "\n" + s[end:]
io.open(p1, 'w', encoding='utf-8').write(s)
print("features rewritten:", s.count("    X(F_"))

# ---------- 2) 写入追踪（默认关闭，设置页可开） ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
if "g_writeTrace" not in c:
    c = c.replace("static DWORD g_lastApply = 0;",
'''static volatile long g_writeTrace = 0;   // 1 = 记录前 20 次写入的 before/after
static long g_traceCount = 0;

static DWORD g_lastApply = 0;''')
    c = c.replace('''        float v = ComputeValue(d, g_base[d.id], want, g_lastWritten[d.id]);
        if (v < 0.0f) continue;
        for (int t = 0; t < tn; ++t) WriteFeature(d, targets[t], v);''',
'''        float v = ComputeValue(d, g_base[d.id], want, g_lastWritten[d.id]);
        if (v < 0.0f) continue;
        float preRaw = g_writeTrace ? ReadFeature(d, self) : 0.0f;
        for (int t = 0; t < tn; ++t) WriteFeature(d, targets[t], v);
        if (g_writeTrace && g_traceCount < 20) {
            ++g_traceCount;
            float post = ReadFeature(d, self);
            BridgeLog("TRACE 功能%d obj+0x%X+0x%X: %.3f -> %.3f (读回 %.3f)",
                      d.id, d.objSlot, d.fieldOff, preRaw, v, post);
        }''')
    c = c.replace("            if (g_shm->cmd.wantSelfTest)",
                  "            g_writeTrace = (int)g_shm->cmd.writeTrace;\n            if (g_shm->cmd.wantSelfTest)")
    io.open(p2, 'w', encoding='utf-8').write(c)
    print("write trace added")

p3 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s3 = io.open(p3, encoding='utf-8').read()
if "writeTrace" not in s3:
    s3 = s3.replace("    volatile long wantBrmsImp;", "    volatile long wantBrmsImp;\n    volatile long writeTrace;   // 1 = 记录写入前后值（调试）")
    io.open(p3, 'w', encoding='utf-8').write(s3)

p4 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p4, encoding='utf-8').read()
g = g.replace('''            bool nh = g_netHook != 0;''',
'''            bool wt = g_writeTrace != 0;
            if (ImGui::Checkbox("记录写入前后值（调试）", &wt)) {
                g_writeTrace = wt ? 1 : 0;
                if (g_shm) { g_shm->cmd.writeTrace = g_writeTrace; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("开启后每项功能的前几次写入会记录 偏移 / 目标值 / 读回值\\n用于确认写入到底有没有落到游戏内存");

            bool nh = g_netHook != 0;''')
g = g.replace("static int   g_netHook   = 0;", "static int   g_netHook   = 0;\nstatic int   g_writeTrace = 0;")
g = g.replace('{ "settings", "nethook",0,  &g_netHook },', '{ "settings", "nethook",0,  &g_netHook },\n    { "settings", "wtrace", 0,  &g_writeTrace },')
g = g.replace('    if (g_shm) { g_shm->cmd.netLog = g_netLog; g_shm->cmd.netHook = g_netHook; InterlockedIncrement(&g_shm->cmd.seq); }',
              '    if (g_shm) { g_shm->cmd.netLog = g_netLog; g_shm->cmd.netHook = g_netHook; g_shm->cmd.writeTrace = g_writeTrace; InterlockedIncrement(&g_shm->cmd.seq); }')
io.open(p4, 'w', encoding='utf-8').write(g)
print("trace toggle added")

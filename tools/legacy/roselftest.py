import io

# ---------- 1) 自检分级：1=只读 2=写入 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()

c = c.replace("static void SelfTestFeatures() {\n    DWORD self = ptrmode::Inst();",
'''// writeTest=false：只验证指针链与字段可读（不写内存，零风险）
// writeTest=true ：试写 5% 后立即还原（能确认偏移是否真的对，但有写入痕迹）
static void SelfTestFeatures(bool writeTest) {
    DWORD self = ptrmode::Inst();''')

c = c.replace('''        float before = ReadFeature(d, self);
        float target = (d.kind == FK_PCT)''',
'''        float before = ReadFeature(d, self);
        if (!writeTest) {
            bool readable = (before != 0.0f) || (d.objSlot && ptrmode::ReadPtr(self + d.objSlot));
            if (readable) { ++ok;  BridgeLog("OK 只读 功能%d: %.2f", d.id, before); }
            else          { ++bad; BridgeLog("ERR 只读 功能%d: 不可读", d.id); }
            continue;
        }
        float target = (d.kind == FK_PCT)''')

c = c.replace('            if (g_shm->cmd.wantSelfTest)   { g_shm->cmd.wantSelfTest = 0; SelfTestFeatures(); }',
              '            if (g_shm->cmd.wantSelfTest)   { int m = (int)g_shm->cmd.wantSelfTest; g_shm->cmd.wantSelfTest = 0; SelfTestFeatures(m == 2); }')

# ---------- 2) IAT 钩子按需挂载 ----------
c = c.replace('''    __try { InstallNetHooks(); } __except (EXCEPTION_EXECUTE_HANDLER) {''',
'''    // 默认不挂 IAT 钩子：改 .idata 是可被扫描的特征，只在用户显式开启时装
    if (g_shm && g_shm->cmd.netHook) {
    __try { InstallNetHooks(); } __except (EXCEPTION_EXECUTE_HANDLER) {''')
c = c.replace('''        diag::DLOGE("D181", "上报钩子异常");
    }''',
'''        diag::DLOGE("D181", "上报钩子异常");
    }
    } else {
        BridgeLog("网络钩子未启用（设置页可开）");
    }''')
io.open(p1, 'w', encoding='utf-8').write(c)
print("selftest graded + hooks gated")

# ---------- 3) shm + GUI ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p2, encoding='utf-8').read()
if "netHook" not in s:
    s = s.replace("    volatile long netLog;", "    volatile long netLog;\n    volatile long netHook;   // 1 = 挂载网络 IAT 钩子（有可检测风险）")
    io.open(p2, 'w', encoding='utf-8').write(s)

p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()

# 两个自检按钮
g = g.replace('''            if (ImGui::Button("功能自检", ImVec2(130, 30))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantSelfTest = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"已请求功能自检"); }
                else Toast2(L"DLL 未连接");
            }''',
'''            if (ImGui::Button("只读自检", ImVec2(100, 30))) {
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
                ImGui::SetTooltip("试写 5% 后立即还原，能确认偏移真伪\\n但会产生短时写入痕迹，建议只在训练营用");''')

# 网络钩子开关
g = g.replace('''            bool nl = g_netLog != 0;''',
'''            bool nh = g_netHook != 0;
            if (ImGui::Checkbox("挂载网络钩子（IAT）", &nh)) {
                g_netHook = nh ? 1 : 0;
                if (g_shm) { g_shm->cmd.netHook = g_netHook; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
                Toast2(nh ? L"网络钩子将在下次注入时挂载" : L"网络钩子已关闭");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("改写各模块的 .idata，可统计/拦截 BRMS 上报\\n注意：这是可被反作弊扫描到的特征，默认关闭");

            bool nl = g_netLog != 0;''')
g = g.replace("static int   g_netLog    = 1;", "static int   g_netLog    = 1;\nstatic int   g_netHook   = 0;")
g = g.replace('{ "settings", "netlog", 1,   &g_netLog },', '{ "settings", "netlog", 1,   &g_netLog },\n    { "settings", "nethook",0,  &g_netHook },')
g = g.replace('    if (g_shm) { g_shm->cmd.netLog = g_netLog; InterlockedIncrement(&g_shm->cmd.seq); }',
              '    if (g_shm) { g_shm->cmd.netLog = g_netLog; g_shm->cmd.netHook = g_netHook; InterlockedIncrement(&g_shm->cmd.seq); }')
io.open(p3, 'w', encoding='utf-8').write(g)
print("gui: selftest split + nethook toggle")

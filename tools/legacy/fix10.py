import io, re

# ---------- DLL ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()

# 1) 钉住 DLL，防止退出时被卸载 -> IAT 残留野指针 -> 游戏无响应
if "MODULE_HANDLE_EX_FLAG_PIN" not in c:
    c = c.replace("static DWORD WINAPI Worker(LPVOID) {",
'''// 钉住本 DLL：退出时若被卸载，IAT 里残留的函数指针会指向已释放内存，
// 表现为"关游戏卡死不响应"。GET_MODULE_HANDLE_EX_FLAG_PIN 让 DLL 不可卸载。
static void PinSelf() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       (LPCSTR)&PinSelf, &self);
}

static DWORD WINAPI Worker(LPVOID) {''')
    c = c.replace("    HideCurrentThread();", "    PinSelf();\n    HideCurrentThread();")

# 2) 主线程钩子降频：每 8 次 PeekMessage 才做一次工作
c = c.replace('''static BOOL WINAPI Hook_PeekMessageW(LPMSG msg, HWND hwnd, UINT mn, UINT mx, UINT rm) {
    InterlockedIncrement(&g_mtTicks);
    __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}''',
'''static BOOL WINAPI Hook_PeekMessageW(LPMSG msg, HWND hwnd, UINT mn, UINT mx, UINT rm) {
    long t = InterlockedIncrement(&g_mtTicks);
    if ((t & 7) == 0 && g_mtEnabled) {           // 每 8 次做一次，降低对消息泵的侵入
        __try { MainThreadWork(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }''')

# 3) 开关变量
c = c.replace("static volatile long g_mtTicks = 0;",
              "static volatile long g_mtEnabled = 1;    // 设置页可关\nstatic volatile long g_mtTicks = 0;")

# 4) 自动追踪前 10 次写入（无需用户勾选）
c = c.replace("        float preRaw = g_writeTrace ? ReadFeature(d, self) : 0.0f;",
              "        float preRaw = ReadFeature(d, self);")
c = c.replace("        if (g_writeTrace && g_traceCount < 20) {",
              "        if ((g_writeTrace || g_traceCount < 10) && g_traceCount < 20) {")

# 5) 设置项
c = c.replace("            g_writeTrace = (int)g_shm->cmd.writeTrace;",
              "            g_writeTrace = (int)g_shm->cmd.writeTrace;\n            g_mtEnabled = g_shm->cmd.mtHook ? 1 : 0;")
io.open(p1, 'w', encoding='utf-8').write(c)
print("dll: pin + throttle + autoreport")

# ---------- shm ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p2, encoding='utf-8').read()
if "mtHook" not in s:
    s = s.replace("    volatile long writeTrace;", "    volatile long writeTrace;\n    volatile long mtHook;      // 1 = 主线程调度（默认开）")
    io.open(p2, 'w', encoding='utf-8').write(s)

# ---------- GUI ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()

# 6) 删除状态页的 "SR_DMM" 标题
g = g.replace('            ImGui::TextColored(ImVec4(0.35f, 0.65f, 1.0f, 1), "SR_DMM");\n            ImGui::Separator();\n', '')

# 7) 阶段简化为两态
g = g.replace('''            const char* stage = (g_shm && g_shm->pid) ? "启动" : "未连接（DLL 未注入）";''',
'''            const char* stage = "启动";
            if (!(g_shm && g_shm->pid)) stage = "未连接（DLL 未注入）";
            else if (g_shm->stage >= 5) stage = "就绪";''')
g = g.replace('''            if (g_shm) {
                switch (g_shm->stage) {
                case 1: stage = "等待游戏模块"; break;
                case 2: stage = "解析模块"; break;
                case 3: stage = "解析密钥环"; break;
                case 4: stage = "解析玩家"; break;
                case 5: stage = "就绪"; break;
                default: stage = "启动"; break;
                }
            }''', '')

# 8) 设置页：主线程调度开关
g = g.replace('''            bool wt = g_writeTrace != 0;''',
'''            bool mth = g_mtHook != 0;
            if (ImGui::Checkbox("主线程调度（PeekMessage 钩子）", &mth)) {
                g_mtHook = mth ? 1 : 0;
                if (g_shm) { g_shm->cmd.mtHook = g_mtHook; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("在主线程执行写入，避免跨线程竞态\\n若关游戏卡死，可先关掉此项对比");

            bool wt = g_writeTrace != 0;''')
g = g.replace("static int   g_writeTrace = 0;", "static int   g_writeTrace = 0;\nstatic int   g_mtHook = 1;")
g = g.replace('{ "settings", "wtrace", 0,  &g_writeTrace },', '{ "settings", "wtrace", 0,  &g_writeTrace },\n    { "settings", "mthook", 1,  &g_mtHook },')
g = g.replace('    if (g_shm) { g_shm->cmd.netLog = g_netLog; g_shm->cmd.netHook = g_netHook; g_shm->cmd.writeTrace = g_writeTrace; InterlockedIncrement(&g_shm->cmd.seq); }',
              '    if (g_shm) { g_shm->cmd.netLog = g_netLog; g_shm->cmd.netHook = g_netHook; g_shm->cmd.writeTrace = g_writeTrace; g_shm->cmd.mtHook = g_mtHook; InterlockedIncrement(&g_shm->cmd.seq); }')
io.open(p3, 'w', encoding='utf-8').write(g)
print("gui: label removed, stage simplified, mt toggle")

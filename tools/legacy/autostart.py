import io

# shm 字段
p1 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p1, encoding='utf-8').read()
if "autoSweep" not in s:
    s = s.replace("    volatile long mtHook;", "    volatile long mtHook;\n    volatile long autoSweep;")
    io.open(p1, 'w', encoding='utf-8').write(s)
    print("shm autoSweep added")

# GUI: 开关 + 自动启动
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()

if "g_autoSweep" not in g:
    g = g.replace("static int   g_writeTrace = 0;", "static int   g_writeTrace = 0;\nstatic int   g_autoSweep = 1;\nstatic int   g_autoStart = 0;")
    g = g.replace('{ "settings", "wtrace", 0,  &g_writeTrace },',
                  '{ "settings", "wtrace", 0,  &g_writeTrace },\n    { "settings", "sweep", 1,   &g_autoSweep },\n    { "settings", "autostart", 0, &g_autoStart },')
    g = g.replace('g_shm->cmd.writeTrace = g_writeTrace; g_shm->cmd.mtHook = g_mtHook;',
                  'g_shm->cmd.writeTrace = g_writeTrace; g_shm->cmd.mtHook = g_mtHook; g_shm->cmd.autoSweep = (long)g_autoSweep;')
    print("gui vars wired")

if "自动偏移扫描" not in g:
    g = g.replace('''            bool wt = g_writeTrace != 0;''',
'''            bool sw = g_autoSweep != 0;
            if (ImGui::Checkbox("自动偏移扫描（进对局后）", &sw)) {
                g_autoSweep = sw ? 1 : 0;
                if (g_shm) { g_shm->cmd.autoSweep = g_autoSweep; InterlockedIncrement(&g_shm->cmd.seq); }
                SaveConfig();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("每 6 秒试一个候选字段（写 1.5 倍后立刻还原）\\n自动判定可持续/半衰/被重算，结论写 autotest.txt");
            bool as = g_autoStart != 0;
            if (ImGui::Checkbox("启动时自动拉起并注入", &as)) { g_autoStart = as ? 1 : 0; SaveConfig(); }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("打开 SR 即自动启动游戏并注入，无需点按钮");

            bool wt = g_writeTrace != 0;''')
    print("gui checkboxes added")

# 自动启动线程
if "AutoStartThread" not in g:
    g = g.replace("int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {",
'''static DWORD WINAPI AutoStartThread(LPVOID) {
    Sleep(1500);                       // 等窗口/共享内存就绪
    if (!g_shm) return 0;
    g_shm->cmd.autoSweep = 1;
    InterlockedIncrement(&g_shm->cmd.seq);
    LaunchAndInject();                 // 自动拉起 + 注入
    return 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {''')
    g = g.replace('''    AttachShm();''',
'''    AttachShm();
    LoadConfig();
    if (g_autoStart) CreateThread(nullptr, 0, AutoStartThread, nullptr, 0, nullptr);''')
    io.open(p3, 'w', encoding='utf-8').write(g)
    print("autostart added")

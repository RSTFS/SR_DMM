import io

# shm
p1 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p1, encoding='utf-8').read()
if "wantIl2cpp" not in s:
    s = s.replace("    volatile long writeTrace;", "    volatile long writeTrace;\n    volatile long wantIl2cpp;   // 1 = 列出 PlayerController 方法清单并落盘")
    io.open(p1, 'w', encoding='utf-8').write(s)

# DLL: include + handler
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
if "dm_il2cpp.h" not in c:
    c = c.replace('#include "dm_ptr.h"', '#include "dm_ptr.h"\n#include "dm_il2cpp.h"')

if "DumpIl2cppMethods" not in c:
    c = c.replace("static DWORD WINAPI Worker(LPVOID) {", r'''
// ---------------------------------------------------------------------------
// il2cpp 自检：解析 API → 找 PlayerController → 列出方法清单（只读）
// ---------------------------------------------------------------------------
static void DumpIl2cppMethods() {
    int n = il2::Init();
    BridgeLog("il2cpp API %d/11", n);
    if (!il2::Ready()) { BridgeLog("ERR il2cpp 不完整，无法调方法"); return; }

    void* k = il2::FindClass("", "PlayerController");
    if (!k) k = il2::FindClass(nullptr, "PlayerController");
    if (!k) { BridgeLog("ERR 未找到 PlayerController 类"); return; }

    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\il2cpp_methods.txt", OutDir());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") != 0 || !f) return;
    fprintf(f, "# class=%s\n", il2::ClassName(k));

    void* iter = nullptr;
    int total = 0;
    const char* KEY[] = { "Revive", "Life", "Speed", "Coin", "Lock", "Open",
                          "Jump", "Move", "Die", "Damage", "Buff", "Skill", "Item" };
    for (;;) {
        void* m = nullptr;
        // 复用 ListMethods 不便，这里直接遍历
        void** dummy = &iter;
        extern void* il2method_next(void*, void**);
        break;
    }
    // 用 ListMethods 输出到内存，再按关键字过滤落盘
    static char buf[8192];
    int cnt = il2::ListMethods(k, buf, sizeof(buf), 200);
    fprintf(f, "# methods=%d\n%s\n", cnt, buf);
    fclose(f);

    // 顶栏摘要
    int hit = 0;
    for (int i = 0; i < (int)(sizeof(KEY)/sizeof(KEY[0])); ++i)
        if (strstr(buf, KEY[i])) ++hit;
    diag::DLOGI("D310b", "PlayerController 方法 %d 个，关键字命中 %d 类 -> %s", cnt, hit, path);
    BridgeLog("OK 方法清单 %d 个（命中 %d 类关键字）", cnt, hit);
}

static DWORD WINAPI Worker(LPVOID) {''')
    c = c.replace("            if (g_shm->cmd.wantBrmsImp)",
                  "            if (g_shm->cmd.wantIl2cpp)    { g_shm->cmd.wantIl2cpp = 0; DumpIl2cppMethods(); }\n            if (g_shm->cmd.wantBrmsImp)")
    io.open(p2, 'w', encoding='utf-8').write(c)
print("handler wired")

# GUI button
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
g = g.replace('''            if (ImGui::Button("探测 BRMS 导入", ImVec2(130, 32))) {''',
'''            if (ImGui::Button("il2cpp 自检", ImVec2(130, 32))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantIl2cpp = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"已请求 il2cpp 自检"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("解析 il2cpp API 并列出 PlayerController 的方法清单\\n输出 il2cpp_methods.txt（为\\"调方法\\"做准备）");
            ImGui::SameLine();
            if (ImGui::Button("探测 BRMS 导入", ImVec2(130, 32))) {''')
io.open(p3, 'w', encoding='utf-8').write(g)
print("gui button added")

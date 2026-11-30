import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

if "ProbeBrmsImports" not in c:
    c = c.replace("static DWORD WINAPI Worker(LPVOID) {", r'''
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

static DWORD WINAPI Worker(LPVOID) {''')
    c = c.replace("            if (g_shm->cmd.wantSelfTest)",
                  "            if (g_shm->cmd.wantBrmsImp) { g_shm->cmd.wantBrmsImp = 0; ProbeBrmsImports(); }\n            if (g_shm->cmd.wantSelfTest)")
    io.open(p, 'w', encoding='utf-8').write(c)
    print("BRMS import probe added")

# shm + GUI
p2 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p2, encoding='utf-8').read()
if "wantBrmsImp" not in s:
    s = s.replace("    volatile long wantSelfTest;", "    volatile long wantSelfTest;\n    volatile long wantBrmsImp;")
    io.open(p2, 'w', encoding='utf-8').write(s)

p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
g = g.replace('''            if (ImGui::Button("导出 BRMS", ImVec2(130, 32))) {''',
'''            if (ImGui::Button("探测 BRMS 导入", ImVec2(130, 32))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantBrmsImp = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"已请求探测 BRMS 导入"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("读取 BRMS 内存里已解密的导入表\\n用于判断上报走 ws2_32 还是 schannel（只读）");
            ImGui::SameLine();
            if (ImGui::Button("导出 BRMS", ImVec2(130, 32))) {''')
io.open(p3, 'w', encoding='utf-8').write(g)
print("probe button added")

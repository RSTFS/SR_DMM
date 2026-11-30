import io, re

# ---------- 1) dm_diag: 4 处 ANSI -> 宽字符 + UTF-8 ----------
p = "D:/RS_TFS/AA/SR_DMM/src/core/dm_diag.cpp"
d = io.open(p, encoding='utf-8').read()

# 看看这 4 处的上下文，逐个替换
d = d.replace('''    char path[MAX_PATH] = { 0 };
    if (!GetModuleFileNameA((HMODULE)mbi.AllocationBase, path, MAX_PATH)) {''',
'''    wchar_t wpath[MAX_PATH] = { 0 };
    if (!GetModuleFileNameW((HMODULE)mbi.AllocationBase, wpath, MAX_PATH)) {''')
d = d.replace('DLOGE("D010", "模块: %s", path);', 'DLOGE("D010", "模块: %s", W2U8Log(wpath));')

d = d.replace('''        char name[MAX_PATH] = { 0 };
        GetModuleFileNameA(mods[i], name, MAX_PATH);''',
'''        wchar_t wname[MAX_PATH] = { 0 };
        GetModuleFileNameW(mods[i], wname, MAX_PATH);''')
d = d.replace('DLOGT("D003", "  mod[%02d] base=%08X %s", i, (DWORD)mods[i], name);',
              'DLOGT("D003", "  mod[%02d] base=%08X %s", i, (DWORD)mods[i], W2U8Log(wname));')

# 剩余两处（dir）改成 W
d = d.replace('''    char dir[MAX_PATH] = { 0 };
    GetModuleFileNameA(nullptr, dir, MAX_PATH);''',
'''    wchar_t wdir[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, wdir, MAX_PATH);
    char dir[MAX_PATH] = { 0 };
    WideCharToMultiByte(CP_UTF8, 0, wdir, -1, dir, MAX_PATH, nullptr, nullptr);''')

# ---------- 2) 日志写 UTF-8 BOM ----------
d = d.replace("g_fp = _fsopen(g_path, \"w\", _SH_DENYNO);",
'''g_fp = _fsopen(g_path, "wb", _SH_DENYNO);
    if (g_fp) { fwrite("\\xEF\\xBB\\xBF", 1, 3, g_fp); fflush(g_fp); }''')
io.open(p, 'w', encoding='utf-8').write(d)
print("diag fixed; A calls left:", d.count("GetModuleFileNameA"))

# ---------- 3) GUI 日志也加 BOM ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p2, encoding='utf-8').read()
g = g.replace('''    g_logFp = _fsopen(g_logPath, "w", _SH_DENYNO);
    if (!g_logFp) return;''',
'''    g_logFp = _fsopen(g_logPath, "wb", _SH_DENYNO);
    if (!g_logFp) return;
    fwrite("\\xEF\\xBB\\xBF", 1, 3, g_logFp);      // UTF-8 BOM：让记事本等正确识别编码''')
io.open(p2, 'w', encoding='utf-8').write(g)
print("gui BOM added")

import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
c = c.replace("static volatile long g_mtEnabled = 1;    // 设置页可关\n", "")
c = c.replace("typedef BOOL (WINAPI* PFN_PeekMessageW)(LPMSG, HWND, UINT, UINT, UINT);",
              "static volatile long g_mtEnabled = 1;   // 设置页可关\n\ntypedef BOOL (WINAPI* PFN_PeekMessageW)(LPMSG, HWND, UINT, UINT, UINT);")
io.open(p, 'w', encoding='utf-8').write(c)
print("hoisted")

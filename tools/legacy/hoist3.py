import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
c = c.replace("static volatile long g_mtAlive = 0;     // 主线程调度是否已就绪",
'''static volatile long g_mtAlive = 0;     // 主线程调度是否已就绪
static HWND     g_gameWnd = nullptr;
static UINT_PTR g_mtTimer = 0;
static WNDPROC  g_origWndProc = nullptr;''')
# 删除后面的重复定义
c = c.replace('''static WNDPROC  g_origWndProc = nullptr;
static HWND     g_gameWnd = nullptr;
static UINT_PTR g_mtTimer = 0;
''', '')
io.open(p, 'w', encoding='utf-8').write(c)
print("globals hoisted")

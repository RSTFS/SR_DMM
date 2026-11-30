import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
# 删除后置声明
c = c.replace("static volatile long g_mtEnabled = 1;   // 设置页可关\n\ntypedef BOOL (WINAPI* PFN_PeekMessageW)", "typedef BOOL (WINAPI* PFN_PeekMessageW)")
# 顶层声明（跟随 g_shm）
c = c.replace("static DmmShared* g_shm = nullptr;",
              "static DmmShared* g_shm = nullptr;\nstatic volatile long g_mtEnabled = 1;   // 主线程调度开关（设置页可关）")
io.open(p, 'w', encoding='utf-8').write(c)
print("moved:", c.count("g_mtEnabled"))

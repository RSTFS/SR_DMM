import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
# 把 g_paused 的声明提到顶层（紧跟 g_shm），删除原处
c = c.replace("static volatile long g_paused = 0;      // 1 = 暂停功能写入（自检/校准时）\n", "")
c = c.replace("static volatile long g_mtEnabled = 1;   // 主线程调度开关（设置页可关）",
              "static volatile long g_paused = 0;      // 1 = 暂停功能写入（自检/校准时，RAII 自动复位）\nstatic volatile long g_mtEnabled = 1;   // 主线程调度开关（设置页可关）")
io.open(p, 'w', encoding='utf-8').write(c)
print("g_paused hoisted:", c.count("g_paused"))

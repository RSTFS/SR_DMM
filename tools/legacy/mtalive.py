import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
c = c.replace("static volatile long g_mtAlive = 0;\n", "")
c = c.replace("static volatile long g_mtEnabled = 1;   // 主线程调度开关（设置页可关）",
              "static volatile long g_mtEnabled = 1;   // 主线程调度开关（设置页可关）\nstatic volatile long g_mtAlive = 0;     // 主线程调度是否已就绪")
io.open(p, 'w', encoding='utf-8').write(c)
print("hoisted g_mtAlive")

import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()
g = g.replace("static int   g_autoSweep = 1;", "static int   g_autoSweep = 1;\nstatic int   g_autoStart = 0;")
io.open(p, 'w', encoding='utf-8').write(g)
print("declared")

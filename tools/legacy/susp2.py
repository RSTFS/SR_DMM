import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()
# 挂起态只尝试 1 次，且等 1.2 秒；避免 loader lock 卡死影响后续
g = g.replace("    for (int k = 0; k < 3; ++k) {\n        HANDLE h = OpenProcess(PROCESS_CREATE_THREAD",
              "    for (int k = 0; k < 1; ++k) {\n        HANDLE h = OpenProcess(PROCESS_CREATE_THREAD")
g = g.replace("if (g_ev && WaitForSingleObject(g_ev, 2500) == WAIT_OBJECT_0) {",
              "if (g_ev && WaitForSingleObject(g_ev, 1200) == WAIT_OBJECT_0) {")
io.open(p, 'w', encoding='utf-8').write(g)
print("suspended attempt limited")

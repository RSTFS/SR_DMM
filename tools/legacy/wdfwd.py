import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()
g = g.replace("// 看门狗：游戏进程消失即复位状态",
              "static DWORD FindGamePid();\n\n// 看门狗：游戏进程消失即复位状态")
io.open(p, 'w', encoding='utf-8').write(g)
print("fwd decl")

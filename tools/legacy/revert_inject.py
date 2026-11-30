import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()

# 移除入口处的附着调用
g = g.replace("    if (AlreadyRunningAttach()) return;      // 游戏已在运行 -> 直接注入\n", "")

# 整段删除 AlreadyRunningAttach
a = g.find("// 游戏已经在跑（4399 登录后）时：直接注入现有进程，不新建进程")
if a >= 0:
    b = g.find("static void LaunchAndInject() {", a)
    g = g[:a] + g[b:]
io.open(p, 'w', encoding='utf-8').write(g)
print("reverted:", "AlreadyRunningAttach" in g)

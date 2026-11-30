import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

# 删除我残留的无效循环
a = c.find("    void* iter = nullptr;\n    int total = 0;\n    const char* KEY[]")
b = c.find("    // 用 ListMethods 输出到内存", a)
if a > 0 and b > a:
    keep = '''    const char* KEY[] = { "Revive", "Life", "Speed", "Coin", "Lock", "Open",
                          "Jump", "Move", "Die", "Damage", "Buff", "Skill", "Item" };

'''
    c = c[:a] + keep + c[b:]

# 前置声明
c = c.replace("static void ProbeBrmsImports();", "static void ProbeBrmsImports();\nstatic void DumpIl2cppMethods();")
io.open(p, 'w', encoding='utf-8').write(c)
print("cleaned; fwd decl added")

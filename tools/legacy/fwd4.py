import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
c = c.replace("static void SelfTestFeatures(bool writeTest);",
              "static void SelfTestFeatures(bool writeTest);\nstatic void ProbeBrmsImports();")
io.open(p, 'w', encoding='utf-8').write(c)
print("fwd decl added")

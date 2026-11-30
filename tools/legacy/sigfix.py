import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
c = c.replace("static void SelfTestFeatures();", "static void SelfTestFeatures(bool writeTest);")
io.open(p, 'w', encoding='utf-8').write(c)
print("sig fixed")

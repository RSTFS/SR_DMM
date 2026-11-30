import io

# 1) 偏移回滚到 0x10/0x18
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.cpp"
d = io.open(p1, encoding='utf-8').read()
d = d.replace("DWORD OFF_LIFE  = 0x08;\nDWORD OFF_MAXLIFE = 0x10;",
              "DWORD OFF_LIFE  = 0x10;   // 探针实测：Battle+0x10=当前生命, +0x18=上限\nDWORD OFF_MAXLIFE = 0x18;")
io.open(p1, 'w', encoding='utf-8').write(d)
print("life/max reverted to 0x10/0x18")

# 2) AutoCalibrate 的 life 搜索从 0x10 开始
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
c = c.replace("for (DWORD o = 0x08; o <= 0x40; o += 8) {", "for (DWORD o = 0x10; o <= 0x40; o += 8) {")
c = c.replace("DWORD lifeOff = 0x08, maxOff = 0x10;", "DWORD lifeOff = 0x10, maxOff = 0x18;")
# 校准判定也要用 0x10/0x18
c = c.replace('''        float f8  = ptrmode::DecField(sub + 0x08);
        float f10 = ptrmode::DecField(sub + 0x10);
        float f18 = ptrmode::DecField(sub + 0x18);''',
'''        float f8  = ptrmode::DecField(sub + 0x10);   // 生命（实测 +0x10）
        float f10 = ptrmode::DecField(sub + 0x18);   // 上限（实测 +0x18）
        float f18 = 0.0f;''')
io.open(p2, 'w', encoding='utf-8').write(c)
print("autocalib ranges fixed")

# 3) 删除功能页提示标签
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
g = g.replace('            ImGui::TextDisabled("勾选启用，滑块调整数值");\n', '')
g = g.replace('            ImGui::TextDisabled("勾选启用，滑块调节数值");\n', '')
io.open(p3, 'w', encoding='utf-8').write(g)
print("hint label removed:", "勾选启用" not in g)

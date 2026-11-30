import io

# 1) 表：修正行尾（多余 ", 0"）
p1 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p1, encoding='utf-8').read()
s = s.replace("PC_OFF_MOVE, 0x08, 1, 100, 250, 150, 1, 0)", "PC_OFF_MOVE, 0x08, 1, 100, 250, 150, 1)")
s = s.replace("//   X(id, 名称, 单位, 对象槽位, 字段偏移, 类型(0=绝对值 1=百分比), 下限, 上限, 默认)",
              "//   X(id, 分组, 名称, 单位, 说明, 槽位, 偏移, 类型(0=绝对值 1=百分比), 下限, 上限, 默认, 执行方式(0=写字段 1=位置驱动))")
io.open(p1, 'w', encoding='utf-8').write(s)
print("table rows:", s.count("PC_OFF_"))

# 2) DLL: struct + 宏 + 派发
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
c = c.replace("struct FeatureDesc { int id; DWORD objSlot; DWORD fieldOff; int kind; float lo, hi, def; };",
              "struct FeatureDesc { int id; DWORD objSlot; DWORD fieldOff; int kind; float lo, hi, def; int mode; };")
c = c.replace("#define DMM_AS_DESC(id, sec, label, unit, desc, slot, off, kind, lo, hi, def) { id, slot, off, kind, lo, hi, def },",
              "#define DMM_AS_DESC(id, sec, label, unit, desc, slot, off, kind, lo, hi, def, mode) { id, slot, off, kind, lo, hi, def, mode },")
io.open(p2, 'w', encoding='utf-8').write(c)
print("dll struct/macro synced")

# 3) GUI: 宏加 mode（忽略）
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
g = g.replace("#define DMM_AS_FEAT(id, sec, label, unit, desc, slot, off, kind, lo, hi, def) { sec, label, unit, desc, id, (float)lo, (float)hi, (float)def },",
              "#define DMM_AS_FEAT(id, sec, label, unit, desc, slot, off, kind, lo, hi, def, mode) { sec, label, unit, desc, id, (float)lo, (float)hi, (float)def },")
io.open(p3, 'w', encoding='utf-8').write(g)
print("gui macro synced")

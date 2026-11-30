import io, re
p = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p, encoding='utf-8').read()

# 移动速度：改成写"乘数"字段（Movement+0x10，探针实测 20.00），不再写每帧重算的结果(0x08)
s = s.replace('''    X(F_MOVE_FAST,     "人物", "移动速度", "%", "移动速度倍率（相对当前基准，100% 为原速）", \\
      PC_OFF_MOVE, 0x08, 1, 100, 250, 150)''',
'''    X(F_MOVE_FAST,     "人物", "移动速度", "%", "改写速度乘数（上游字段），不是每帧重算的结果值\\n100% = 原始乘数，建议 130~180%", \\
      PC_OFF_MOVE, 0x10, 1, 100, 300, 150)''')
io.open(p, 'w', encoding='utf-8').write(s)
print("move speed -> multiplier 0x10")

# Speed() 显示仍读 0x08（结果值），只是不再写它
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.cpp"
d = io.open(p2, encoding='utf-8').read()
if "float SpeedResult()" not in d:
    d = d.replace("bool SetSpeed(", "float SpeedResult() { DWORD m,v,b; if(!HasAll()||!Props(m,v,b)) return 0.0f; return Readable(m,0x40) ? DecF(m + 0x08) : 0.0f; }\n\nbool SetSpeed(")
    d = d.replace("bool SetSpeed(float x)", "bool SetSpeed(float x)", 1)
    io.open(p2, 'w', encoding='utf-8').write(d)
h = io.open("D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.h", encoding='utf-8').read()
if "SpeedResult" not in h:
    h = h.replace("float Speed();", "float Speed();\nfloat SpeedResult();")
    io.open("D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.h", 'w', encoding='utf-8').write(h)
print("SpeedResult added")

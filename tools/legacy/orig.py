import io, re

# 1) 功能表：移速回到 0x08；加速倍率改到 0x18（避免与移速抢同一字段）
p1 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p1, encoding='utf-8').read()
s = s.replace('''    X(F_MOVE_FAST,     "人物", "移动速度", "%", "改写速度乘数（上游字段），不是每帧重算的结果值\\n100% = 原始乘数，建议 130~180%", \\
      PC_OFF_MOVE, 0x10, 1, 100, 300, 150)''',
'''    X(F_MOVE_FAST,     "人物", "移动速度", "%", "按当前速度的百分比加速（100% = 原速，建议 130~180%）", \\
      PC_OFF_MOVE, 0x08, 1, 100, 250, 150)''')
s = s.replace("      PC_OFF_MOVE, 0x10, 1, 100, 400, 150)", "      PC_OFF_MOVE, 0x18, 1, 100, 400, 150)")
io.open(p1, 'w', encoding='utf-8').write(s)
print("table restored:", "0x08, 1, 100, 250, 150" in s)

# 2) 写入节奏回到 400ms；去抖回到 0.5%
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
c = c.replace('''    DWORD interval = (g_mtAlive ? 16 : 120);   // 主线程每帧写；后台兜底才节流
    if (now - g_lastApply < interval) return;''',
'''    if (now - g_lastApply < 400) return;       // 原节奏：400ms 一次，避免高频写入特征''')
c = c.replace('''        if (diff >= -0.02f * v && diff <= 0.02f * v) return -1.0f;''',
'''        if (diff >= -0.005f * v && diff <= 0.005f * v) return -1.0f;''')
io.open(p2, 'w', encoding='utf-8').write(c)
print("cadence restored to 400ms / 0.5%")

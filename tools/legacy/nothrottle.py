import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

# 1) 删除写入节流
c = c.replace('''    DWORD now = GetTickCount();
    if (now - g_lastApply < 400) return;       // 原节奏：400ms 一次，避免高频写入特征
    g_lastApply = now;''',
'''    DWORD now = GetTickCount();
    g_lastApply = now;                          // 无节流：每次进入都写''')

# 2) 删除去抖（变化太小也写）
c = c.replace('''    // 先用"未抖动值"判断是否需要写（否则抖动恒大于阈值，去抖形同虚设）
    if (last > 0.0f) {
        float diff = v - last;
        if (diff >= -0.005f * v && diff <= 0.005f * v) return -1.0f;
    }''',
'''    // 无去抖：每次都写（去抖会让结果字段在被重算后"永远不写"）''')

# 3) 抖动也去掉，写到就是目标值
c = c.replace('''    // 写之前加抖动，并在抖动后重新限幅，避免越界
    float jitter = 1.0f + ((float)(rand() % 41) - 20.0f) / 1000.0f;
    v *= jitter;''',
'''    // 不加抖动：写死目标值，便于观察是否被游戏回写''')

io.open(p, 'w', encoding='utf-8').write(c)
print("throttle/deadband/jitter removed")

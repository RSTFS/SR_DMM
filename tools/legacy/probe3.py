import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

# 1) 去掉"就绪 3 秒后"的错误触发
c = c.replace('''    SetStage(5, "就绪");
    {
        // 就绪 3 秒后自动探针（只跑一次）
        for (int i = 0; i < 6; ++i) { if (g_shm && g_shm->cmd.quit) break; Sleep(500); }
        __try { AutoWriteProbe(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog("PROBE 异常"); }
    }''',
'''    SetStage(5, "就绪");''')

# 2) 主循环里按"对局条件"触发，每局一次
if "g_probedInst" not in c:
    c = c.replace("static void AutoWriteProbe() {",
'''static DWORD g_probedInst = 0;      // 已探测过的实例（换局重探）

static void AutoWriteProbe() {''')

c = c.replace('''        float life = ptrmode::Life(), mx = ptrmode::MaxLife();''',
'''        // 对局探针：只有进入对局（血量>0 且实例有效）才跑，每局一次
        {
            DWORD inst = ptrmode::Inst();
            float lifeNow = ptrmode::Life();
            if (inst && inst != g_probedInst && lifeNow > 0.0f && g_offsetsOk) {
                g_probedInst = inst;
                diag::DLOGI("D274", "进入对局（inst=%08X life=%.1f），开始自动写入探针", inst, lifeNow);
                __try { AutoWriteProbe(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog("PROBE 异常"); }
            }
        }
        float life = ptrmode::Life(), mx = ptrmode::MaxLife();''')

# 3) 探针里把"当前血量/速度"一并记录，作为对局态证据
c = c.replace('''    for (int i = 0; i < FD_N && i < 4; ++i) {''',
'''    BridgeLog("PROBE 对局态: inst=%08X life=%.1f/%.1f speed=%.2f",
              self, ptrmode::Life(), ptrmode::MaxLife(), ptrmode::SpeedResult());
    for (int i = 0; i < FD_N && i < 4; ++i) {''')
io.open(p, 'w', encoding='utf-8').write(c)
print("probe armed on in-match condition")

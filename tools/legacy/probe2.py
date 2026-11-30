import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

if "AutoWriteProbe" not in c:
    c = c.replace("static DWORD WINAPI Worker(LPVOID) {", r'''
// ---------------------------------------------------------------------------
// 自动写入探针：就绪 3 秒后，DLL 自己写一次再读回，不需要用户点任何按钮。
// 目的：把"命令通道没通" 与 "写入通道坏了" 两种可能彻底分开。
// ---------------------------------------------------------------------------
static void AutoWriteProbe() {
    DWORD self = ptrmode::Inst();
    if (!self || !g_offsetsOk) { BridgeLog("PROBE 跳过：Inst/偏移未就绪"); return; }

    for (int i = 0; i < FD_N && i < 4; ++i) {
        const FeatureDesc& d = g_fd[i];
        float before = ReadFeature(d, self);
        if (before <= 0.0f) { BridgeLog("PROBE 功能%d 基准值=0，跳过", d.id); continue; }
        float target = before * 1.25f;
        PauseGuard pg;                       // 期间主循环不插手
        WriteFeature(d, self, target);
        Sleep(30);
        float after = ReadFeature(d, self);
        WriteFeature(d, self, before);       // 立即还原
        Sleep(10);
        bool ok = (after > before ? after - before : before - after) > before * 0.02f;
        BridgeLog("PROBE 功能%d slot=0x%X off=0x%X: %.3f -> %.3f (读回 %.3f) %s",
                  d.id, d.objSlot, d.fieldOff, before, target, after, ok ? "写入有效" : "写入被覆盖/无效");
        diag::DLOGI("D275", "PROBE 功能%d %.3f->%.3f 读回 %.3f", d.id, before, target, after);
    }
    BridgeLog("PROBE 结束：若上面显示'写入被覆盖'，说明该字段每帧重算；若'写入有效'但游戏无感，说明字段选错");
}

static DWORD WINAPI Worker(LPVOID) {''')

    c = c.replace('''    SetStage(5, "就绪");''',
'''    SetStage(5, "就绪");
    {
        // 就绪 3 秒后自动探针（只跑一次）
        for (int i = 0; i < 6; ++i) { if (g_shm && g_shm->cmd.quit) break; Sleep(500); }
        __try { AutoWriteProbe(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog("PROBE 异常"); }
    }''')
    io.open(p, 'w', encoding='utf-8').write(c)
    print("auto write probe added")

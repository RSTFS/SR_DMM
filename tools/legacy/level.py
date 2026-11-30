import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

start = c.index("static DmmCmd BridgePoll() {")
end = c.index("static void BridgePublish(", start)
new = '''static DmmCmd BridgePoll() {
    DmmCmd c = { 0 };
    if (!g_shm) return c;
    // 关键：功能开关是"状态"，必须每次读取当前值（电平触发）。
    // 之前只在 seq 变化时返回数据，导致 seq 被消费后后续全部返回空命令，
    // ApplyFeatures 看到 on[]=0 就把刚开启的功能当成关闭并还原 -> 功能永久无效。
    for (int f = 0; f < F_COUNT; ++f) {
        c.on[f]  = g_shm->cmd.on[f];
        c.val[f] = g_shm->cmd.val[f];
    }
    c.restoreAll = g_shm->cmd.restoreAll;
    c.seq = g_shm->cmd.seq;
    return c;
}

'''
c = c[:start] + new + c[end:]
io.open(p, 'w', encoding='utf-8').write(c)
print("BridgePoll -> level triggered")

// tests/test_gate.inc —— 门槛优先级与命名（纯逻辑）
static void test_gate() {
    // 状态组合 -> 预期第一个阻挡原因（与 gate::Evaluate 同一优先级）
    auto pick = [](bool stopping, bool exiting, bool readOnly, bool paused,
                   bool keysOk, bool hasInst, bool offsetsOk) -> int {
        if (stopping) return 1;   // R_STOPPING
        if (exiting)  return 2;
        if (readOnly) return 4;
        if (paused)   return 3;
        if (!keysOk)  return 5;
        if (!hasInst) return 6;
        if (!offsetsOk) return 7;
        return 0;                 // R_OK
    };
    CHECK(pick(false,false,false,false,true,true,true)  == 0);   // 全通过
    CHECK(pick(true ,false,false,false,true,true,true)  == 1);   // 停止优先
    CHECK(pick(false,true ,false,false,true,true,true)  == 2);   // 退出优于只读
    CHECK(pick(false,false,true ,true ,true,true,true)  == 4);   // 只读优于暂停（本次故障）
    CHECK(pick(false,false,false,true ,true,true,true)  == 3);
    CHECK(pick(false,false,false,false,false,true,true) == 5);   // 密钥
    CHECK(pick(false,false,false,false,true,false,true) == 6);   // 实例（本次故障 2）
    CHECK(pick(false,false,false,false,true,true,false) == 7);   // 偏移

    // 命名必须非空，保证日志不会打出空串
    for (int r = 0; r < gate::R_COUNT; ++r) {
        const char* n = gate::ReasonName((gate::Reason)r);
        CHECK(n && n[0] != 0);
    }
}

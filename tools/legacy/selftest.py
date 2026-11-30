import io

# ---------- 1) ptrmode: EncBool 读写 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.cpp"
d = io.open(p1, encoding='utf-8').read()
if "DecBoolField" not in d:
    d = d.replace("} // namespace ptrmode", r'''
// EncBool：2 字节 { byte raw; byte key }，真值约定 raw^key==0x80（按 m_IsLocalPlayer 实测）
bool DecBoolField(DWORD a) {
    if (!Readable(a, 2)) return false;
    uint8_t raw = RdB(a), key = RdB(a + 1);
    return (uint8_t)(raw ^ key) == 0x80;
}
bool EncBoolField(DWORD a, bool v) {
    if (!Readable(a, 2)) return false;
    uint8_t key = RdB(a + 1);
    if (key == 0) key = 0xA5;                 // 未初始化时给个确定密钥
    RdB(a + 1) = key;
    RdB(a) = (uint8_t)((v ? 0x80 : 0x00) ^ key);
    return true;
}

} // namespace ptrmode''')
    io.open(p1, 'w', encoding='utf-8').write(d)

h = io.open("D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.h", encoding='utf-8').read()
if "DecBoolField" not in h:
    h = h.replace("float DecField(DWORD addr);", "float DecField(DWORD addr);\nbool  DecBoolField(DWORD addr);\nbool  EncBoolField(DWORD addr, bool v);")
    io.open("D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.h", 'w', encoding='utf-8').write(h)
print("EncBool added")

# ---------- 2) DLL: 自检命令 ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
if "SelfTestFeatures" not in c:
    c = c.replace("static DWORD WINAPI Worker(LPVOID) {", r'''
// ---------------------------------------------------------------------------
// 功能自检：逐个试写 → 读回 → 还原，报告每个功能是否真的能写进内存
// ---------------------------------------------------------------------------
static void SelfTestFeatures() {
    DWORD self = ptrmode::Inst();
    if (!self) { BridgeLog("ERR 自检失败：Inst 为空"); return; }
    int ok = 0, bad = 0;
    for (int i = 0; i < FD_N; ++i) {
        const FeatureDesc& d = g_fd[i];
        float before = ReadFeature(d, self);
        float target = (d.kind == FK_PCT)
                     ? (before > 0 ? before * 1.05f : d.def)   // 只动 5%，安全
                     : (before > 0 ? before * 1.05f : d.def);
        WriteFeature(d, self, target);
        Sleep(20);
        float after = ReadFeature(d, self);
        WriteFeature(d, self, before);                          // 立即还原
        Sleep(10);
        bool changed = (after > before ? after - before : before - after) > (before * 0.01f + 0.001f);
        if (changed) { ++ok;  BridgeLog("OK 自检 功能%d: %.2f -> %.2f 可写", d.id, before, after); }
        else         { ++bad; BridgeLog("ERR 自检 功能%d: %.2f 未变化", d.id, before); }
    }
    BridgeLog("自检完成：可写 %d 个，失败 %d 个", ok, bad);
}

static DWORD WINAPI Worker(LPVOID) {''')
    c = c.replace("            if (g_shm->cmd.wantCalib)      { g_shm->cmd.wantCalib = 0; AutoCalibrate(); }",
                  "            if (g_shm->cmd.wantCalib)      { g_shm->cmd.wantCalib = 0; AutoCalibrate(); }\n            if (g_shm->cmd.wantSelfTest)   { g_shm->cmd.wantSelfTest = 0; SelfTestFeatures(); }")
io.open(p2, 'w', encoding='utf-8').write(c)
print("self-test added")

# ---------- 3) shm + GUI 按钮 ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p3, encoding='utf-8').read()
if "wantSelfTest" not in s:
    s = s.replace("    volatile long wantScanVision;", "    volatile long wantScanVision;\n    volatile long wantSelfTest;")
    io.open(p3, 'w', encoding='utf-8').write(s)

p4 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p4, encoding='utf-8').read()
g = g.replace('''            if (ImGui::Button("自动校准偏移", ImVec2(130, 30))) {''',
'''            if (ImGui::Button("功能自检", ImVec2(130, 30))) {
                if (g_shm && g_shm->pid) { g_shm->cmd.wantSelfTest = 1; InterlockedIncrement(&g_shm->cmd.seq); Toast2(L"已请求功能自检"); }
                else Toast2(L"DLL 未连接");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("逐个功能试写 5% 后读回并还原\\n结果在顶栏提示 + SR_LOG.log");
            ImGui::SameLine();
            if (ImGui::Button("自动校准偏移", ImVec2(130, 30))) {''')
io.open(p4, 'w', encoding='utf-8').write(g)
print("self-test button added")

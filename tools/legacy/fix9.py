import io

# 1) EncBoolField 用指针写入
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.cpp"
d = io.open(p1, encoding='utf-8').read()
d = d.replace('''bool EncBoolField(DWORD a, bool v) {
    if (!Readable(a, 2)) return false;
    uint8_t key = RdB(a + 1);
    if (key == 0) key = 0xA5;                 // 未初始化时给个确定密钥
    RdB(a + 1) = key;
    RdB(a) = (uint8_t)((v ? 0x80 : 0x00) ^ key);
    return true;
}''',
'''bool EncBoolField(DWORD a, bool v) {
    if (!Readable(a, 2)) return false;
    uint8_t* p = (uint8_t*)a;
    uint8_t key = p[1];
    if (key == 0) { key = 0xA5; p[1] = key; }
    p[0] = (uint8_t)((v ? 0x80 : 0x00) ^ key);
    return true;
}''')
io.open(p1, 'w', encoding='utf-8').write(d)
print("EncBoolField fixed")

# 2) 前置声明 SelfTestFeatures
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
c = c.replace("static void AutoCalibrate();\n\nstatic DWORD WINAPI SettingsThread",
              "static void AutoCalibrate();\nstatic void SelfTestFeatures();\n\nstatic DWORD WINAPI SettingsThread")
io.open(p2, 'w', encoding='utf-8').write(c)
print("fwd decl added")

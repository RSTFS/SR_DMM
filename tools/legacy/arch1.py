import io, re

# ---------- 1) 功能表加 mode（0=写字段 1=位置驱动），去掉 id 特判 ----------
p = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p, encoding='utf-8').read()
s = s.replace("#define DMM_FEATURES(X) \\", "#define DMM_FEATURES(X) \\")
if "mode," not in s and "DMM_MODE" not in s:
    # 在每个功能行末尾追加 mode 参数
    s = s.replace('''    X(F_MOVE_FAST,     "人物", "移动速度", "%", "按当前速度的百分比加速（100% = 原速，建议 130~180%）", \\
      PC_OFF_MOVE, 0x08, 1, 100, 250, 150)''',
'''    X(F_MOVE_FAST,     "人物", "移动速度", "%", "位置驱动加速：按实际位移增量放大（不写速度配置字段）", \\
      PC_OFF_MOVE, 0x08, 1, 100, 250, 150, 1)''')
    s = s.replace('''    X(F_SUPER_JUMP,    "人物", "跳跃初速", "",  "起跳初速度，决定跳跃高度",                                \\
      PC_OFF_MOVE, 0x28, 0, "3",   "15",  "9")''',
'''    X(F_SUPER_JUMP,    "人物", "跳跃初速", "",  "起跳初速度，决定跳跃高度",                                \\
      PC_OFF_MOVE, 0x28, 0, 3, 15, 9, 0)''')
    # 统一补 mode=0 到剩余行
    s = re.sub(r'(PC_OFF_(?:MOVE|TALENT|VIEW),\s*0x[0-9A-Fa-f]+,\s*[01],\s*[^,\n]+,\s*[^,\n]+,\s*[^)\n]+)\)',
               r'\1, 0)', s)
    io.open(p, 'w', encoding='utf-8').write(s)
    print("macro updated:", s.count(", 0)") , s.count(", 1)"))

# ---------- 2) DLL: FeatureDesc 字段 + 去掉 id 特判 ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
c = c.replace('''        if (d.id == F_MOVE_FAST) {                 // 移速：位置驱动，不写任何配置字段''',
'''        if (d.mode == 1) {                         // 位置驱动的功能''')

# ---------- 3) 删除失效的运行时字段导出（v2 文档 P0-3） ----------
a = c.find("static void DoDumpFields() {")
if a > 0:
    b = c.find("}", c.find("fclose(fp);", a)) + 2
    c = c[:a] + c[b:]
c = c.replace("            if (g_shm->cmd.wantDumpFields) { g_shm->cmd.wantDumpFields = 0; DoDumpFields(); }\n", "")
c = c.replace("static void DoDumpFields();\n", "")

# ---------- 4) 诊断类代码统一闸门 ----------
c = c.replace("static void AutoWriteProbe() {", "#if DM_DIAG\nstatic void AutoWriteProbe() {")
c = c.replace("static void AutoSweepMatch() {", "#endif\n#if DM_DIAG\nstatic void AutoSweepMatch() {")
c = c.replace("static void FieldWatch() {", "#endif\n#if DM_DIAG\nstatic void FieldWatch() {")
c = c.replace("static void ProbeRuntimeObjects(DWORD pc) {", "#endif\n#if DM_DIAG\nstatic void ProbeRuntimeObjects(DWORD pc) {")
io.open(p2, 'w', encoding='utf-8').write(c)
print("mode-based dispatch + dead code removed")

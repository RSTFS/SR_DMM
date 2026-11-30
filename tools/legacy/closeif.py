import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
lines = io.open(p, encoding='utf-8').read().split('\n')
# 在第 1382 行（索引 1381）已有一个 #endif；检查 1356 起的块是否缺少结束
# 直接在第 1400 行前插入 #endif（若 1382 的 endif 属于别的块）
idx = None
for i in range(1356, 1420):
    if lines[i].strip() == '}' and lines[i+1].strip() == '' and 'static ' in lines[i+3]:
        idx = i + 2
        break
if idx:
    lines.insert(idx, '#endif')
    io.open(p, 'w', encoding='utf-8').write('\n'.join(lines))
    print("inserted #endif at line", idx + 1)
else:
    print("anchor not found")

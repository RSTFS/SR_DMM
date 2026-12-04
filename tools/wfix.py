import io
p = 'D:/RS_TFS/AA/SR_DMM/tools/check_wiring.py'
s = io.open(p, encoding='utf-8').read()
old_start = s.find("# 3) 所有 g_uiOn")
old_end = s.find("# 4) 开关 id")
new = ('# 3) 所有 g_uiOn[N] 的 id 必须在 256 内（跳过数组声明本身）\n'
       'for line in gui.splitlines():\n'
       '    if 'static bool' in line or 'g_uiOn[256]' in line:\n'
       '        continue\n'
       '    for m in re.finditer(r"g_uiOn\\[(\\d+)\\]", line):\n'
       '        if int(m.group(1)) >= 256:\n'
       '            fails.append("g_uiOn 索引越界: " + m.group(1))\n'
       '\n')
if old_start > 0 and old_end > old_start:
    s = s[:old_start] + new + s[old_end:]
io.open(p, 'w', encoding='utf-8').write(s)
print('patched')

import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
lines = io.open(p, encoding='utf-8').read().split('\n')
for i, l in enumerate(lines):
    if l.startswith('static DWORD WINAPI Worker(LPVOID) {'):
        lines.insert(i, '#endif   // DM_DIAG 段结束')
        lines.insert(i + 1, '')
        print("inserted before line", i + 1)
        break
io.open(p, 'w', encoding='utf-8').write('\n'.join(lines))

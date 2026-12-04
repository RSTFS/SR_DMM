import io
p = 'D:/RS_TFS/AA/SR_DMM/src/dll/dm_feature.cpp'
lines = io.open(p, encoding='utf-8').read().split('\n')
out = []
for i, l in enumerate(lines):
    s = l.strip()
    if i < 12 and (s == 'return k;' or s == '}' or s.startswith('if (s_e[') or s.startswith('for (int i = 0; i < 10')):
        continue
    out.append(l)
io.open(p, 'w', encoding='utf-8').write('\n'.join(out))
print('\n'.join(out[:6]))

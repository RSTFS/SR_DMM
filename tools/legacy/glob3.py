import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
lines = io.open(p, encoding='utf-8').read().split('\n')
seen = 0
out = []
for l in lines:
    if l.strip().startswith("static PFN_send     g_o_send = nullptr;"):
        seen += 1
        if seen > 1:
            continue
    out.append(l)
io.open(p, 'w', encoding='utf-8').write('\n'.join(out))
print("kept", 1, "of", seen)

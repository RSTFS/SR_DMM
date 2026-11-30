import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_ptr.cpp"
d = io.open(p, encoding='utf-8').read()
d = d.replace('''float SpeedResult() { DWORD m,v,b; if(!HasAll()||!Props(m,v,b)) return 0.0f; return Readable(m,0x40) ? DecF(m + 0x08) : 0.0f; }''',
'''float SpeedResult() {
    if (!g_inst) return 0.0f;
    DWORD m = Rd(g_inst + PC_MOVE);
    return Readable(m, 0x40) ? DecF(m + 0x08) : 0.0f;
}''')
io.open(p, 'w', encoding='utf-8').write(d)
print("SpeedResult fixed")

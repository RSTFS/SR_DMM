import io, re
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
c2 = re.sub(r'\n\s*if \(now - g_lastApply < \d+\) return;[^\n]*\n\s*g_lastApply = now;',
            '\n    g_lastApply = now;   // 无节流：每次进入都写', c)
io.open(p, 'w', encoding='utf-8').write(c2)
print("throttle left:", c2.count("g_lastApply <"))
print("deadband left:", c2.count("0.005f * v"))

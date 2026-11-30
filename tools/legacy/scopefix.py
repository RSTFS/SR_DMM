import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
c = c.replace('''        if (now - g_rbLastReport > 5000) {''',
'''        DWORD rbNow = GetTickCount();
        if (rbNow - g_rbLastReport > 5000) {''')
c = c.replace("            g_rbLastReport = now;", "            g_rbLastReport = rbNow;")
io.open(p, 'w', encoding='utf-8').write(c)
print("scope fixed")

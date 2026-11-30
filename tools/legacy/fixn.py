import io
p = "D:/RS_TFS/AA/SR_DMM/src/core/dm_diag.cpp"
d = io.open(p, encoding='utf-8').read()
d = d.replace('DLOGT("D003", "  mod[%02d] base=%p %s", i, (void*)mods[i], name);',
              'DLOGT("D003", "  mod[%02d] base=%p %s", i, (void*)mods[i], W2U8Log(wname));')
io.open(p, 'w', encoding='utf-8').write(d)
print("fixed; A calls:", d.count("GetModuleFileNameA"))

import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()
g = g.replace("LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &luid)", "LookupPrivilegeValueA(nullptr, SE_DEBUG_NAME, &luid)")
io.open(p, 'w', encoding='utf-8').write(g)
print("fixed")

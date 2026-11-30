import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()
g = g.replace('''        if (g_shmView) { UnmapViewOfFile(g_shmView); g_shmView = nullptr; }
        if (g_shmMap)  { CloseHandle(g_shmMap); g_shmMap = nullptr; }
        g_shm = nullptr;''',
'''        if (g_shm) { UnmapViewOfFile(g_shm); g_shm = nullptr; }
        if (g_map) { CloseHandle(g_map); g_map = nullptr; }''')
io.open(p, 'w', encoding='utf-8').write(g)
print("handles fixed")

import io

# ---------- 1) 共享头：布局指纹 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p1, encoding='utf-8').read()
if "layoutHash" not in s:
    s = s.replace("    uint32_t dllDetached;", "    uint32_t layoutHash;     // 结构布局指纹：GUI/DLL 不一致时立刻报错\n    uint32_t dllDetached;")
    s = s.rstrip()
    # 在结构体之后追加内联函数
    idx = s.rindex("#pragma pack(pop)")
    s = s[:idx] + '''#pragma pack(pop)

// 布局指纹：把结构尺寸、关键字段偏移、功能数量、版本号揉成一个数。
// GUI 首个写入，DLL 比对；不一致说明两边不是同一次编译，必须拒绝工作。
inline uint32_t DmmLayoutHash() {
    uint32_t h = (uint32_t)sizeof(DmmShared);
    h = h * 16777619u ^ (uint32_t)offsetof(DmmShared, cmd);
    h = h * 16777619u ^ (uint32_t)offsetof(DmmShared, logCount);
    h = h * 16777619u ^ (uint32_t)offsetof(DmmShared, layoutHash);
    h = h * 16777619u ^ (uint32_t)F_COUNT;
    h = h * 16777619u ^ (uint32_t)DMM_SHM_VER;
    return h;
}
''' + s[idx + len("#pragma pack(pop)"):]
    io.open(p1, 'w', encoding='utf-8').write(s)
    print("layout hash added to header")

# ---------- 2) DLL：比对 ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
if "DmmLayoutHash()" not in c:
    c = c.replace('''    if (g_shm->magic == DMM_SHM_MAGIC && g_shm->version != DMM_SHM_VER) {''',
'''    if (g_shm->magic == DMM_SHM_MAGIC) {
        uint32_t mine = DmmLayoutHash();
        if (g_shm->layoutHash == 0) {
            g_shm->layoutHash = mine;                 // GUI 还没写，先占位
        } else if (g_shm->layoutHash != mine) {
            diag::DLOGE("D009", "布局指纹不一致: DLL=%08X GUI=%08X（GUI/DLL 不是同一次编译）",
                        mine, g_shm->layoutHash);
            g_shm->stage = 9;
            return false;
        }
    }
    if (g_shm->magic == DMM_SHM_MAGIC && g_shm->version != DMM_SHM_VER) {''')
    io.open(p2, 'w', encoding='utf-8').write(c)
    print("dll: layout check")

# ---------- 3) GUI：写入/比对 + 提示 ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
if "DmmLayoutHash()" not in g:
    g = g.replace('''    g_shm = (DmmShared*)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(DmmShared));''',
'''    g_shm = (DmmShared*)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(DmmShared));
    if (g_shm) {
        uint32_t mine = DmmLayoutHash();
        if (g_shm->layoutHash == 0) g_shm->layoutHash = mine;
        else if (g_shm->layoutHash != mine)
            Log("布局指纹不一致（GUI=%08X 共享内存=%08X）：请重新注入新版 DLL", mine, g_shm->layoutHash);
    }''')
    io.open(p3, 'w', encoding='utf-8').write(g)
    print("gui: layout write/check")

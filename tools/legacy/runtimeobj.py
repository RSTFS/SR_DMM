import io

# 1) il2cpp: object_get_class
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.h"
h = io.open(p1, encoding='utf-8').read()
if "ObjectClass" not in h:
    h = h.replace("void* ObjectNew(void* klass);", "void* ObjectNew(void* klass);\nvoid* ObjectClass(void* obj);")
    io.open(p1, 'w', encoding='utf-8').write(h)

p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.cpp"
d = io.open(p2, encoding='utf-8').read()
d = d.replace("typedef void*       (*fn_object_new)(void* klass);",
              "typedef void*       (*fn_object_new)(void* klass);\ntypedef void*       (*fn_object_class)(void* obj);")
d = d.replace("static fn_object_new            p_new   = nullptr;",
              "static fn_object_new            p_new   = nullptr;\nstatic fn_object_class          p_oclass = nullptr;")
d = d.replace('''        { "il2cpp_object_new",                    (void**)&p_new     },''',
'''        { "il2cpp_object_new",                    (void**)&p_new     },
        { "il2cpp_object_get_class",              (void**)&p_oclass  },''')
d = d.replace("void* ObjectNew(void* klass) {", '''void* ObjectClass(void* obj) {
    if (!obj || !p_oclass) return nullptr;
    void* k = nullptr;
    __try { k = p_oclass(obj); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return k;
}

void* ObjectNew(void* klass) {''')
io.open(p2, 'w', encoding='utf-8').write(d)
print("object_get_class added")

# 2) dm_cheat: 运行时对象探针
p3 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p3, encoding='utf-8').read()
if "ProbeRuntimeObjects" not in c:
    c = c.replace("static DWORD WINAPI Worker(LPVOID) {", r'''
// ---------------------------------------------------------------------------
// 运行时移动对象探针：m_Body / m_SpeedForAnimator / m_PlayerForceMove
// 这三个是玩家身上的"运行时"对象，不是配置快照
// ---------------------------------------------------------------------------
static void ProbeRuntimeObjects(DWORD pc) {
    if (!pc) return;
    const char* names[3] = { "m_Body", "m_SpeedForAnimator", "m_PlayerForceMove" };
    for (int i = 0; i < 3; ++i) {
        DWORD off = meta::FieldOffset("PlayerController", names[i], nullptr);
        if (!off) { BridgeLog("OBJ %s: 未找到偏移", names[i]); continue; }
        DWORD val = 0; __try { val = *(DWORD*)(pc + off); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        float f = meta::ReadF(pc, off);
        BridgeLog("OBJ %s @0x%X 值=%08X (float %.3f)", names[i], off, val, f);

        if (!val || val < 0x10000) continue;
        void* k = il2::ObjectClass((void*)val);
        if (!k) continue;
        char path[MAX_PATH];
        _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\fields_%s.txt", OutDir(), names[i]);
        int n = il2::DumpFieldsFull(k, path);
        BridgeLog("OBJ %s 类=%s 字段 %d 个 -> fields_%s.txt", names[i], il2::ClassName(k), n, names[i]);
    }
}

static DWORD WINAPI Worker(LPVOID) {''')
    c = c.replace('''            if (move::Init(lp)) {''',
'''            ProbeRuntimeObjects(lp);
            if (move::Init(lp)) {''')
    io.open(p3, 'w', encoding='utf-8').write(c)
    print("runtime object probe added")

import io

# 1) dm_il2cpp: ObjectNew
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.h"
h = io.open(p1, encoding='utf-8').read()
if "ObjectNew" not in h:
    h = h.replace("void* Invoke(", "void* ObjectNew(void* klass);\nvoid* Invoke(")
    io.open(p1, 'w', encoding='utf-8').write(h)

p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.cpp"
d = io.open(p2, encoding='utf-8').read()
d = d.replace("typedef char*       (*fn_type_get_name)(const void* type);",
              "typedef char*       (*fn_type_get_name)(const void* type);\ntypedef void*       (*fn_object_new)(void* klass);")
d = d.replace("static fn_type_get_name         p_tname = nullptr;",
              "static fn_type_get_name         p_tname = nullptr;\nstatic fn_object_new            p_new   = nullptr;")
d = d.replace('''        { "il2cpp_type_get_name",                 (void**)&p_tname   },''',
'''        { "il2cpp_type_get_name",                 (void**)&p_tname   },
        { "il2cpp_object_new",                    (void**)&p_new     },''')
d = d.replace("void* Invoke(void* method", '''void* ObjectNew(void* klass) {
    if (!klass || !p_new) return nullptr;
    void* o = nullptr;
    __try { o = p_new(klass); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return o;
}

void* Invoke(void* method''')
io.open(p2, 'w', encoding='utf-8').write(d)
print("object_new added")

# 2) dm_cheat: wire move
p3 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p3, encoding='utf-8').read()
c = c.replace('#include "dm_meta.h"', '#include "dm_meta.h"\n#include "dm_move.h"')
c = c.replace('''        if (lp) { ptrmode::ForceInst(lp); BridgeLog("已锁定本地玩家 %08X", lp); }''',
'''        if (lp) {
            ptrmode::ForceInst(lp);
            BridgeLog("已锁定本地玩家 %08X", lp);
            if (move::Init(lp)) {
                float p[3];
                if (move::GetPos(p)) BridgeLog("位置读取 OK: %.2f %.2f %.2f", p[0], p[1], p[2]);
                else                BridgeLog("ERR 位置读取失败（Transform 路径不可用）");
            } else {
                BridgeLog("ERR 位置模块初始化失败");
            }
        }''')

# 功能写入：移速改走位置推进
c = c.replace('''        float v = ComputeValue(d, g_base[d.id], want, g_lastWritten[d.id]);''',
'''        if (d.id == F_MOVE_FAST) {                 // 移速：位置驱动，不写任何配置字段
            bool moved = move::Tick(want);
            static DWORD lastLog = 0;
            DWORD t = GetTickCount();
            if (t - lastLog > 3000) { lastLog = t; BridgeLog("MOVE 倍率=%d%% 推进=%s", (int)want, moved ? "是" : "否"); }
            continue;
        }
        float v = ComputeValue(d, g_base[d.id], want, g_lastWritten[d.id]);''')
io.open(p3, 'w', encoding='utf-8').write(c)
print("move wired")

# 3) build.bat
import subprocess
print(subprocess.run(["sed","-i","s|src\\\\dll\\\\dm_meta.cpp|src\\\\dll\\\\dm_meta.cpp src\\\\dll\\\\dm_move.cpp|","D:/RS_TFS/AA/SR_DMM/build.bat"],capture_output=True,text=True).returncode)

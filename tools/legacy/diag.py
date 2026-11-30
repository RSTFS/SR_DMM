import io

p1 = "D:/RS_TFS/AA/SR_DMM/src/core/dm_enc.h"
e = io.open(p1, encoding='utf-8').read()
if "DM_DIAG" not in e:
    e = e.replace("#define DM_WIPE_PE 1", "#define DM_WIPE_PE 1\n#define DM_DIAG 1        // 诊断/探针代码总开关（发布可置 0 剔除）")
    io.open(p1, 'w', encoding='utf-8').write(e)
    print("DM_DIAG defined")

p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p2, encoding='utf-8').read()
c = c.replace("            __try { FieldWatch(); } __except (EXCEPTION_EXECUTE_HANDLER) {}",
              "#if DM_DIAG\n            __try { FieldWatch(); } __except (EXCEPTION_EXECUTE_HANDLER) {}\n#endif")
c = c.replace("                __try { AutoSweepMatch(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog(\"SWEEP 异常\"); }",
              "#if DM_DIAG\n                __try { AutoSweepMatch(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog(\"SWEEP 异常\"); }\n#endif")
c = c.replace("                __try { AutoWriteProbe(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog(\"PROBE 异常\"); }",
              "#if DM_DIAG\n                __try { AutoWriteProbe(); } __except (EXCEPTION_EXECUTE_HANDLER) { BridgeLog(\"PROBE 异常\"); }\n#endif")
io.open(p2, 'w', encoding='utf-8').write(c)
print("call sites guarded")

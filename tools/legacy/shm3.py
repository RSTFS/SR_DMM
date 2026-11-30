import io
p = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p, encoding='utf-8').read()
# 从 DmmCmd 里去掉 dllDetached
s = s.replace("    volatile long dllDetached;  // DLL 确认已收手      // 1 = 主线程调度（默认开）\n", "")
# 放到 DmmShared 层（GUI 与 DLL 都能稳定访问）
s = s.replace("    uint32_t logCount;", "    uint32_t dllDetached;    // DLL 确认已收手（1 = 可以安全销毁共享内存）\n    uint32_t logCount;")
io.open(p, 'w', encoding='utf-8').write(s)
print("moved to shared level")

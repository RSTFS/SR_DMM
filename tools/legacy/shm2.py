import io
p = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p, encoding='utf-8').read()
print("has quit field:", "volatile long quit" in s, "| has dllDetached:", "dllDetached" in s)
if "dllDetached" not in s:
    s = s.replace("    volatile long mtHook;", "    volatile long mtHook;\n    volatile long quit;\n    volatile long dllDetached;")
    io.open(p, 'w', encoding='utf-8').write(s)
    print("added")

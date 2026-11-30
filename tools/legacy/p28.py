import io

# ---------- P2-8: 移除死字段 status ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()
import re
c = re.sub(r'[ \t]*if \(g_shm\) _snprintf_s\(g_shm->status,[^;]*;\n', '', c)
c = re.sub(r'[ \t]*_snprintf_s\(g_shm->status,[^;]*;\n', '', c)
io.open(p1, 'w', encoding='utf-8').write(c)
print("status writes removed:", c.count("g_shm->status"))

p2 = "D:/RS_TFS/AA/SR_DMM/src/shared/dm_shared.h"
s = io.open(p2, encoding='utf-8').read()
s = s.replace("    char     status[160];\n", "")
io.open(p2, 'w', encoding='utf-8').write(s)
print("status field removed")

# ---------- 删除设置里的"全部还原并禁用" ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
a = g.find('            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "安全");')
if a > 0:
    b = g.find('            ImGui::Spacing(); ImGui::Spacing();\n            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "调试导出");', a)
    g = g[:a] + g[b:] if b > 0 else g
    io.open(p3, 'w', encoding='utf-8').write(g)
    print("restore button block removed")
else:
    print("anchor not found")

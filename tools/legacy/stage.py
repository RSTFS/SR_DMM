import io

# ---------- 1) 阶段真正递进：2 模块 / 3 密钥 / 4 玩家类 / 5 就绪 ----------
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p1, encoding='utf-8').read()

# Worker 里补 stage 2/3/4
c = c.replace('''    diag::Phase("ptr:module");''',
'''    SetStage(2, "解析模块（GameAssembly 已就位）");
    diag::Phase("ptr:module");''')
c = c.replace('''    diag::Phase("ptr:keys");''',
'''    SetStage(3, "解析密钥环");
    diag::Phase("ptr:keys");''')
c = c.replace('''    diag::Phase("ptr:class");
    for (int i = 0; i < 300 && !ptrmode::FindPcSlot(); ++i) Sleep(200);''',
'''    SetStage(4, "解析玩家类");
    diag::Phase("ptr:class");
    for (int i = 0; i < 300 && !ptrmode::FindPcSlot(); ++i) Sleep(200);''')

# 密钥成功后也推进一格（避免长时间停在 3）
c = c.replace('''        if (!ptrmode::InitKeys()) { SetStage(3, "密钥环始终失败，后台重试（功能暂不可用，热键仍可用）"); }''',
'''        if (!ptrmode::InitKeys()) { SetStage(3, "密钥环始终失败，后续功能不可用"); }
        else SetStage(4, "密钥环就绪，正在解析玩家类");''')

# ---------- 2) 隐蔽性：擦 PE 头（默认开） ----------
p2 = "D:/RS_TFS/AA/SR_DMM/src/core/dm_enc.h"
e = io.open(p2, encoding='utf-8').read()
e = e.replace("#define DM_WIPE_PE 0", "#define DM_WIPE_PE 1")
e = e.replace("#define DM_HIDE_NAME 0", "#define DM_HIDE_NAME 0   // 伪装模块名有副作用，保持关闭；改用擦 PE 头")
io.open(p2, 'w', encoding='utf-8').write(e)
print("stage progress + wipe PE on")

# ---------- 3) 设置页显示当前隐蔽措施（只读说明） ----------
p3 = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p3, encoding='utf-8').read()
if "隐蔽性" not in g:
    g = g.replace('''            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "调试");''',
'''            ImGui::Spacing(); ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "隐蔽性");
            ImGui::Separator();
            ImGui::TextDisabled("已启用：线程隐藏 / PE 头擦除 / 日志不落游戏目录 / 不写代码段");
            ImGui::TextDisabled("默认关闭：网络 IAT 钩子 / 模块名伪装（副作用大于收益）");
            ImGui::TextDisabled("写入策略：120ms 节流 + 2%% 去抖 + 值域夹取 + 单次 32 位原子写");

            ImGui::Spacing(); ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.345f, 0.651f, 1.0f, 1.0f), "调试");''')
    io.open(p3, 'w', encoding='utf-8').write(g)
    print("stealth info panel added")

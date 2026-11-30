import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()

# 在"注入"状态之后补回 密钥 与 玩家 两个指示
g = g.replace('''        ImGui::TextColored(g_injPid ? ImVec4(0.35f, 0.8f, 0.5f, 1) : ImVec4(0.6f, 0.6f, 0.6f, 1),
                           g_injPid ? "● 已连接" : "○ 未连接");''',
'''        ImGui::TextColored(g_injPid ? ImVec4(0.35f, 0.8f, 0.5f, 1) : ImVec4(0.6f, 0.6f, 0.6f, 1),
                           g_injPid ? "● 已连接" : "○ 未连接");

        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.45f, 0.48f, 0.53f, 1.0f), "|");
        ImGui::SameLine();
        bool keysOk = g_shm && g_shm->keysOk;
        ImGui::TextColored(keysOk ? ImVec4(0.35f, 0.8f, 0.5f, 1) : ImVec4(0.9f, 0.4f, 0.4f, 1),
                           keysOk ? "● 密钥就绪" : "○ 密钥未就绪");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("KeyFactory 的 Int32[] 密钥表是否解析成功\\n未就绪时所有数值读写都不会生效");

        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.45f, 0.48f, 0.53f, 1.0f), "|");
        ImGui::SameLine();
        bool ready = g_shm && g_shm->ready;
        ImGui::TextColored(ready ? ImVec4(0.35f, 0.8f, 0.5f, 1) : ImVec4(0.7f, 0.7f, 0.7f, 1),
                           ready ? "● 玩家对象" : "○ 等待玩家");''')
io.open(p, 'w', encoding='utf-8').write(g)
print("pills restored")

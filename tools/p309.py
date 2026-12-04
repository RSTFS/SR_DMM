import io
root = 'D:/RS_TFS/AA/SR_DMM'
p = root + '/src/dll/dm_feature.cpp'
f = io.open(p, encoding='utf-8').read()

hook = (
'// ---- 完美开锁：hook UsableObject.NotifyQTEResult，结果强制为 Perfect(1) ----\n'
'static void* g_trampQTE = nullptr;\n'
'static volatile long g_qteOn = 0;\n'
'\n'
'extern "C" __declspec(naked) void HookNotifyQTEResult() {\n'
'    __asm {\n'
'        mov dword ptr [esp + 8], 1     // result = eQTEResult.Perfect\n'
'        jmp dword ptr [g_trampQTE]\n'
'    }\n'
'}\n'
'\n'
'static void EnsureQteHook(bool on) {\n'
'    static bool inited = false;\n'
'    if (on && !inited) {\n'
'        void* tramp = nullptr;\n'
'        if (patch::InstallDetour(0x016B87E0u, (void*)&HookNotifyQTEResult, 0, &tramp)) {\n'
'            g_trampQTE = tramp;\n'
'            inited = true;\n'
'            diag::DLOGI("D048a", "\u5b8c\u7f8e\u5f00\u9501 hook \u5df2\u5b89\u88c5 tramp=%08X", (unsigned)tramp);\n'
'        } else {\n'
'            diag::DLOGE("D048a", "\u5b8c\u7f8e\u5f00\u9501 hook \u5b89\u88c5\u5931\u8d25");\n'
'        }\n'
'    }\n'
'    g_qteOn = on ? 1 : 0;\n'
'}\n'
'\n'
)
if 'HookNotifyQTEResult' not in f:
    f = f.replace('void ApplyUiToggles(const DmmCmd& cmd) {', hook + 'void ApplyUiToggles(const DmmCmd& cmd) {', 1)
    f = f.replace('    // 交互速度：改用 UsableObject.m_TimeComsuption',
                  '    __try { EnsureQteHook(cmd.on[101] != 0); } __except (EXCEPTION_EXECUTE_HANDLER) {}\n'
                  '    // 交互速度：改用 UsableObject.m_TimeComsuption', 1)

# 交互速度：同时写 m_FirstTimeComsuption(0x24)
f = f.replace('        if (on) { if (cur > lim) { ptrmode::WriteFieldAuto(o + 0x1C, lim); ++hit; } }',
              '        if (on) {\n'
              '            if (cur > lim) { ptrmode::WriteFieldAuto(o + 0x1C, lim); ++hit; }\n'
              '            float first = ptrmode::DecField(o + 0x24);\n'
              '            if (first > lim) ptrmode::WriteFieldAuto(o + 0x24, lim);\n'
              '        }')
io.open(p, 'w', encoding='utf-8').write(f)
print('qte hook:', 'HookNotifyQTEResult' in f)

# GUI：开关区加「完美开锁」
p2 = root + '/src/gui/SR_DMM.cpp'
g = io.open(p2, encoding='utf-8').read()
if 'g_uiOn[101]' not in g:
    anchor = '                if (ImGui::Checkbox("\u5730\u56fe\u900f\u89c6\uff08\u5c0f\u5730\u56fe\u663e\u793a\u654c\u4eba\uff09", &xray)) { g_uiOn[100] = xray; SaveConfig(); }'
    add = anchor + '\n' + (
        '                ImGui::SameLine(0, 24);\n'
        '                bool qte = g_uiOn[101];\n'
        '                if (ImGui::Checkbox("\u5b8c\u7f8e\u5f00\u9501", &qte)) { g_uiOn[101] = qte; SaveConfig(); }\n'
        '                if (ImGui::IsItemHovered()) ImGui::SetTooltip("\u8f6c\u76d8\u7ed3\u679c\u5f3a\u5236\u4e3a\u5b8c\u7f8e\uff08eQTEResult.Perfect\uff09");\n'
    )
    g = g.replace(anchor, add, 1)
    io.open(p2, 'w', encoding='utf-8').write(g)
print('gui toggle:', 'g_uiOn[101]' in g)

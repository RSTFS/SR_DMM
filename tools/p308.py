import io
root = 'D:/RS_TFS/AA/SR_DMM'

# 1) 改名
p = root + '/src/shared/dm_shared.h'
s = io.open(p, encoding='utf-8').read()
s = s.replace('X(F_DOOR_SPEED, "交互", "开门速度", "%", "TalentProperties.doorSpeedUp 开门/开箱速度"',
              'X(F_DOOR_SPEED, "交互", "交互速度", "%", "按游戏允许的最短时间执行（TimeComsuption = MinUsingTimeLimit）"')
io.open(p, 'w', encoding='utf-8').write(s)
print('renamed:', '交互速度' in s)

# 2) 关掉 AddUsingTime hook（进度条与实际不符，会触发数据异常）
p2 = root + '/src/dll/dm_feature.cpp'
f = io.open(p2, encoding='utf-8').read()
old = ('    // 交互速度：MinHook 缩放 AddUsingTime 的时间增量（1.25 倍，保守）\n'
       '    {\n'
       '        bool useOn = cmd.on[F_DOOR_SPEED] != 0;\n'
       '        __try { EnsureUsingHook(useOn); } __except (EXCEPTION_EXECUTE_HANDLER) {}\n'
       '        g_usingScale = useOn ? 125 : 100;\n'
       '    }\n')
new = ('    // 交互速度：改用 UsableObject.m_TimeComsuption = m_MinUsingTimeLimit（两端一致的配置值）\n'
       '    // 不再 hook AddUsingTime：缩放时间增量会让本地进度条与服务端结算不一致 → 数据异常\n'
       '    { bool useOn = cmd.on[F_DOOR_SPEED] != 0;\n'
       '      __try { ApplyUseMinTime(useOn); } __except (EXCEPTION_EXECUTE_HANDLER) {} }\n')
if old in f:
    f = f.replace(old, new, 1)
io.open(p2, 'w', encoding='utf-8').write(f)
print('hook disabled:', '不再 hook AddUsingTime' in f)

# 3) 小地图路线 A 增强：顺便调 ctrl.ShowMiniMapItemByConfig
p3 = p2
f = io.open(p3, encoding='utf-8').read()
old2 = ('        if (on) {\n'
        '            ptrmode::WriteU8(o + 0x28, 0);    // m_IsHideMiniMapIcon = false\n'
        '            ptrmode::WriteU32(o + 0x24, 0);    // m_MiniMapLayerType = Default\n'
        '        }')
new2 = ('        if (on) {\n'
        '            ptrmode::WriteU8(o + 0x28, 0);     // m_IsHideMiniMapIcon = false\n'
        '            ptrmode::WriteU32(o + 0x24, 0);    // m_MiniMapLayerType = Default\n'
        '            ptrmode::WriteU8(o + 0x29, 0);     // m_Mask = false\n'
        '            // 顺着 m_MiniMapViewCtrl(0x38) 调 ShowMiniMapItemByConfig，让游戏自己建图标\n'
        '            DWORD pc0 = ptrmode::ReadPtr(o + 0x2C);\n'
        '            DWORD ctrl = ptrmode::ReadPtr(o + 0x38);\n'
        '            if (pc0 && ctrl) {\n'
        '                DWORD tr = ptrmode::ReadPtr(pc0 + 0xC8);\n'
        '                if (tr) {\n'
        '                    int actorId = (int)pc0;\n'
        '                    void* params[2] = { &actorId, (void*)tr };\n'
        '                    il2::InvokeByName("UIInGameMiniMapItemBaseCtr", "ShowMiniMapItemByConfig", 2, params, (void*)ctrl);\n'
        '                }\n'
        '            }\n'
        '        }')
if old2 in f:
    f = f.replace(old2, new2, 1)
io.open(p3, 'w', encoding='utf-8').write(f)
print('routeA+:', 'ShowMiniMapItemByConfig", 2' in f)

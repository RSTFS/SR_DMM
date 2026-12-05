# 死路台账（DEAD ENDS）

> 目的：把"已证伪"的方向记录下来，避免反复试错。

## 1. 改 GameAssembly 代码段字节 —— 已证伪

| 项 | 内容 |
|---|---|
| 结论 | 用户态不可能 |
| 证据 | D048d type=0x40000 MEM_MAPPED / orig=0x20 EXECUTE_READ；VirtualProtect=87；NtProtectVirtualMemory=0xC0000045；D052a 早期补丁 0/3 |
| 判定 | section 级 SEC_NO_CHANGE，与权限、时机、hook 库无关 |
| 剩余 | 内核驱动（不做） |

## 2. MinHook / SafetyHook 打 il2cpp 段 —— 已证伪

二者底层都要改页。库本身保留，用于 d3d11 / dxgi / UnityPlayer 等普通模块。

## 3. 待验证

| 方向 | 待验条件 | 失败则转 |
|---|---|---|
| MethodInfo 指针替换 | D053a 可写 | §4 |
| 对象级 vtable | 需改 klass->vtable（obj[0] 是类指针） | §4-B1 |
| 小地图直呼 | D045k 成功>0 | §4-B3/B5 |
| 数据路径 triggerRate | D048e >0 | §4-B4 |

## 4. 指针层也失败时的备选

- B1 找 Il2CppClass->vtable 偏移：扫描 klass 前 0x200 字节，找连续指向 GameAssembly 的指针块
- B2 改 delegate：delegate+0x0C 是 method_ptr
- B3 调游戏方法而不 hook：InvokeByName（ShowMiniMapItemByConfig 等）
- B4 数据等价物：triggerRate / m_PerfectAddProgress / m_TimeComsuption
- B5 改可见性开关字段：m_Mask / m_MiniMapLayerType

## 5. 本地改了服务端不认 —— 该类功能本质不可做

判定：客户端表现变化但结算不变，且日志显示写入成功。
处置：标为仅本地表现，或移除入口。

## 6. 止损纪律

1. 同一功能连续 3 轮都有新证据仍无线索 → 停止，写台账
2. 同一方向连续 2 次被同一错误码否定 → 停止换方向
3. 想说"再试一次就通"时先问：这次的新证据是什么

## 7. 不受影响（已实测有效）

移动速度 / 跳跃初速 / 跳跃间隔 / 加速倍率 / 倒地速度 / 商店冷却 / 减速抗性（技能类）
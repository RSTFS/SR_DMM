# 功能验证清单（2026-12-04 23:35）

## 一、数据类（字段写入）

| 功能 | 目标 | 状态 |
|---|---|---|
| 移动速度 | Movement.speed 0x9C+0x08 | ✅ 有效 |
| 跳跃初速 | Movement.jumpVelocity +0x28 | ✅ 有效 |
| 跳跃间隔 | Movement.jumpInterval +0x38 | ✅ 有效 |
| 加速倍率 | Movement.speedUpFactor +0x10 | ✅ 有效 |
| 倒地速度 | Movement.dyingMove +0x40 | ✅ 有效 |
| 减速抗性 | Movement.speedDownFactor +0x18 | ⚠️ 仅技能减速 |
| 商店冷却 | Battle.ingameStoreColdDownSpeedUp +0x30 | ✅ 有效（钳制到 1..100） |
| 复活速度 | Battle.rebornSpeed +0x2C | ⚠️ 子对象重建会断 |
| 武器射速 | 自动探测 LevelProperties.m_AttackInterval | 🔍 D037 |

## 二、指针层 hook（新增，不碰代码段）

| 功能 | 方法 | 日志 |
|---|---|---|
| 完美出锁 | UsableObject.NotifyQTEResult | D053b/D053c/D053d |
| 交互加速 | UsableObject.AddUsingTime（缩放 timeFIntRaw） | D046b |
| 购物无消耗 | PlayerController.SubCoin（直接返回 0） | D049c |
| 小地图可见 | UIInGameMiniMapItemBaseCtr.IsCanShowInMiniMap（返回 true） | D045m |
| 命中计数 | 每 5 秒汇总 | D055 |

## 三、数据/调用类开关

| 开关 | 实现 | 状态 |
|---|---|---|
| 地图透视 | 静态表清标志 + 直呼 ShowMiniMapItemByConfig | 🔍 D045k |
| 屏蔽出锁 | QTEProperties.triggerRate = 0 | 🔍 D048e |
| 交互最短时间 | m_TimeComsuption = MinUsingTimeLimit | 🔍 D046a |
| 购物无消耗（数据） | 按钮标价 0 + m_CoinNum 拉高 | 🔍 D049a/b |

## 四、已移除（假功能）

| 项 | 原因 |
|---|---|
| 硬件断点 | 机制可用但靶点错误，已被指针层取代 |
| 抢先补丁 | D052a 0/3 已证伪 |
| 改代码段（MinHook/SafetyHook 打 il2cpp） | SEC_NO_CHANGE 锁死 |
| 遗留 13 个无 UI 绑定的老开关（120/121/125/132/135/142/143/152/111/112/113 冲突） | id 冲突且无入口 |

## 五、日志速查

```
D000 构建/hook 后端/C++ 标准      D001 渲染器（未启用）
D037 武器射速探测                D045k 小地图直呼统计
D046a 交互时长                   D046b AddUsingTime 命中
D048e 屏蔽出锁命中               D049a/b 购物数据路径
D049c SubCoin 命中               D053a MethodInfo 页属性
D053b 指针替换偏移               D053c 替换结果/守护
D053d QTE 栈快照                 D054a 模块可写性
D055 hook 命中汇总               D073 值域钳制/拒绝
```
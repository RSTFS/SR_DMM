# 功能验证清单（14 项）

> 生成时间：2026-12-04。依据：dump.cs + 运行日志（D060 / D060c / D232 / D231）。
> 判定标准：**写入成功**（D060 成功数增长）+ **体感生效**（对局内可见可测）。

## A 类：数值属性（改 PlayerController 的 Properties，已验证写入成功）

| # | 功能 | 目标字段 | 验证方法 | 已知状态 |
|---|---|---|---|---|
| 0 | 移动速度 | Movement.speed 0x9C+0x08 | 走两步看位移；开 D231 速度探针应见位移/s 上升 | ✅ 有效 |
| 1 | 跳跃初速 | Movement.jumpVelocity +0x28 | 起跳高度明显变高 | ✅ 有效 |
| 2 | 跳跃间隔 | Movement.jumpInterval +0x38 | 连跳更频繁 | ✅ 有效 |
| 3 | 加速倍率 | Movement.speedUpFactor +0x10 | 冲刺/加速状态更快 | ✅ 有效（仅加速时） |
| 5 | 跳跃随机 | Movement.jumpVariance +0x30 | 连续跳跃高度不一致程度 | ⚪ 手感参数，收益低 |
| 6 | 倒地速度 | Movement.dyingMove +0x40 | 倒地爬行速度 | ✅ 有效 |
| 12 | 减速抗性 | Movement.speedDownFactor +0x18 | **仅被减速时生效**，需踩夹/被技能减速观察 | ✅ 条件生效 |
| 13 | 速度平滑 | VelocityCaculator.m_Interval | 转向跟随更紧/更飘 | ⚪ 手感参数 |

## B 类：明文 float（易被重建打断）

| # | 功能 | 目标字段 | 验证方法 | 已知状态 |
|---|---|---|---|---|
| 7 | 复活速度 | Battle.rebornSpeed 0xA4+0x2C | 死后复活读条速度 | ⚠️ 部分（子对象重建时会失败） |
| 8 | 商店冷却 | Battle.ingameStoreColdDownSpeedUp 0xA4+0x30 | 商店购买冷却 | ✅ 有效（下限 1，不能设 0） |

## C 类：交互（已验证：只影响本地进度条）

| # | 功能 | 机制 | 结论 |
|---|---|---|---|
| 4 | 交互速度 | hook `UsableObject.AddUsingTime`（MinHook），缩放 timeFIntRaw | 服务端有 `addUsingTimeThreshold` 对账 → **仅本地/有限**；倍率已按阈值推导（默认 ×2） |

## D 类：视野（改动配置字段，不被渲染层读取）

| # | 功能 | 目标字段 | 已知状态 |
|---|---|---|---|
| 9 | 相机高度 | View.cameraHeight 0xA0+0x08 | ❌ 无效（相机不读该字段） |
| 10 | 视野距离 | 已改为直接 set_fieldOfView | ⚠️ 待验证（D045e 是否报找不到 Camera） |
| 11 | 隐蔽视野 | View.hidingPlayerViewDistance 0xA0+0x18 | ❌ 无效（可见性判定不在字段） |

## 小地图透视（开关项，非滑块）

三条路线，靠日志判定走到哪一步：

| 日志 | 含义 | 下一步 |
|---|---|---|
| `D045j 3/3` | IsCanShowInMiniMap 补丁成功 | 看图标是否出现 |
| `D045c N` | 图标控件被激活的个数 | N>0 才有意义 |
| `D045f N` | FogViewObject 静态表命中 | 最理想 |
| `D045g / D045i` | 类/字段/表读取失败 | 需改读法 |

## 判读速查

```
D060   功能名(id) 写入 成功X 失败Y      → 写入通道是否通
D060c  功能名(id) 被改回 Z%            → 游戏是否覆盖（>50% 视为无效）
D231   速度探针 speed=V 位移=D/s        → 移动速度是否真的生效
D232   字段探针 raw/idx/dec             → 字段是否错位
D047a  交互 hook 已安装                 → MinHook 是否成功
D045*  小地图各路线命中情况
```

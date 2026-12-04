# 实用功能实现进度

## 已真正生效（写字段）

| 开关 | id | 字段 | 说明 |
|---|---|---|---|
| 滑轮视野 | 103 | ViewProperties.fogViewDistance 0x10 | 绝对 60 |
| 道具无冷却 | 111 | BattleProperties.ingameStoreColdDownSpeedUp 0x30 | 绝对 10 |
| 移动加速 | 130 | MovementProperties.speedUpFactor 0x10 | 基准×2 |
| 超级跳跃 | 131 | MovementProperties.jumpVelocity 0x28 | 绝对 12 |
| 锁血 | 135 | BattleProperties.life 0x10 ← maxLife 0x18 | 每帧同步 |
| 开物加速 | 140 | TalentProperties.doorSpeedUp 0x08 | 绝对 6 |

关闭时写回进入前的基准值；换局自动清基准。

## 仍未实现（界面有开关，DLL 暂不处理）

视野 3 项（地图透视/模型透视/高亮地图）、道具 4 项、武器 7 项、人物 4 项、交互 3 项、其他 3 项、控制台 16 项。

## 后续要点

- 地图/模型透视：需找渲染层（Renderer/Shader）或遮挡剔除字段；
- 无限子弹/无后坐力：Weapon 类字段；
- 完美开锁/屏蔽出锁：开锁结算逻辑，属于调方法或判定点；
- 控制台动作：走 actionId 通道调方法。
## 第 3 轮新增（已生效）

| 开关 | id | 字段 | 方式 |
|---|---|---|---|
| 快速转向 | 133 | MovementProperties.rotationFactor 0x20 | 基准x3 |
| 道具范围增大 | 114 | BattleProperties.radius 0x20 | 基准x2 |

合计已生效：8 / 30。

## 武器类调研结论（尚未实现）

- WeaponConfig / WeaponAttackInfo / WeaponAttack(V2) 是配置与 AI 行为，不是玩家手上的武器实例。
- PlayerController 没有 *Weapon* 字段，运行时武器实例还没找到。
- 下一步：查 PhotonView RPC（开火走网络同步）、查 PC 后续子对象槽、按类名扫描运行时对象。
## 第 4 轮

### 多字段联动（提升效果）
- 超级跳跃：跳速 0x28 = 12，同时 jumpInterval 0x38 = 0.15（原本只有跳速）
- 移动加速：speedUpFactor 0x10 ×2，同时 speedDownFactor 0x18 = 1

### 控制台已可用（字段类）
| 动作 | id | 行为 |
|---|---|---|
| 复活 | 1001 | life ← maxLife |
| 加血 | 1002 | life ← maxLife |
| 扣血 | 1003 | life = 10 |
| 锁血 | 1004 | 打开 135 开关（life 每帧跟 maxLife） |

### 武器调研补充
- `PropInfo` / `PropInfoObjectSegment` 是道具**配置**，不含冷却。
- `InGameStore.m_CooldownTime` 0x3C 是商店冷却，需要运行时实例（组件挂在管理器上，未定位）。
- 武器逻辑里 `fKHXAPUfsVPosVzsSPKDFUjaMItqaStqN.m_InfiniteMagazine` 0x9 是**模式配置**，不是弹匣。
- 弹匣变化走 `LMNEvent_RPCSetMagazine`（网络事件），说明弹药是服务端同步的，客户端写字段意义有限。
## 第 5 轮

### 新增基础设施：FindObjectOfType
`il2::FindObjectOfType(className)` —— 向引擎要某个 MonoBehaviour 的实例（主线程调用）。
解决“组件没有静态字段、无法从 PlayerController 到达”的问题。

### 道具无冷却（111）已接通（待实测）
```
FindObjectOfType("InGameStore") → 读 m_CooldownTime @0x3C
开启：写 0    关闭：写回原值
```
日志：D034 InGameStore=xxxxxxxx cooldown=x.xx / D033 找不到类。

### 调研结论
- MiniMapPreview / SpecialPreviewBase 是 UI 预览组件（含 RectTransform、Image），不含“地图可见范围”，地图透视需要动 UI/Shader。
- 模型透视需要动渲染（Renderer 材质或遮挡剔除），同属渲染层。
## 第 6 轮

### 控制台「加金币」已接通（调方法）
dump: `PlayerController.AddCoin(int reason, float random01, int overrideCoin, float ratio, Transform star)`
实现：il2cpp 反射找到方法 → 传参 (reason=0, rnd=0.5, overrideCoin=1000, ratio=1, star=null) → Invoke(实例)
日志：`D080 AddCoin type=N err=none`；失败会 BridgeLog `ERR 未找到 AddCoin`。

### 调研结论
- 道具购买/使用：`InGameStore` 只有冷却字段，购买入口是 UI 层 `SetCoinCost`/`Buy`；`SetCoinCost` 在 `InGameInteractionButton`（UI 组件）。
- 死亡购物需要“死亡状态下的可购买标记”，dump 里 `PlayerStatus.canBuy @0x28` 属于抽奖/活动类，不是本局商店，未采用。
- 武器链路仍受服务端 RPC 同步限制（`LMNEvent_RPCSetMagazine`）。
## 第 7 轮

### 控制台「做动作」已接通（本地播放，不惊动服务端）
dump: `IngameEmotionController.LocalDoAnimation(int id)`
实现：`PlayerController.get_IngameEmotionController()` → 控制器实例 → `LocalDoAnimation(param)`
日志：`D080 Emote id=N err=none`

### 调研
- 传送：`PlayerController.get_Teleporter()` 返回 `TeleporterProperties` 组件，具体传送方法尚未确认。
- 飞天/瞬移：需要 Transform 位置写入（Vector3 结构体传参），留待后续。
## 第 8 轮

### 控制台「传送 / 飞天」已接通（Transform.Translate）
- 取 Transform：PC+0xC8 缓存（校验类名含 Transform）→ 退路 `PhotonView.get_transform()`
- 调用 `Transform.Translate(Vector3)`：本地坐标系
  - 飞天：+Y 3m
  - 传送：+Z 10m
日志：`D080 Translate mode=N err=none`

### 热键类开关（150 / 151）已实现
- 150 R键瞬移：开关开启后，按下 R → 前移 10m（边沿触发）
- 151 F1加金币：开关开启后，按下 F1 → AddCoin(1000)
实现位置：主线程 Tick 内 `GetAsyncKeyState` 边沿检测。
## 第 9 轮

### 控制台「断线」已接通
dump: `GameNetwork.Disconnect()`（静态方法）
实现：FindClass("GameNetwork") → FindMethod("Disconnect", 0) → Invoke(static)
日志：`D080 Disconnect err=none`

⚠️ 高危：会立即断开当前对局连接，仅建议在自己房间测试。

### 调研
- `DmmNetPeer.Disconnect()` / `GameNetwork.PeerDisconnect()` 也可用，但 `GameNetwork.Disconnect()` 最直接。
- 禁闭倒计时：`guardPrisonTime_Rds @0x64`、`guardPrisonTime @0x144` 分属不同配置类，需要先定位本局配置实例。
- 定人/解定：需要遍历其他玩家 PlayerController，属于“多目标”操作，留待后续。
## 第 10 轮

### 玩家列表能力（基础设施）
`PlayerController` 有静态 `List<PlayerController>` 字段（dump 里 3 个）。
实现 `GetOtherPlayers()`：遍历类字段 → 找类型名含 List 的静态字段 → `il2cpp_field_static_get_value` → 解析 List(items@0x8/size@0xC) 与 Array(data@0x10)。

### 控制台「定人 / 解定」已接通
- 定人：把其他玩家 `MovementProperties.speed` 置 0，记录原值
- 解定：写回原值
日志：`D080 Freeze=1 players=N`

⚠️ 局限：这是**本地表现**层面的冻结；目标实际位置由服务端同步，可能被拉扯/回弹。真正的定人需要拦截网络同步。
## 第 11 轮

### 服务端专属动作已在界面禁用（避免误导）
`踢出对局(1013)` / `封号(1014)` / `加禁闭倒计时(1005)`：按钮置灰，悬停提示「服务端功能：客户端无法实现」。
依据：dump 里 `guardPrisonTime` 只存在于 `RequestMatchSummary`/`HttpRequestMatchSummary`（网络请求结构），不是可写字段。

### 祭天 / 逃出生天：本地结算尝试
dump 里存在多个 `GameOver(int winGroup)` 实例方法（混淆类名）。实现：
`FindObjectOfType(混淆类名)` → `GameOver(winGroup)`，祭天传 1、逃出生天传 0。
失败日志：`ERR 未找到本地结算入口`；服务端仍会校验，可能被判无效。
## 第 12 轮

### 新增基础设施：FindObjectsOfType
`il2::FindObjectsOfType(className)` → 返回实例数组（Array: +0xC 长度, +0x10 元素）。

### 道具「购物无消耗」已接通
dump: `InGameInteractionButton.SetCoinCost(int coin)`（UI 组件）
实现：`FindObjectsOfType("InGameInteractionButton")` → 逐个 `SetCoinCost(0)`
日志：`D035 购物无消耗：已处理 N 个商店按钮`；界面提示 `OK 已将 N 个商店标价置 0`
局限：只改本地显示价格，购买结算仍由服务端校验；若无效需改为拦截购买请求。

### 调研
- 任务系统：`InGameTaskEventUI.AddTaskShow(taskID,type,nowCondition)` 只是 UI 展示，不是完成入口；未找到可用的“完成任务”方法。
- 开锁/保险箱：`get_Locked` / `HighlightVaultObject` 均为状态查询，未找到设置开锁结果的入口。
## 第 13 轮

### 人物「死亡复活」(136) 已接通
逻辑：每帧读 `BattleProperties.life`，若 <= 0.5 且 maxLife > 0 → 写回 maxLife（2 秒限频提示）。
日志：`BridgeLog OK 已回满生命`
局限：本地表现；服务端若已判定死亡，仍可能保持死亡状态。

### 界面「未实现」标注
`dm_ui.h: IsImplementedToggle(id)` 列出已接入的 12 个开关；其余复选框右侧显示灰色「未实现」，
避免出现“开了却没效果、以为是 bug”的误解。

已接入：103 滑轮视野 / 110 购物无消耗 / 111 道具无冷却 / 114 道具范围 / 130 移动加速 / 131 超级跳跃 /
133 快速转向 / 135 锁血 / 136 死亡复活 / 140 开物加速 / 150 R键瞬移 / 151 F1加金币。
## 第 14 轮

### 界面三色状态（如实反映能力）
`dm_ui.h: ImplementedLevel(id)`
- `0` 未实现 → 灰字「未实现」
- `1` 已接入待验证 → 黄字「待验证」
- `2` 已验证有效 → 无标记（实测确认后再升）

当前 12 项均为 1（已接入待验证），因为还没有实机确认。

### 写入回读校验（D060w）
每次写字段后立即读回，偏差 >5% 打印一次：
`D060w 功能110 写入后读回 x.xxx 与目标 y.yyy 不符`
用于快速识别“写不进去”的字段（密钥/只读/被游戏覆盖）。

### 调研
- 投掷距离相关字段（m_LaunchDistance / m_LaunchHeightScale 等）都属混淆配置类，未定位到可用实例，远程道具暂不接入。
- 交互中断：dump 只有 `CellAnimationState.canBeInterrupted`，与本局交互无关。
## 第 15 轮

### 设置页新增「导出验证清单」
点击后生成 `verify_plan.txt` 并自动打开，内容包含：
- 每个开关的：状态（未实现/待验证）、id、机制说明
- 三个关键日志码的含义（D060 成功、D060w 读回不一致、D061 写入心跳、D080 动作结果）
用途：按清单逐项实测，把「待验证」升级为「已验证」。
## 第 16 轮

### 武器「无冷射速」(121) 已接入（尝试型）
dump 候选：
- `yuhsYuLIuBYIoBqILAQbgopibJWiAmivWmSvhmA.m_AttackInterval @0x10`（EncFloat）
## 第 40 轮

### 人物穿墙(134) 已接入（热键式）
实现：开关开启后按 **V** → `Transform.Translate` 向前 3 米（有边沿检测，避免连发）。
原理：Transform 位移不经过 CharacterController 碰撞判定，因此可越过墙体；
落地后由 CharacterController 重新接管碰撞。
日志：`D080 Translate mode=1`（与传送共用，来源可通过开关区分）。

注意：连续穿多层墙可能导致角色卡在几何体内，建议一次一层并用「全部关闭」复位。
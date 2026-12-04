# 功能权威性分类（2026-12）

> 依据：dump 事实（`analysis/协议层与伤害链路.md`、`反作弊分析.md`）+ 现有实现。
> 判定标准：该字段是**客户端采样后上报**，还是**服务端计算后下发**。

## A. 客户端权威（本地写入即可影响表现）

| 分组 | 项目 | 字段 | 说明 |
|---|---|---|---|
| 人物 | 移动速度 | MovementProperties.speed | 位移由客户端驱动，服务端只做范围校验 |
| 人物 | 跳跃初速/间隔/随机 | jumpVelocity/jumpInterval/jumpVariance | 纯本地运动参数 |
| 人物 | 加速倍率/减速抗性 | speedUpFactor/speedDownFactor | 本地运动曲线 |
| 人物 | 转向速度 | rotationFactor | 本地旋转 |
| 人物 | 倒地速度 | dyingMove | 本地爬行 |
| 人物 | 速度平滑 | PhysicsVelocityCaculator.m_Interval | 本地插值 |
| 交互 | 开门/拆夹/开牢门/开锁/补给箱/救援/传送 速度 | TalentProperties.* | 读条进度由本地推进，服务端只在完成时校验距离 |
| 视野 | 相机高度/视野距离/隐蔽视野 | ViewProperties.* | 纯渲染参数 |
| 对战 | 伤害显示时长 | damageShowTime | 纯 UI |

## B. 客户端数值 + 服务端校验（可改，但会进反作弊权重）

| 项目 | 字段 | 校验方式 |
|---|---|---|
| 生命值 / 生命上限 / 额外生命 | BattleProperties.life/maxLife/extraDamagableMaxLifeLimit | 服务端 RPCApplyDamage 权威扣血；本地值被覆盖 |
| 抬取半径 | BattleProperties.radius | 服务端按 useDistanceThreshold 校验交互距离 |
| 复活速度 | BattleProperties.rebornSpeed | 复活点由服务端指定 |
| 商店冷却 | ingameStoreColdDownSpeedUp | 商店价格/扣费由服务端结算 |

## C. 服务端权威（客户端无入口，不建议实现）

| 方向 | 证据 |
|---|---|
| 伤害 | 客户端 93 个 Cmd 中无伤害命令；伤害由 15 种 RPCApplyDamage 下发 |
| 射速 / 弹匣 | AntiCheatingSetting.fireCooldownTime / magazine* 为服务端比对阈值 |
| 远程命中距离 | projectileDistance 由服务端校验 |
| 结算数值 | HttpRequestMatchSummary 带 [CheckField] 签名 |
| 配置表数值 | 9 张表 Time33 哈希周期上报 + 服务端对账 |

## 结论

- 现实现的 26 项**全部属于 A/B 两类**，没有 C 类。
- B 类建议默认关闭或调低，避免累计反作弊权重。

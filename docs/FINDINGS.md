# SR_DMM 关键结论（证据版）

> 规则：只写有证据的结论；推测必须标明「未确认」。

## 一、偏移与编码：已确认正确

| 项 | 结论 | 证据 |
|---|---|---|
| 子对象槽位 | Movement 0x9C / View 0xA0 / Battle 0xA4 / Talent 0xA8 | dump.cs 原始行 |
| Movement 字段类型 | EncFloat，8 字节步长 | 嵌套类 PlayerController.MovementProperties：public EncFloat speed; // 0x8 … jumpInterval; // 0x38 |
| 顶层同名类 | MovementProperties（m_MoveSpeed 明文 float，4 字节）是另一个类（TypeDefIndex 11880） | dump.cs 中 PC 字段类型带 PlayerController. 前缀 |
| 写读闭环 | 写入可落地并被读回 | 日志 D275 2.800 -> 3.500 读回 3.500 |

## 二、功能无效的原因：不是偏移

| 证据 | 含义 |
|---|---|
| D277 整局监测：Movement 8 个字段零变化 | 游戏运行时不写这些字段 |
| 该类有 InitLogicData(JsonData) / Clone() / Init() | 属「从配置数据初始化」的快照对象 |
| 写入成功但行为不变 | 运行时用的是初始化时拷贝走的副本 |

结论：改 MovementProperties.* 不影响运行时移动；要影响移动必须改运行时副本或读配置的那一刻。

## 三、待确认（不能猜）

| 项 | 如何确认 |
|---|---|
| 运行时副本在哪 | 对比同帧 m_MovementProperties.speed 与实际位移速率；观察 m_VelocityCaculator(0x184) / m_Body(0xB8) |
| 位置是否客户端权威 | 位置写入后是否被拉回 |
| 退出是否走 ExitProcess | 已挂钩，日志 D281 给出命中数 |

## 四、可用的调方法入口（已实现）

| 动作 | 方法 | 来源 |
|---|---|---|
| 跳跃 | PlayerController.Jump() RVA 0x1DA37D0 | dump.cs，无参 void |

界面：设置页「跳跃（调方法）」，结果记 D295。链路成立后可用调方法替代写字段。

## 五、退出清理

| 位置 | 状态 |
|---|---|
| DllMain(DETACH) | 不可用（DLL 被 PIN，永不卸载） |
| 窗口消息 WM_CLOSE | 不可靠（Unity 退出不一定发） |
| ExitProcess / RtlExitUserProcess | 已挂钩，日志 D281 |
# dmmdzz dump.cs 多层面深度分析总结

## 报告范围与证据说明

**分析对象**：`/data/inputs/dump.cs`，69,504,345 字节（约 66.3 MiB），1,872,604 行，Il2CppDumper v6.7.46 标准输出，metadata v31。前端「资源解析服务请求失败」只是解析服务的问题，文件在沙盒内完整可读，全部结论均基于对该文件的直接读取与正则抽取，辅以已完成的三轮逐行一手核验（`dump_一手核验证据包.md` 及三份机器可读 JSON）。

**证据分四层，全文逐条标注**：

- **【事实】**——类型名、字段名、字段偏移、枚举值、TypeDefIndex、RVA/Offset/VA、Image 索引、命名空间、特性参数，均可回到 dump.cs 具体行号逐字核对；
- **【推断】**——基于类型与签名做的架构判断（dump 无方法体，服务端实现不在包内）；
- **【不可核对】**——需要方法体或服务端实现才能确认，本报告明确不留白不硬写；
- **【已修正】**——二手分析文档被一手证据推翻或收窄的断言，逐条给出裁定与原因。

**版本辨识是第一层前提，必须先立**。用户手上的 dump.cs 与 `dump分析报告.md` 所描述的**不是同一份文件**：前者是**权威磁盘版**（69.5 MB / 1,872,604 行 / 字段偏移与 Image 索引齐全），后者是**内存提取版**（76.2 MB / 1,093,144 行 / 自述「字段偏移未写入」）。两者的类型总数（38,175）与程序集数（123）一致，说明是同一 binaries 的两次产出，但规模统计口径差异很大。**本报告所有数字均注明取自哪一份，两套数字绝不混用**；凡只出现在内存提取版而无法在权威版复核的数字，一律降级为【推断】或直接弃用。交叉铁证来自工程侧：`SR_DMM/src/core/dm_offsets_generated.h` 第 2 行原文写着「源: il2cpp_out/dump.cs（Il2CppDumper v6.7.46 / metadata v31）」，且该文件声明的 35 项字段偏移与 11 个方法 RVA **全部**能在权威版 dump.cs 原文中找到——用户这份 dump 就是工程生成偏移表的那一份，不是内存提取版（证据包 §A、§F）。

**研究边界**（贯穿全文，不重复声明）：本报告只做架构理解、证据学与工程映射分析。不产出任何绕过检测、伪造协议包、修改内存或代码段、规避授权或账号鉴权的操作步骤、参数配方与可执行流程。所用材料自身多处自我约束（`协议层与伤害链路.md` 顶部标注「历史归档、不作为行动依据」；`反作弊分析.md` 明言「不给如何绕过的操作细节」并建议单机环境复刻；SR_DMM README 禁止清单写明「不写服务端权威字段」「不提供任何规避检测、注入第三方进程或规避授权的实现方案」），本报告保持同一口径。涉及游戏用户协议与法域风险只作客观提示，不作法律定性。

---

## 一、本体与证据学层：这是一份「只有签名、没有方法体」的元数据快照

**Il2CppDumper 输出的四列坐标是全部推理的地基**。dump.cs 的每一个类型都被四重坐标钉住：`// Image N: X.dll - 起始TypeIndex` 给出程序集归属与该程序集在全局类型表中的起点；`// Namespace: X` 给出命名空间；`// TypeDefIndex: N` 给出全局唯一类型下标；字段行尾的 `// 0xNN` 是**实例字段在该类型内存布局中的字节偏移**；方法上方的 `// RVA: 0x... Offset: 0x... VA: 0x...` 是**三列不同坐标系**——RVA 是相对 GameAssembly.dll 基址的虚拟地址，Offset 是文件内偏移，VA 是加默认基址后的绝对地址（本份 dump 中 VA 恰为 RVA + `0x10000000`，例如 `0x2F011C0` / `0x2EEE640` / `0x12F011C0`）。**工程消费的是 RVA 与字段偏移这两列**，因为它们在同一二进制内稳定；VA 随 ASLR 浮动，工程侧不会写死。这条区分决定了后面「dump 如何变成编译期契约」的全部机理。【事实】

**规模实测（权威磁盘版）**：123 个 Image（Image 0 = `Assembly-CSharp.dll` 起点 0；Image 1 = `CommonLib.dll` 起点 19266；Image 2 = `mscorlib.dll` 起点 21951；……Image 122 = `__Generated` 起点 38170），38,175 个 TypeDefIndex 条目（最大值 38,174），其中 class 30,498 / struct 2,775 / interface 885 / enum 4,009；带 `// 0x` 偏移的字段行 161,569；方法声明行 290,295；`// RVA:` 注释行 338,407，去重后 283,791 个不同 RVA；另有 281 行泛型/虚表形式的 `|-RVA` 条目；41 字符纯字母随机混淆类名 2,902 个；`<Global>` 无命名空间类型 14,391 个。【事实，证据包 §B】

![两份 dump 规模对照](dmmdzz_dump_assets/fig_2_two_dumps.png)
*图 1：同一项目两份 dump 的规模对照（对数刻度）。行数差 779,460，字段口径差 46,264，但类型总数与 Image 数完全一致——典型的「同源不同次产出」。数据来源：内存提取版取自 `dump分析报告.md` §一/§七；权威磁盘版取自证据包 §A/§B 逐行实测*

[两份 dump 逐项对照数据（CSV）](dmmdzz_dump_assets/data_two_dumps.csv)

**「字段 207,833」与「字段 161,569」的 46,264 差额不是错误，是口径**。权威版统计的是**带实例偏移的字段行**，内存提取版自述其未写入字段偏移，因此它的「字段」必然是另一种口径——很可能含静态字段、属性编译出的 `k__BackingField`、继承字段展开与泛型实例字段。同理 class 37,290 vs 30,498 的差额，最合理的解释是内存版把 struct 与部分 enum 并入 class 计数（权威版单列 struct 2,775）。enum 4,010 vs 4,009 差 1，落在 async 状态机边界上——内存提取版本身也承认「4 个 async 状态机名落在字符串堆边界」。**结论：跨版本引用规模数字必须带版本标签，否则会得出「类型变少了」这类假结论。**【事实 + 推断】

**RVA 复用是量化「重建 IL 价值有限」的最硬一手证据**。338,407 条 RVA 注释只对应 283,791 个不同值，差额里堆着编译器折叠出的通用桩：【事实，证据包 §B.3，其中 0x510850 与 0x2D66840 为本次补测】

| RVA | 共用声明数 | 语义 |
|---|---|---|
| `0x5106E0` | **6,262** | 通用 `.ctor()` 空实现 |
| `0x517890` | 1,840 | `CheckField..ctor()` 等无参构造桩 |
| `0x5106F0` | 1,597 | 通用桩 |
| `0x525680` | 1,389 | 通用桩 |
| `0x51DB50` | 999 | 通用桩 |
| `0x510860` | **648** | `return false` / 默认 bool getter 桩 |
| `0x510850` | 472 | `CSEvent.get_IsReliable()` |
| `0x2D66840` | 260 | `LMNEvent_Rsp*` 系列共享桩 |
| **合计** | **14,467** | 占 338,407 条注释的 **4.3%** |

![RVA 复用长尾](dmmdzz_dump_assets/fig_1_rva_reuse.png)
*图 2：8 个编译器常量桩被 14,467 个方法声明共用。同一 RVA 意味着这些方法共享同一份机器码，dump 里那对空花括号 `{ }` 不携带任何逻辑。数据来源：证据包 §B.3 + 本次 dump.cs 实测补测 0x510850 / 0x2D66840*

[RVA 复用明细（CSV）](dmmdzz_dump_assets/data_rva_reuse.csv)

`0x510860` 的原文实例最能说明问题——`LMNADataMgr` 里 `get_IsDebug()`、`get_IsServerDemo()`、`get_IsServerEditor()` 三者的 RVA 完全相同，都是 `0x510860`；而 `CSEvent.get_IsIgnoreQueue()` 与 `CSEvent.get_IsForbidClientSend()` **也共用这个桩**（本次实测，dump.cs 第 869046 与 869050 行）。这不是「为服务端分支专门准备的折叠」，而是编译器对「常量返回 false 的方法」的通用合并。【事实，**修正二手文档**，见 §六裁定 4】

**由此得到本报告最重要的方法论判断**：dump.cs 给出的是**完整的类型系统 + 完整的内存布局 + 完整的方法地址表**，但**方法体一律为空**。所以从 dump 能可靠读出「有什么、在哪、多宽、谁继承谁、谁发给谁」，读不出「怎么算、何时判、阈值怎么打分」。任何把「签名」当成「行为」的推理都是越界的——这也是下文每一层都必须标注证据等级的根本原因。【推断，与 `docs/IL_NOTES.md` 实测结论一致】

---

## 二、元数据与规模层：18.7 万行里哪几行是承重的

**承重的只有四类行**：`// Image` 行（123 行，给出程序集边界）、`// TypeDefIndex` 行（38,175 行，类型唯一键）、带 `// 0x` 的字段行（161,569 行，内存布局真值）、`// RVA:` 行（338,407 行，代码地址真值）。其余（方法签名、命名空间、特性）提供语义但不提供坐标。**1,872,604 行的体量主要来自方法声明与其 RVA 三列注释**——平均每个方法占 3–4 行注释开销，这正是 Il2CppDumper 为「可定位」付出的格式代价。【事实】

**命名空间 Top 分布揭示了工程的真实重心**【事实，权威版实测】：

| 命名空间 | 类型数 | 角色 |
|---|---|---|
| `<Global>`（无命名空间） | 14,391 | 游戏主逻辑，**混淆最集中区** |
| `GameMessages` | 913（类名去重 912） | 与服务端交互的 DTO 全集 |
| `LogicFlow.Logic` | 822 | 技能/行为流程编排 |
| `UnityEngine` | 682 | 引擎 API |
| `UnityEngine.UIElements` | 555 | UI Toolkit |
| `Agora.Rtc` | 483 | 声网实时语音 |
| `TeamRoomModule.M.UI` / `.M` | 337 / 278 | 组队房间（界面/逻辑分层） |
| `BattleModule.InGameMode.M` | 277 | 局内对战 |
| `PBGen.LMNA` | 253 | protobuf 生成代码 |
| `RPCModule.LMN.Events` | 244 | 自研 RPC 事件 |
| `ZeroFormatter.DynamicObjectSegments` | 196 | 紧凑序列化 |
| `Sirenix.Serialization` / `OdinInspector` | 180 / 168 | Odin 序列化与编辑器 |

**混淆量 2,902 与二手 3,266 的差额是口径，不是漂移**。本次按「40–42 字符、纯字母、无命名空间」的严格模式匹配得 2,902 个；内存提取版报 3,266（占 8.6%），很可能把 41 字符以外的随机名（含数字、或落在嵌套类/泛型实例上）一并计入。**两者一致的核心判断是：混淆只动类型名，成员名保持明文**（`m_Comps`、`antiCheatingSettings`、`CheckField`、`speed`、`life` 全是可读的）。这一条对逆向的意义远大于混淆数量本身——**类型名丢失只损失「分类感」，字段偏移与 RVA 完全不受影响，而后者才是定位与工程消费真正依赖的东西**。【事实 + 推断】

`<Global>` 里 14,391 个无命名空间类型是混淆主战场，也是同名类陷阱的高发区（见 §八）。**按类名字符串查找在任何自动化流程里都是不可靠的**，必须用 `命名空间 + TypeDefIndex + 所在父类型` 三元组做键。【推断，方法论结论】

---

## 三、程序集、命名空间与技术栈层：一套自研框架 + 模块化业务的成熟商业工程

**业务几乎全部压在 Image 0**。`Assembly-CSharp.dll` 独占 19,266 个类型（占 38,175 的 50.5%，起点 0、终点 19265），`CommonLib.dll` 2,685 个（内存提取版口径，含协议与哈希工具），`mscorlib.dll` 2,002 个，`UnityEngine.CoreModule.dll` 1,281 个，`Assembly-CSharp-firstpass.dll` 1,207 个（第三方插件），`System.dll` 1,105 个，`UnityEngine.UIElementsModule.dll` 1,092 个，`LThread.dll` 559 个（自研线程框架），`Agora.dll` 529 个，`BestHTTP.dll` 471 个。尾部 Image 118–121 是 `Unity.Collections.LowLevel.ILSupport`、`AVProVideo.Extensions.*`、`VTabs.dll`，Image 122 是 `__Generated`（起点 38170，仅 5 个类型，为 Il2CppDumper 的编译器生成容器）。【事实，两版一致部分 + 内存提取版 §二】

**技术栈从类型数可反推，且各层分工清晰**【推断，依据内存提取版 §四的类型计数，权威版可复核命名空间部分】：

| 方向 | 证据 | 判断 |
|---|---|---|
| 热更 | HybridCLR 81 类型（`HybridCLREntrance`、`HybridCLRVersionUpdateMgr`、`HybridCLRVersionUpdateDataPool`） | 逻辑层可热更新，对应 `StreamingAssets\HybridCLR` 容器；这解释了为什么阈值配置能「运行时热改」 |
| 大厅/支付 | BestHTTP 471 | HTTP 走 BestHTTP，`HttpRequest*/HttpResponse*` 合计 1,674 个类型 |
| 实时对战 | LightNet2 39 + DmmNet 40 + `FrameData` | 自研二进制网络层；Photon 仅剩 54 类，疑为历史残留 |
| 协议序列化 | `PBGen.LMNA` 253 + `GameMessages` 913 | protobuf 为主，`LThreadProtoConvertUtil` 做转换 |
| RPC 序列化 | `RPCModule.LMN.Events` 244 + ZeroFormatter 181 | ZeroFormatter 做紧凑二进制 |
| UI | `DmmMonoUIBase` 被 1,661 个类继承 + LightUI/`UIDataBinderBase` 560 | 自研 UI 框架，代码生成 + 数据绑定 |
| AI | BehaviorDesigner.Runtime 577 + `SharedAIController`/`SharedMonsterController` | 行为树驱动，人机共用控制器 |
| 寻路 | A\* Pathfinding（`Path` 相关 504） | 网格寻路 |
| 性能 | Unity.Burst/Jobs/Collections 442 + Mathematics 104 | DOTS 数学与 Burst 编译 |
| 合批烘焙 | MeshBaker 245 | 场景静态合批 |
| 语音 | Agora.Rtc 483–506 | 声网实时语音 |
| 配置编辑 | Sirenix(Odin) 434 | 编辑器向序列化与校验 |
| 反作弊 | `BattleModule.AntiCheat.M` + `CheckField`(17093) + `GameMessages.AntiCheatingSetting`(20986) | 局内校验，配置由服务端下发 |

**模块命名是严格三段式**：`XxxModule.M`（逻辑）+ `XxxModule.M.UI`（界面）+ `XxxModule.LMN.Events`（事件/RPC）；`Dmm` 前缀是自研框架命名（`DmmEntity`/`DmmComponent`/`DmmTween`/`DmmNet`/`DmmMonoUIBase`）。**这套命名的一致性本身就是可推断性来源**：看到 `TeamRoomModule.M` 就能预判存在 `TeamRoomModule.M.UI`，看到 `HashVerifyModule.LMNA` 就能预判存在 `HashVerifyModule.A`——后者确实存在（`AHashVerifyMgr`）。【推断，已被 dump 复核】

**一处需要收窄的二手说法**：`服务端分析.md` §六与 `协议层与伤害链路.md` §一列举了 LightNet 的省带宽打包特性族（`FixedSizeString`、`ArrayCountUseByte`、`PackFloatAsUInt16/UInt16NoScale/Int16/Int16NoScale/Int8NoScale`、`PackAsJsonString`、`Discardable`、`FloatToInt16`、`Protocal`）。**在权威版 dump 中，这些特性类的定义确实存在**（`FloatToInt16` 20760/20795、`ArrayCountUseByte` 20762/20806、`Discardable` 20799、`FixedSizeString` 20800、`PackFloatAsUInt16` 20801、`PackFloatAsUInt16NoScale` 20802），**但作为特性使用的实例标注几乎全部缺失**：`[PackAsJsonString]` 29 处、`[Discardable]` 2 处，而 `[FixedSizeString]`、`[ArrayCountUseByte]`、`[PackFloatAsUInt16]`、`[FloatToInt16]`、**`[Protocal]` 均为 0 处**。【事实，本次实测】

对比同文件的其他特性：`[Serializable]` 5,968 处、`[MessageID(` 1,098 处、`[Usage(` 605 处、`[CSEventID(` 538 处、`[CheckField]` **仅 1 处**。**这个分布不是随机缺失，而是 Il2CppDumper 对自定义特性的选择性输出**——带参特性（`MessageID`/`CSEventID`/`Usage`）能输出，无参标记特性的实例大量丢失。**修正**：`反作弊分析.md` 开头说 dump「无特性标注」这个绝对说法不成立（dump 确实输出了带参特性），但它隐含的担忧是对的——**不能因为 `[CheckField]` 只出现 1 次就推断「只有 1 个字段被签名」**。这条直接决定 §七的不可核对项。【事实 + **修正二手文档**】

---

## 四、运行时架构层：同源自研线程框架，客户端构建里留着服务端骨架

**M/L/N/A/R 五类线程是硬枚举，不是比喻**。`eThreadIndex`(20855) = `M=0, L=1, N=2, A=3, R=4, R1=5, R2=6, ThreadCount=7`——M 是 Unity 主线程，L 是逻辑线程，N 是网络线程，A 是异步线程，R/R1/R2 是三条渲染线程位。`eDMMGameThreadMode`(20854) 给出 **8 种组合**：`MLNA=0 … M_L_N_A=7`，即 L/N/A 三者各自「并进主线程」或「独立成线程」的 2³ 全排列——这是给不同机型算力与不同宿主（客户端/服务端）做的调度开关。`GLogicCoreThread`(20864) 持有 `Thread mWorkingThread` + `IThreadedLogicCore`，是线程宿主实体。【事实，证据包 §D】

**`eLogicCorePriority`(20858) 的实测值包含一个二手文档没给的关键事实**：`NLogicCore=999, LLogicCore=500, **ServerRoomCore=500**, ALogicCore=1`。**ServerRoomCore 与 LLogicCore 同优先级**，且它排在枚举里、带着独立优先级常量存在——这是「服务端房间逻辑在客户端二进制里保留了完整骨架」最直接的证据。同优先级意味着在同一调度器里两者平等竞争时间片，也就是说这套优先级表不是客户端专用裁剪版，而是**两端共用的调度描述**。【事实，本次新增数值】

**`SvrRoomLogicNode`(20862) 的 27 个子类就是整个引擎的节点图**，本次逐一核对全部命中【事实】：

| 线程归属 | 子类（TypeDefIndex） |
|---|---|
| **N（网络）** | `NetMgr`(20604)、`BaseConnector`(20606)、`NLogicCore`(37516，**IThreadedLogicCore**)、`LocalServerMgr`(37523) |
| **L（逻辑）** | `LLogicCore`(28076，IThreadedLogicCore)、`LBattleMgr`(27715)、`LNetMsgProxySys`(27716)、`EntityMgr`(27559)、`ESys`(27560) |
| **A（异步）** | `ALogicCore`(36883，IThreadedLogicCore)、`AVersionUpdateMgr`(36874)、`AHttpUpdateDelegator`(36873)、`ARemoteTextureMgr`(36886)、`AHashVerifyMgr`(36889)、`ADebugMgr`(36894)、`APerformanceMgr`(36895)、`AFreezeDebugMgr`(21098)、`AFrameRateDebugMgr`(21097)、`CuaxmwVAgRYsgjGPTzkRxzQvmzpisLpNHOSltiRl`(36890) |
| **跨线程桥** | `X2ABridge`(21168)、`X2LBridge`(21169)、`X2MBridge`(21170)、`X2NBridge`(21171) |
| **基础设施/调试** | `LMNATimerMgr`(19807)、`CurrentThreadObjPoolEntry`(20597)、`RoleSkinPerfDebugMgr`(18704)、`UDEozBEZcPzJcsKDNbpstbKjmqWdKXWrpORSyrsS`(17973) |

**三个 `IThreadedLogicCore` 实现者（L/N/A）加一个 `ServerRoomCore` 优先级，构成了完整的双端调度镜像**。`X2?Bridge` 四件套提供跨线程投递，方法族 `SendEventSync` / `TryToSendEventSyncIfPossible` / `SendEventSyncCanOnlyBeCalledInTheSameThread` 表明这套桥**在 API 层面就区分了「可跨线程」与「只允许同线程」**，是典型的线程亲和性防护设计。【事实（类型与方法签名）+ 推断（设计意图）】

**形态开关是 `eAppMode`(21932) = `Client=0, Server=1, Editing=2` 三态**，`eSyncMode`(21933) = `FrameSync=0, StateSync=1` 双模。`LMNADataMgr`(21930) 是总控：持有 `CLIENT_FIXED_ROOM_ID` / `SERVER_ROOT`、`IsLocalServerMode` / `SetLocalServerMode(bool)`、`IsInServerMode` / `IsInClientMode` / `IsInServerModeOrLocalServerMode`、`CurAppMode` / `CurSyncMode` / `m_CurThreadMode`、`StdLogicFrameDeltaTimeInMiliSec`（逻辑帧定长），以及 **17 个 `*DataPool`**（Battle / LogicCore / Scene / Res / EntityActor / LOD / Localization / Debug / GameRoom / Sdk / Guard / Enc / CustomConfig / VersionUpdate / DebugEvents）。**关键在于 `GetInstance(roomId)` / `InitInstance(roomId)` / `ShutdownInstance(roomId)` 是按 roomId 单例**——同一个进程内可以并存多个房间实例，这是房间服的语义，不是单局客户端的语义。【事实】

**`LocalServerMgr`(37523) 是「逻辑可离线复现」的抓手**。它属于 `LocalServer.N` 命名空间，继承 `SvrRoomLogicNode, IGEventListener`，字段 `m_X2MBridge 0x64` / `m_X2LBridge 0x68` / `m_X2NBridge 0x6C`，`.ctor(string roomId)` RVA `0x45BB180`。**一个跑在 N 线程、持有到 M/L/N 三条桥、按 roomId 构造的房间逻辑节点，配合 `LMNADataMgr.IsLocalServerMode`，足以在没有远程服的情况下跑通房间逻辑。**【事实（签名）+ 推断（用途）】这构成本报告推荐的合规研究路径的技术基础：在**自建/单机环境**里复现帧同步推进、服务端判定与签名流程，而不是在线上验证。

**「纯客户端构建」与「框架代码保留」之间的张力必须分开讲**。支撑「纯客户端构建」的证据：`get_IsDebug()` / `get_IsServerDemo()` / `get_IsServerEditor()` 三者的 RVA 全是 `0x510860`（`return false` 常量桩），说明调试与服务端分支已被编译器折叠掉；`eAppMode` 三态虽存在，但发行包走 Client 分支。**支撑「框架代码保留」的证据**：`ServerRoomCore` 保留独立优先级、`eConnectorType`(20605) 保留 `BattleServer=2`（`Unknown=0, BattleClient=1, BattleServer=2, LobbyClient=3, Count=4`）、27 个 `SvrRoomLogicNode` 子类齐全、`LocalServerMgr` 可用。**两者不矛盾**：这是一套 DLL、两种编译的维护方式（`m_InstanceForClientOnly` 这类写法在 `X2NBridge`、`LMNADataMgr` 中都存在，即同一类型在两端有不同单例语义）。【推断，证据充分】

**必須修正一处具体断言**：`服务端分析.md` §3 把 `BaseConnector.get_IsConnected()` 与 `get_IsDebug` 并列为同属 `0x510860` 常量桩。**实测不成立**——`BaseConnector`(20606) 的 `get_IsConnected()` 是 `public virtual`，另有抽象声明 `RVA: -1`，其具体实现 RVA 为 **`0x6E9380`**，不是 `0x510860`。**但「纯客户端构建」这个大结论不受影响**，它由 `eAppMode` 存在 + `ServerRoomCore` 保留 + 调试分支折叠三条独立证据支撑。具体断言错了，结论没错，两者要分开说。【**修正二手文档**，证据包 §E.4】

---

## 五、网络协议与同步层：91 个上行 Cmd 对 339 个下行 RPC，方向本身就是权威声明

**消息基类只有 5 个字段 + 3 个虚属性，这是全部协议的共同前缀**。`CSEvent`(21157) 继承 `GLogic.BaseEvent` 并实现 `ICustomSerializer`，字段：`m_RedundantSendCount 0x1C`（冗余重发次数，提高不可靠包到达率）、`senderID 0x1D`、`receiver 0x1E`、`<ReceivedTime>k__BackingField 0x20`（long，编译器生成属性）、`m_IsToM 0x28`（是否投递到主线程）。三个虚属性定义通行规则：`IsReliable`、`IsIgnoreQueue`、`IsForbidClientSend`。`UnreliableCSEvent`(21158) 只做一件事——把 `get_IsReliable()` 覆盖为 `0x510850`（另一个共享桩，472 个方法共用）。【事实，dump.cs 第 869014–869068 行原文】

![协议面方向性](dmmdzz_dump_assets/fig_3_protocol.png)
*图 3：客户端上行仅 91 个 Cmd，下行 RPC 事件 339 个（96 个 `Rpc*/RPC*` + 243 个 `LMNEvent_RPC*`）。红色为客户端上行、绿色为服务端下行；91 个 Cmd 中**没有任何一个与伤害相关**。数据来源：dump.cs 按类名去重实测（证据包 §B.2）*

[协议体量与方向（CSV）](dmmdzz_dump_assets/data_protocol.csv)

**消息 ID 靠反射注册，这是一种白名单而非加密**。【事实】`MessageID`(20798) 是 `[UInt16 id]` 特性，权威版中 `[MessageID(` 实例 **1,098 处**（如 `HttpRequestMatchSummary`(11500) 上标 `[MessageID(30104)]`）；`LMNADmmNetMessageUtil.InitForAssembly()` 在启动时反射扫描程序集建立 `id → 类型` 表。**含义**：ID 不在表里的字节流在反序列化阶段就找不到对应类型，直接落空。这不是保密机制，是**协议白名单**——它把「任意字节流注入」的空间压缩到「已注册类型集合」之内。【推断，机制清晰】

**`CSEventID` 的 bool 是「自动序列化」，不是「禁发白名单」——这是必须纠正的误读**。原文（dump.cs 第 869085 行起）：

```csharp
[Usage(4)]
public class CSEventID : Attribute // TypeDefIndex: 21159
{
    public uint m_ID;      // 0x8
    public bool m_AutoSerialize;  // 0xC
    public void .ctor(uint id, bool autoSerialize = False) { }
}
```

538 个 `[CSEventID(...)]` 实例中 **479 个 False、59 个 True**。字段名与构造参数名都是 `autoSerialize`，与 `IsForbidClientSend` 没有任何字段级或语义级关联。**把它读成「服务端禁发白名单」会得出完全错误的协议权限模型。**【**修正二手文档**，`反作弊分析.md`/`协议层与伤害链路.md` 的隐含读法】

**`IsForbidClientSend` 的真实情况比一手证据包标注的更确定，这里做一次一手深化**。证据包 §E.2 写「是否有子类覆盖不可核对」。**本次逐条核对了全部 17 处出现**：1 处是 `CSEvent` 的虚声明（RVA `0x510860`），另 **15 处是具名子类 override，且每一处都拥有各自独立的 RVA，无一复用 `0x510860`**【事实，本次实测】：

| 类 | override RVA | 类 | override RVA |
|---|---|---|---|
| `LMNAEvent_ReqShapeShift`(21540) | `0x2E05EC0` | `LMNAEvent_RspRestoreWeapon`(21588) | `0x2E0AC50` |
| `LMNAEvent_ReqAddGroupCoin`(21564) | `0x2E01EB0` | `LMNAEvent_ReqPlacePlaceable`(21601?) | `0x2E04580` |
| `LMNAEvent_ReqSetWeapon`(21578) | `0x2E05890` | `LMNAEvent_ReqUseCard`(21602?) | `0x2E08980` |
| `LMNAEvent_RspSetWeapon`(21579) | `0x2E0B4B0` | `LMNAEvent_ReqImprisonGiveBack`(21603) | `0x2E2E20090` |
| `LMNAEvent_ReqSetMagazine`(21580) | `0x2E05160` | `LMNAEvent_OpenAllEscapeDoor`(21729) | `0x2E3A1A0` |
| `LMNAEvent_RspSetMagazine`(21581) | `0x2E0B0A0` | `LMNAEvent_S2C_AutoOpenEscapeDoorTip`(21730) | `0x2E3E680` |
| `LMNAEvent_ReqSpawnFire`(21582) | `0x2E07190` | `LMNAEvent_S2C_InGameShowTips`(21813) | `0x2E42290` |
| `LMNAEvent_RspSpawnFire`(21583) | `0x2E0C550` | `LMNAEvent_ReqCreateBuff`(21909) | `0x2E58C00` |

**这条证据把结论从「不可核对」升级为两层**：① **「是否存在子类覆盖」已确认——存在 15 个具名覆盖点，且命名高度集中于 `Req*`/`Rsp*` 成对结构**（SetWeapon/RspSetWeapon、SetMagazine/RspSetMagazine、SpawnFire/RspSpawnFire 三对齐全），说明这是**按请求-响应对**批量施加的通行规则，不是零星例外；② **「这些 override 返回 true 还是 false」仍然不可核对**——独立 RVA 只证明「实现不同」，不证明返回值。由于 dump 无方法体，15 个 override 的具体返回值必须反汇编才能定。**所以「客户端禁发」依然是设计意图而非本 dump 里已生效的事实，但设计意图的落点已经从「猜测」变成「15 个具名的、成对的、有独立实现的覆盖点」。**

**方向性统计是权威方向的最强旁证**：`Cmd*` 91 个（客户端→服务端）、`Rpc*/RPC*` 96 个与 `LMNEvent_RPC*` 243 个（合计 339，服务端→客户端）、`HttpRequest*` 920 / `HttpResponse*` 754（合计 1,674）、`GameMessages` 912、`RPCModule.LMN.Events` 244、`PBGen.LMNA` 253、`LogicFlow.Logic` 822。【事实】**上行面比下行面小 3.7 倍，且上行面里没有伤害、没有金币、没有 Buff、没有死亡**——这个不对称本身就是「权威在服务端」的结构性声明，不需要看任何一行方法体就能成立。【推断，证据极强】

**合批只发生在服务端→客户端方向**。`ServerBatchBlockHandler`(21122) 持有 `m_BatchedBlocks`、`MaxSerializedDataSize`、`EnableBatch`，方法 `CanBatchRpcMsg(rpcEventCode)` 决定哪些 RPC 可合批、`FlushBlocks` 输出 `RpcSyncBatchBlocks`；配套 `BinaryBatchBlock { byte blockID; IntPtr blockData; int blockSize; }`(21119) 与 `BatchBlockAttribute { byte id; }`。客户端侧 `ClientBatchBlockHandler`(37521) 按 `blockID` 拆分还原，并带 `m_StatFlow` 流量统计。**客户端发的 Cmd 不合批**——这符合「上行低频小包、下行高频广播」的带宽分配逻辑。【事实】

**握手期就完成版本与渠道校验，并协商会话密钥**【事实】：

```
CmdHandshakeReq (15292) { ReqId, ClientVersion, PfID, ClientDeviceID, Reserve }
CmdHandshakeRsp (15293) { ReqId, StatusCode, SecretKey, Reserve }
CmdHttpRequestEncrypt (15290) { ReqId, MsgId, Msg }        // 后续 HTTP 走加密隧道
CmdHeartBeatRequest / CmdHeartBeatResponse                  // 心跳
CmdBinRequest / CmdSecRequest / CmdBinResponse              // 二进制通道
```

`ClientVersion`（协议版本）与 `PfID`（渠道/包 ID）在握手期即校验，不配则 `StatusCode` 失败。**这一点与 §九的启动链路实测形成了漂亮的互证**：裸直起时 `pfID=0`、appId `com.bairimeng.dmmdzz.pc.0`，热更接口走 `update.version.brmyx.com/...pc.0` → 404，备用主机 `1.14.251.193/zgame` → 21 秒超时；带 `Channel=PC4400` 起时 `pfID=36`、appId `com.bairimeng.dmmdzz.pc.36`，接口正常且日志出现 `_InnerLoginSuccess`。**`PfID` 不只是协议字段，它决定客户端走哪一套服务端地址**。【事实（dump 字段 + 实测日志）+ 推断（因果链）】

**心跳层量化了链路质量口径**：`HeartBeatPacemaker`(37519) 持有 `m_SRTT`（平滑 RTT）与 `m_IncludesKcpDelay`（RTT 中是否已扣除 KCP 排队延迟）。传输层三通道并存：`LightTcpClient` / `LightUdpClient` / `LightKcpClient`（KCP 可靠 UDP），加 `CycleBuffer`、`TempBinaryPacketBufferPool`、`LightMessageEncoder/Decoder`。**`m_IncludesKcpDelay` 这个字段的存在说明团队明确区分了「网络往返时延」与「可靠层排队时延」**——这是自研传输层调优到一定深度才会出现的观测维度。【推断】

**同步是双模而非单模**：`eSyncMode` = `FrameSync`/`StateSync`。帧同步侧有 `LMNADmmNetEvents`(21154) 的事件 ID 表（16 项：`LoadLevel / RoomChatMessage / GameChatMessgae / GameFinalRage / RequestReSync / ReSyncScene / SynMaster / AckMaster / SyncGameTime / AckGameTime / AutoOpenEscapeDoor / GameFinalRageComplete / SummaryCheck / ChangeFollowBornPos / AdvanceVictory / SyncReconnectSuccess`），配 `StdLogicFrameDeltaTimeInMiliSec` 定长帧与 L 线程 `LNetMsgProxySys` 转发；状态同步侧是 `DmmNet`（CommonLib，39 类型）的 Unity Netcode 风格命令集（`CmdJoinRoom / CmdLeaveRoom / CmdSetRoomCustomProperties / CmdOwnershipRequest / CmdOwnershipTransfer / CmdAssignMaster / CmdInstantiation(Batch) / CmdDestroy(Player) / CmdSendSerializeReliable|Unreliable / CmdEvent`），不可靠包为 `SyncPlayerTransform / SyncObjectTransforms / SyncPredictedPhysicsTransform / CmdHeartBeat`。**两套模型共存意味着不同玩法（或不同阶段）走不同同步策略**，具体切换条件需方法体，【不可核对】。

**错误码回执是「拒绝」而不是「静默失败」**：`RpcErrorCode`(21117) = `{ UInt16 errorCode; bool critical; }`，且 `IsIgnoreQueue = true`（无视队列直发）。`BuiltinErrorCode` 含 `OK / SocketError / ConnectLost / Disconnect / RecvTimeOut / SessionDispose / ReconnectTimeOut / GameClosed / LoginAuthFailed / LoginConflicted / CreateRoomFailed / DuplicatedSession / **PlayerKicked** / RoomInfoInvalid / **UgcMapVerifyFailed** / UgcMapDownloadFailed / PlayerInvalid / PlayerFull / **AuthCodeError**`。服务端踢人的动作是下发 `CmdCloseConnection{kickPlayerId}`(21134)——**即「关连接」而不是「发一条拒绝消息」**，客户端被断连而非被告知。【事实】

---

## 六、服务端权威层：93（实测 91）个 Cmd 里没有伤害入口，这是整份 dump 最硬的架构结论

**先给结论：客户端改数值改不出权威结果，原因不在「防得严」，而在「协议面上根本没有那个动词」。** 这条结论不依赖任何方法体，只依赖类型表的完备性。【推断，证据极强】

**事实 1：伤害是单向的、且按来源类型化**。91 个 `Cmd*` 中不存在 `CmdApplyDamage` / `CmdDamage` / `CmdHurt` 中的任何一个；按功能只有五类——房间（Join/Leave/CustomProperties/AssignMaster/Break/Close）、实体与所有权（Instantiation/Destroy/Ownership/Master）、序列化透传（SendSerializeReliable/Unreliable/Event）、位移（Sync*Transform）、业务请求（匹配/组队/聊天/ACE/黑名单/心跳）。**没有任何一个动词的语义是「我要扣谁的血」。**【事实，本次与证据包 §B.2 双向复核】

**事实 2：15 个伤害 RPC 变体全部继承同一基类，全部命中类定义**。本次逐一核对，`LMNEvent_RPCApplyDamage`(19879)、`RPCDogApplyDamage`、`RPCGeniusApplyDamage`、`RPCMagicWallApplyDamage`、`RPCMineApplyDamage`、`RPCTrampolineApplyDamage`、`RPCVaultApplyDamage`、`RPCMobsApplyDamage`、`RPCBlockBarApplyDamage`(19922)、`RPCEggDragonApplyDamage`(19916)、`RPCImprisonApplyDamage`、`RPCWordTreasureBoxApplyDamage`、`RPCHitDamageInPath`、`RPCOnApplyDamageEvent`、`RPCImprisonPlayDamageEffect`——**15/15 全部 `: LMNEvent_RPCBase`，且各有一个混淆命名的私有处理方法以其为参数**（如 `private void TrBEFHoY…(LMNEvent_RPCApplyDamage …)`，dump.cs 第 662764 行）。**「伤害按来源类型化」是字段级事实，不是推断**：同一个「扣血」语义在协议层被拆成 15 个专用类型，意味着服务端每帧按自己的战斗逻辑算完后，**按来源选事件类型广播**，客户端只是按类型分派到不同处理器。【事实，证据包 §D.2 + 本次复核】

`LMNEvent_RPCApplyDamage`(19879) 带 `[CSEventID(1005, False)]`，六字段：`m_Damage 0x40`（Single）、`m_NumID 0x44`（Int32）、`m_LocalNum 0x48`（Int32）、`m_Source 0x4C`（Int32）、`m_Param 0x50`（Int32）、`m_ExtraInfo 0x54`（DamageExtraInfo）。基类 `LMNEvent_RPCBase`(19865) 补 `m_ViewId 0x30` / `m_InstantiationId 0x34` / `m_EntityId 0x38` / `m_ViewPlayerUserId 0x3C`。**`m_ViewPlayerUserId` 与连接身份绑定，是实体级归属校验的锚点。**【事实】

**`eLMNRPCModuleEvents`(19864) 给出了完整的权威动作清单**，ID 段 `AddCoin = 1002 / SubCoin = 1003 / SyncStoreInfo = 1004 / ApplyDamage = 1005 / GiveCoin = 1011 / GiveTalent = 1012 …`（`Begin=1`、`PlayerBegin=1000`、`AddProp=1001`、`EnterVehicle=1006`、`ExitVehicle=1007`、`VehicleCarry=1008`、`VehiclePutDown=1009`、`Jump=1010`）。**金币与伤害共用同一个 ID 段、同一个事件体系**，且都是服务端算完再下发。【事实，本次实测 dump.cs 第 801993 行起】

一条容易被忽略的对照：`LMNEvent_RPCAddCoin`(19876) 的静态工厂是 `CreateMsg(int reason, float random01, int overrideCoin, float ratio)`——**四个业务参数，与客户端 `PlayerController.AddCoin` 前四个形参逐一对应**。这说明**服务端事件是客户端调用的服务端镜像**：客户端调 `AddCoin(reason, random01, overrideCoin, ratio, start, startInUI)`，服务端算出结果后用 `RPCAddCoin` 广播回来。这条对应关系是 §十讨论 dump↔工程错配的关键铺垫。【事实，本次实测 dump.cs 第 802714 行】

**事实 3：死亡与状态迁移全部是服务端下发的事件**。可拼出的状态机（**顺序是设计意图，不是运行顺序**）：受伤 `RPCApplyDamage` + 14 个来源变体 → 自救 `RPCSelfHelp{m_Type}` → 撤销死亡 `RPCCancelDead` → 最终死亡 `RPCFinalDead`（无字段，纯状态）→ 复活 `RPCReborn`（**带 `m_RebornPos`，复活点由服务端指定**）→ 被抓/监禁 `RPCCapturedStateChanged` / `RPCPlayerCapture` / 7 个 `RPCImprison*` → 逃脱胜利 `RPCFinalEscape` → 主动放弃 `RPCGiveUp` → 判定公示 `RPCNotifyCheating{m_NumID, m_Reason}`；加血上限 `RPCAddMaxLife{m_Value}`。**客户端没有「我想在哪复活」的话语权，也没有「我判定他死了」的话语权。**【事实（事件与字段存在）+ 推断（状态机拓扑）】

**事实 4：服务端模块事件 ID 段与踢人判罚分档**。`eLMNAServerModuleEvents`(19814) 实测 10 项、MID 连续：`Begin=2071001, ModifyAntiCheatSettings=2071002, KickPlayer=2071003, SetMaster=2071004, NotifyRoomClosed=2071005, NotifySummary=2071006, NotifyRspSummary=2071007, SetSummaryConfig=2071008, NotifyDisconnectedSummary=2071009, End=2071099`。**连续 MID 段 + `Begin`/`End` 哨兵**是典型的内部事件总线编号规范，说明房间服有一套统一事件分发。`eKickPlayerReason`(19815) 只有两项：`ByBackendServer=0`（业务后端踢）、`ByDmmServer=1`（房间服踢）——**踢人有两个独立来源**，反作弊判罚走 `ByDmmServer` 居多。`LMNAEvents_KickPlayer`(19817) 带 `roomId / roleId / reason / **canReconnect**`——**`canReconnect` 就是判罚分档的载体：可重连（疑似）vs 不可重连（确认）**。【事实，dump.cs 第 800806–800856 行原文】

**事实 5：反作弊参数是运行时热更的，改客户端数值没有意义**。`LMNAEvents_ModifyAntiCheatSettings`(19816) 四个字段全是 JSON 字符串：`jsonAntiCheatReasonWeight 0x1C` / `jsonAntiCheatSetting 0x20` / `jsonAntiCheatRpcCallThreshold 0x24` / `jsonSummaryConfig 0x28`。配合 HybridCLR 热更能力，**阈值、权重、RPC 调用阈值、结算配置四份都在服务端手里且可随时改**。【事实】

**「服务端算完再下发」的完整清单**（从事件名可读出的权威动作）：`RPCAddCoin` / `RPCSubCoin` / `RPCSyncBuffData` / `RPCCreateBuff` / `RPCCapturedStateChanged` / `RPCFinalDead` / `RPCReborn` / `RPCFinalEscape` / `RPCSyncStoreInfo` / `RPCGiveTalent` / `RPCSwitchControl` / `RPCTeleportIn` / `RPCTeleportOut` / `RPCAddMaxLife` / `RPCGiveUp` / `RPCNotifyCheating`，连 `RPCCmonGM`（GM 指令）也走服务端广播。**客户端在这套体系里是「输入采样器 + 表现器」，不是判定者。**【事实（事件存在）+ 推断（角色划分）】

**两个「透传通道」是唯一的理论空隙，但它们不是漏洞**。`CmdEvent`(21139，`[CSEventID(1001016, False)]`，字段 `eventCode 0x30` / `content 0x34`) 与 `CmdSendSerializeReliable`(21149，`SerializeInfo[] infos`；`SerializeInfo{int viewId; int groupId; object[] serializeData}`) 确实能承载任意数据块。但三重约束把它关死：① `viewId`/`groupId` 必须命中服务端已知实体，`m_ViewPlayerUserId` 必须与连接身份一致；② 服务端对 `eventCode` 有自己的一份 16 项语义（`LMNADmmNetEvents`），**其中没有任何一项与伤害等价**；③ 服务端不是「收到就执行」，而是「收到合法 Cmd → 在自己的权威逻辑里找对应处理」，扣血是战斗判定的副产物、不是可选命令。**即便假设一条伪造包穿过全部前置关卡，最可能的结果是被静默丢弃或回一个 `RpcErrorCode`，而不是「你掉血了」。**【推断，逻辑链完整；但服务端处置策略本身仍属【不可核对】】

**数量口径修正**：`服务端分析.md` §一/§七称「93 个 Cmd」与「332 个 Rpc/LMNEvent_RPC」。权威版按类名去重实测为 **91 个 `Cmd*`**、**96 个 `Rpc*/RPC*` + 243 个 `LMNEvent_RPC*` = 339 个**。差额 2 与 7 大概率来自嵌套类/泛型实例与「是否把 `RPCModule.LMN.Events` 命名空间整包计入」的口径差。**量级与方向完全一致的，结论不受影响**，但引用时应使用权威版数字。【**修正二手文档**】

---

## 七、反作弊与数据完整性层：四道独立机制，判定权全在服务端

**这套体系的定性**：它不是「客户端内存扫描器」，而是 **服务端权威 + 客户端采集 + 关键字段签名 + 配置表哈希对账** 的四层组合。四道机制相互独立，任何一道被绕过都不影响其余三道——这是它在设计上最难被整体削弱的地方。【推断，结构清晰】

**组件清单（全部 TypeDefIndex 已核对）**【事实】：

| 组件 | TypeDefIndex / 位置 | 职责 |
|---|---|---|
| `kEogPIzhuGPXyFlxLuSkBOquKbasSKEmobihEMpz` | `BattleModule.AntiCheat.M`(Assembly-CSharp) | 局内反作弊系统（`ActorModule.M.ASys`），`OnJoinRoom(RpcJoinRoom)` 初始化、`OnLogicNodeUpdate` 逐帧、`HandleEvent` 处理事件，7 个方法 |
| `CheckField : Attribute` | **17093**，`[Usage(256)]`，`.ctor()` RVA `0x517890` | 标记「参与签名」的字段，自身无逻辑 |
| `CMNoUafMuMN…`（静态工具） | 同上 | `ComputeSign(key, MonoBehaviour)`（6 处引用）、`GetSignFields(Type)`（18 处引用）、`Encrypt/Decrypt(string,key)`、byte[] 版加解密、`…(HttpRequestMatchSummary)` 入口 |
| `AntiCheatingSetting` | **20986**，`GameMessages`(CommonLib) | 服务端下发的 16 个检测阈值 |
| `LMNAEvents_ModifyAntiCheatSettings` | 19816 | 四份 JSON 运行时热改 |
| `LMNAHashCalculateUtil` | **20809**，静态类，CommonLib | `Time33(string)` RVA `0x2D6C8F0`；`CalcTableHash(hash, index)` 逐张滚入；`CalcAllTablesHashImmediatly()`（全文仅 1 处）；`TableCount` / `VerifyInterval` 为 property |
| `AHashVerifyMgr` | 36889，`HashVerifyModule.A`(AThread.dll) | 服务端侧房间逻辑节点，`OnHashCalcSwitch(bool)`、`OnLogicNodeUpdate`，双端对账 |
| `HttpRequestAntiCheatReport { data }` | GameMessages | 上报通道（data 为打包串） |
| `RpcNotifyCheating{roleIDs, reasons}` / `LMNEvent_RPCNotifyCheating{m_NumID, m_Reason}` | LightNet / RPCModule.LMN.Events | 房间内公示「谁因何被判」 |
| `HttpRequestQueryCheating` / `HttpResponseQueryCheating{roleIDs, reasons}` | GameMessages | 查作弊名单与原因 |
| `HttpRequestSummaryVerify{HttpResponseSummaryVerify[]}` | GameMessages | 结算后一次性批量复核 |
| ACE 三件套 | `HttpRequestAceServer`(15391) / `HttpResponseAceServer{ip,port,account,authKey,authExpire}`(15392)；`CmdAceLogin{accountType,account,platID,roleID,authKey,authExpire}`(15255)；`CmdAceReportData{byte[] data}`(15254) / `CmdAceLogout`(15256) | 向业务服取 ACE 地址与临时凭证 → 持凭证登 ACE → 整包上报不透明 `data` |
| `CmdCheatBlacklist` | 15967 | 拉作弊黑名单 |
| CrashSight（`Gbspy.dll`） | 非 IL2CPP，AppId `4b7935a0c1` | 崩溃/异常采集，旁路数据源 |

**第一道：16 个检测阈值，逐项对上偏移**。`AntiCheatingSetting`(20986) 的 16 个字段及其偏移已全部核对【事实，证据包 §D.3】：

| 类别 | 字段（偏移） |
|---|---|
| 攻击距离（4） | `projectileDistance 0x8` / `grenadeDistance 0xC` / `medkitDistance 0x10` / `saberDistance 0x14` |
| 射速与弹匣（4） | `fireCooldownTime 0x18` / `magazineRemainedThreshold 0x1C` / `magazineAddThreshold 0x24` / `magazineRemainedMax 0x28` |
| 使用距离（2） | `useDistanceThreshold 0x20` / `addUsingTimeThreshold 0x44` |
| 结算时序（1） | `summaryRemainTimeThreshold 0x2C` |
| 视野（1） | `clairvoyanceThreshold 0x30` |
| 时长与同步（4） | `queryPlayGameTime 0x34` / `checkSynGameTime 0x38` / `checkQueryPlayGameTime 0x3C` / `checkLocalFinalDead 0x40` |

归纳为「距离 / 射速弹匣 / 时长同步 / 视野 / 结算时序」五类，可作为 FPS/TPS 类检测项分类学的样本。**配套 `jsonAntiCheatReasonWeight`（各项权重）与 `jsonAntiCheatRpcCallThreshold`（RPC 调用阈值）说明判定是打分制**——各项累计加权后由服务端决定处置，不是单点触发即封。【推断，字段名语义明确】

**这里有一条本次发现的、跨项目最硬的闭环证据**。SR_DMM `src/dll/dm_feature.cpp:1493-1504` 的 `UsingScaleFromAntiCheat()`：

```cpp
static int UsingScaleFromAntiCheat() {
    if (!g_shm || !g_shm->cmd.antiCheatValid) return 2;
    int t = (int)g_shm->cmd.antiCheatX100[15];   // 第 16 项 = 0x44
    if (t <= 0) return 2;
    int s = 1 + t / 100;
    if (s < 1) s = 1;
    if (s > 3) s = 3;
    return s;
}
```

**`antiCheatX100[15]` 的注释「第 16 项 = 0x44」与 dump 中第 16 个字段 `addUsingTimeThreshold // 0x44` 精确吻合**；`src/core/offsets.tsv` 也逐项登记了这 16 个偏移。这证明工具作者确实是拿这份权威 dump 反推「安全倍率」的：读出服务端下发的使用耗时增量阈值，换算成倍率，再钳在 1~3 的区间。**这条证据同时暴露了工具自身的定位问题**——它把检测阈值当成调参输入，用 `[1,3]` 的硬钳位去「猜」服务端的容忍边界，这在打分制 + 阈值可热更的架构下必然是滞后的、且天然带有规避检测的性质。**这是「README 自我定位与代码实然之间张力」的最具体一例**（详见 §十）。【事实（跨文件对照）+ 推断（机理与定性）】

**第二道：结算字段级签名，但覆盖范围不可核对**。`HttpRequestMatchSummary`(11500，`[MessageID(30104)]`) 带 `string sign`（全文 21 处 `sign` 字段），字段含 `giveUpGame 0xF3`、`useVaultSeconds 0xF4`、`attackPoint 0x110`、`livePoint 0x120`、`thiefFinalDiedCount 0x130` 等约 35 个；`SummaryModule.M.HttpRequestMatchSummaryBase<T>` 与 `HttpRequestMatchSummaryExtra` 都有 `sign` + `ComputeSign(string key)` + `GetSignFields(Type)`。**签名 key 在 dump 里看不到常量，只能来自服务端下发**，服务端用同一 key 复算 → 改结算数值而不重算签名会在服务端暴露。签名对象是「带 `[CheckField]` 的字段集合」经 `Encrypt(input, key)` 生成，另有 byte[] 版本说明还会对二进制段签名。【事实（类型/方法/字段存在）+ 推断（流程）】

**但必须严格标注不可核对项**：**`[CheckField]` 在整份 dump.cs 中只出现 1 次**（第 39,596 行，即特性类自身声明处）。虽然特性类存在（17093）、`GetSignFields(Type)` 有 18 处引用、`ComputeSign` 有 6 处、`sign` 字段 21 处、`Encrypt/Decrypt` 存在，**但「哪些字段被 `[CheckField]` 标注」无法从 dump 枚举**——因为 Il2CppDumper 对无参自定义标记特性的实例基本不输出（见 §三的特性输出分布实测）。**因此「签名覆盖字段集合」是【不可核对】项，不能写成已确认，也不能从「只出现 1 次」反推「只签 1 个字段」。**【**修正二手文档**——`反作弊分析.md` 开头「无特性标注」的绝对说法不成立，dump 确实输出了 `[MessageID]`/`[CSEventID]`/`[Usage]`/`[Serializable]` 等带参特性；但其结论方向（签名覆盖范围不明）反而因此更稳固】

**第三道：配置表结构化哈希 + 服务端对偶复算，这是最硬的一层**。`LMNAHashCalculateUtil`(20809) 的 `Time33(string)` RVA `0x2D6C8F0`，配 `CalcValueHash` 按类型分派（double/float/sbyte/byte/short/ushort/int/uint/long/ulong 及数组、枚举、枚举数组），即**结构化字段级哈希，不是文件哈希**——这让它能定位到具体表、具体字段。`CalcTableHash(hash, index)` 逐张滚入，`CalcAllTablesHashImmediatly()` 全文仅 1 处。`AHashVerifyMgr`(36889) 在 A 线程服务端侧同构运行，`OnHashCalcSwitch(bool)` 控开关。上报走 `LMNAEvent_PeriodicReportEvent{m_HashResult, m_Version}` + `HashCalcResult`/`HashCalcSwitch` 事件，`VerifyInterval` 给周期。【事实】

**具名表是 9 张，不是 10 张**。`反作弊分析.md` §五说「`TableCount` 张」并暗示 10 张，但只列了 9 个名字。本次在权威版中逐一核对，**9 个名字全部出现**（出现次数：`BuffTable` 14、`CardGrowthTable` 8、`InGameStoreTable` 95、`ShapeShiftTable` 5、`WeaponTable` 4、`SkillTable` 11、`TalentTable` 3、`InGameCoinRewardTable` 3、`CharacterTable` 84）。而 `TableCount` 是 **property**（值需方法体才能得知）。**准确表述是「9 张具名 + 1 个 `TableCount` 计数」**——第 10 张是否存在、叫什么，【不可核对】。【**修正二手文档**】

**这一层的意义**：即便客户端只改本地表（改伤害、改价格、改冷却），也会在周期上报里体现为哈希漂移，且服务端能独立算、不需要信任客户端。**这是四道机制里唯一「不需要客户端配合就能验证」的一道**，因此在证据学上也是最可靠的。【推断】

**第四道：ACE + 名单 + 旁路**。`CmdAceReportData{byte[] data}` 的 `data` 是不透明字节流，内容【不可核对】；`HttpResponseAceServer` 下发 `ip/port/account/authKey/authExpire`——**临时凭证 + 过期时间**是标准的第三方安全服务接入范式。`CmdCheatBlacklist`(15967) 拉名单。CrashSight（`Gbspy.dll`，AppId `4b7935a0c1`）作为旁路，`GameBabyConfig.dat`（185 B，两份同 MD5）是其配置，`pc.crashsight.qq.com` 是上报域。【事实，部分来自启动链路文档 §1】

**判定与处置链路（还原出的顺序）**：进入对局 `RpcJoinRoom`（带 `serverDeployVersion` / `serverCodeVersion` / `serverBuildContext` / `runtimePlayerInfos` / `m_SummarySysGameOver`）→ `ASys.OnJoinRoom` 合并服务端下发的 `AntiCheatingSetting` → 对局中 `OnLogicNodeUpdate` 逐帧采样、本地累计权重 → 结算 `HttpRequestMatchSummary` 带 `sign` 发出，服务端验签 + 复核 → 表数据周期哈希上报，`AHashVerifyMgr` 对账 → 服务端判罚后 `RpcNotifyCheating` / `LMNEvent_RPCNotifyCheating` 房间内公示，`HttpRequestQueryCheating` 可查，`CmdCloseConnection` 断连。两段式分工：**ACE（内核级采集）管外挂与注入，Dmm 房间服（业务层判定）管数值与协议异常**。【推断，链路各环节均有类型支撑，但时序为重构】

**强度评估与诚实的弱点标注**：判定位置全在服务端（强）；参数可热改 + 16 阈值（强，猜不到）；结算签名 + `SummaryVerify`（中强，仅覆盖标注字段）；配置表哈希（强，改表必留痕）；CrashSight 旁路（中）。**弱点方向必须如实写：权重与阈值对客户端是黑盒，且判定有延迟**——这意味着「能否被利用」取决于服务端策略，客户端无法自证清白，同样也无法预判边界。**这个「延迟 + 黑盒」的组合是本体系唯一的结构性特征，而它恰好也是为什么任何「本地倍率调参」的思路在长期都不可靠。**【推断】

---

## 八、加密与数据表示层：内存里不是 float，是密文加密钥索引

**`EncFloat`(37468) 的完整定义**（`DMM.EncryptionModule.dll`，Image 64，命名空间 `EncryptionModule.LMNA`，`struct`，实现 `IComparable<EncFloat>` / `IEquatable<EncFloat>`）【事实，dump.cs 第 1851723 行起】：

```csharp
public struct EncFloat : IComparable<EncFloat>, IEquatable<EncFloat> {
    public uint m_RawValue;   // 0x0
    public byte m_KeyIndex;   // 0x4
    public static readonly EncFloat Zero;   // 静态
    public static readonly EncFloat One;
    // 属性：Epsilon / MaxValue / MinValue / NaN / PositiveInfinity / NegativeInfinity，均 private float Dec { get; }
    // Enc(float) RVA 0x2F00B70 ；get_Dec() RVA 0x2F011C0
}
```

**同族四个加密类型连续排布**：`EncBool`(37467)、`EncFloat`(37468)、`EncInt`(37469)、`EncLong`(37470)，并各有 ZeroFormatter 的 `EncBoolFormatter`(37474) / `EncIntFormatter`(37476) 等序列化器。**这说明加密数值类型是被序列化层正式接纳的一等公民**，不是局部补丁。【事实】

**`KeyFactory`(37473) 是运行时密钥环的持有者**，四静态字段：`MaxKeyIndex`（readonly byte，`0x0`）、`s_Random`（readonly Random，`0x4`）、`s_ByteXorKey`（byte[]，`0x8`）、`s_IntXorKey`（int[]，`0xC`）；方法 `InitByteXorKey()` `0x2F0B4E0`、`InitIntXorKey()` `0x2F0B5D0`、`GetRandomIndex()` `0x2F0B390`、`GetByteKey(byte)` `0x2F0B0E0`、`GetShortKey(short)` `0x2F0B400`、`GetIntKey(int)` `0x2F0B160`、`GetLongKey(long)` `0x2F0B320`、`GetULongKey(ulong)` `0x2F0B470`、`private .cctor()` `0x2F0B750`。**`MaxKeyIndex` 与 `s_IntXorKey` 数组长度共同定义了密钥槽数量，`m_KeyIndex` 是槽下标。**【事实】

**解码机理已由反汇编确认，不是推断**。`docs/IL_NOTES.md` §3 直接反汇编 `EncFloat.Dec @ 0x2F011C0`，实测逻辑为：先查 `raw == 0` 且 `keyIndex == 0` 的快速路径（返回 0f）；否则取 `KeyFactory` 类的 static_fields（`[eax+0x5C]`）→ `s_IntXorKey`（`+0xC`）→ **越界检查** `cmp ecx, [eax+0xC]` → `key = keys[keyIndex]` → `bits = key ^ raw` → 按 float 解释返回。`Enc @ 0x2F00B70` 则是 `idx = idx + 1` 写回。**即「异或 + 密钥轮转」：`EncFloat` 每写一次就换一个密钥槽，同一个明文在不同时刻的密文不同。**【事实，反汇编级证据，可信度最高】

**这条机理的解释力很强，它回答了「为什么写这些字段需要运行时密钥环」**：要正确写出一个 `EncFloat`，你必须①知道当前 `m_KeyIndex` 轮转到哪一槽；②拿到该槽的 `s_IntXorKey[index]`；③按 `raw = floatBits ^ key` 写入并把 `m_KeyIndex` 递增取模。**密钥数组由 `InitIntXorKey()` 在运行期填充（且 `s_Random` 参与），不在磁盘上以常量形式存在**——dump 里看不到密钥值，这正是「dump 有偏移有 RVA 但没有数据」的典型边界。任何不经过游戏自身 `Enc()` 的裸写，都会在下一次 `Dec()` 时被按错误的 key 解出垃圾值。【事实 + 推断，机理已实证】

**`PlayerController`(172) 是整份 dump 最大的单类**：`public abstract class`，块 2,618 行（dump.cs 第 7661 行起），**279 字段 / 606 方法**（内存提取版记 282/607，极接近）。四个 Properties 槽位连续排布：`m_MovementProperties 0x9C` / `m_ViewProperties 0xA0` / `m_BattleProperties 0xA4` / `m_TalentProperties 0xA8`；另有 `m_VelocityCaculator 0x184`、`m_DamagableTarget 0x1AC`、`m_IsLocalPlayer 0x201`（**EncBool**）、`Inst 0x2C`。**四个槽位 4 字节等距连续，是很典型的「一组可整体替换的属性包」设计**——配合 `MovementProperties.Init/Clone/InitLogicData/InitVisualData` 这套方法族，说明属性包支持从 JSON 初始化与整包克隆。【事实】

`MovementProperties`(**161**，嵌套于 `PlayerController`) 的 8 个字段**全部是 `EncFloat`**：`speed 0x8` / `speedUpFactor 0x10` / `speedDownFactor 0x18` / `rotationFactor 0x20` / `jumpVelocity 0x28` / `jumpVariance 0x30` / `jumpInterval 0x38` / `dyingMove 0x40`——**步距 8 字节，正是 `EncFloat` 的 sizeof（uint + byte + 3 字节对齐）。**【事实，偏移算术自洽】

**同名类陷阱是本章最重要的操作结论**。顶层存在一个**完全不同**的 `MovementProperties`：**TypeDefIndex 11880**，命名空间 `Gameplay.Behavior.M`，`[Serializable]`，10 个字段**全是明文 float**：`m_MoveSpeed 0x8` / `m_MaxSpeedLimit 0xC` / `m_SpeedUpFactor 0x10` / `m_SpeedDownFactor 0x14` / `m_LowestSpeedGain 0x18` / `m_RotationLerpFactor 0x1C` / `m_JumpVelocity 0x20` / `m_JumpInterval 0x24` / `m_NearReachRange 0x28` / `m_FinalPathPointNearReachRange 0x2C`。**步距 4 字节（明文 float），字段数 10 而非 8，命名空间不同、用途不同（行为树移动节点参数 vs 玩家控制器属性包）。**【事实，本次逐行核对 dump.cs 第 7410 行与第 487741 行】

| 判别维度 | `PlayerController.MovementProperties` | `Gameplay.Behavior.M.MovementProperties` |
|---|---|---|
| TypeDefIndex | **161** | **11880** |
| dump.cs 行 | 7,410 附近 | 487,741 附近 |
| 字段数 / 步距 | 8 / **8 字节**（EncFloat） | 10 / **4 字节**（明文 float） |
| 类型 | 加密 | 明文 |
| 归属 | 玩家控制器属性包 | 行为树移动节点参数 |

**这精确印证了 `docs/FINDINGS.md` 的「顶层同名类是另一个类」与 `协议层与伤害链路.md` 的「血量是 EncFloat」。它的教训是通用的**：在 38,175 个类型、14,391 个无命名空间类型、2,902 个混淆名的库里，**任何按类名字符串做的查找（无论是人工 grep 还是自动化脚本）都会踩这个坑**；正确做法是 `命名空间 + TypeDefIndex + 父类型` 三元组定位。`服务端分析.md` 的「MovementProperties → 161」与 `dump_一手核验数据.json` 中该项 `一致: false`，**不是任何一方错了，而是同名歧义**——一手证据包已正确裁定。【**已修正/澄清**】

**顺带确认一处工程侧关心的方法归属**：`set_Health(float)`（dump.cs 第 128698/128701 行，配 `get_Health()`）**不在 `PlayerController` 内**（SR_DMM 主类抽取中「含 set_Health: 0」）。所以工具去 `m_DamagableTarget`(0x1AC) 指向的对象上找血量方法，路径方向是对的，但**该目标类的具体类型与偏移仍需另验**——【不可核对】，本报告不下结论。

---

## 九、启动、登录与渠道层：差别只是一个 `Channel=PC4400`

**这一章的主角是一次自我更正，必须先交代裁定**。`启动与登录链路.md` 的 §2–§7 层层推导出的结论是「直起卡在 `1.14.251.193:80` 热更接口、与登录态无关、做替代 launcher 属绕过账号鉴权、不做」；而 **§8（13:10 实测）直接推翻了这条链的核心**。【**已修正**】

**§8 的实测证据**（从 `game_log.txt` 直接读到游戏收到的完整命令行）：

```
init pc adpter cmdLine: ...\game1\dmmdzz.exe ID=4399OpenID,Key=4399OpenKey,PID=4399_0,PROCPARA=66666,Channel=PC4400
```

| 启动方式 | pfID / appId | 版本接口与 zgame 主机 | 结果 |
|---|---|---|---|
| 裸直起 | **0** / `com.bairimeng.dmmdzz.pc.0` | `update.version.brmyx.com/...pc.0` → **404**；`1.14.251.193/zgame` → **21 s 超时** | 卡初始化，**不弹登录框** |
| launcher / 带参数直起 | **36** / `com.bairimeng.dmmdzz.pc.36` | `...pc.36` → 正常；`dmm-pc-4399-core.brmyx.com/zgame` → 正常 | **进 SDK 登录**，日志出现 `_InnerLoginSuccess name:ℳ夜莺 role:120756487` |

**裁定：采用 §8，§2–§7 的中间结论作废。** 真正起作用的只有 `Channel=PC4400` 这一个参数；`ID` / `Key` / `PID` / `PROCPARA` 四个字段全是**占位值或魔数**（`4399OpenID` / `4399OpenKey` / `4399_0` / `66666` 是 launcher 二进制里的内置默认串，紧邻 `CLoginForeDialog` 与 `nologin_42.html`）；**登录态由 `PC4399SDK` 自己的 `cookies.dat` 维护，未登录时游戏自行弹出登录框，因此不需要任何凭据伪造。**【事实，实测日志 + 二进制字符串池】

**这条更正与 §五的 dump 证据严丝合缝**：`CmdHandshakeReq` 带 `PfID` 字段，握手期就校验渠道与版本。**`pfID=0` 与 `pfID=36` 不只是两个数字，它们把客户端指向两套不同的服务端地址**——裸直起之所以去打 `...pc.0` 和 `1.14.251.193`（一个 404、一个不可达），正是因为缺 `Channel` 参数导致渠道解析落到 0 号兜底分支。**dump 里的协议字段与实测里的网络行为在这一条上完全对齐**，这是本次分析中 dump→运行时互证最好的一例。【推断，双源支撑】

**连带修正我上一轮审查报告的一处判断**。`SR_DMM_全量代码审查报告.md` 第 109 行把 `LaunchAndInject():326` 构造的 `ID=4399OpenID,Key=4399OpenKey,PID=4399_0,PROCPARA=66666,Channel=PC4400` 列为「张力/待核」，评语是「至少是自行构造平台登录参数直起游戏」。**现在改为：该命令行与官方 launcher 实测参数完全一致，`ID/Key/PID/PROCPARA` 是占位与魔数、唯一有效的是渠道号 `Channel=PC4400`，不属于登录凭据伪造；原「张力/待核」标注撤销。** 但这条撤销**只解决「凭据」问题，不解决定位问题**——自行构造命令行拉起游戏并注入，仍与 README「不提供注入第三方进程」的声明构成张力，那部分张力独立存在（见 §十）。【**已修正**】

**单实例锁的排查是一份合格的排除法记录**。`启动与登录链路.md` §9 记录了第二个 `dmmdzz.exe` 约 4 秒后弹模态框「检测到游戏已经启动…」，点确定前进程自行退出、ExitCode = -1。逐项排除：**改进程名**（`dmtest.exe` + 硬链接 + `dmtest_Data` 联接）→ 仍拦；**完整复制整份游戏到 `game2`**（独立 3.74 GB + 独立数据目录）→ 仍拦；**复制 + 改名双管齐下** → 仍拦；**改存活实例窗口标题**为 `zzz_test` → 仍拦；**检查监听端口** → 无固定监听，仅两条临时端口出站（12062、5463）；**查 LocalLow / LocalAppData\Temp 锁文件** → 无 `.lock`/`.mutex`/`.pid`；**PlayerPrefs 注册表前后对比** → 无 `Running`/`Lock`/`Pid` 标记；**在 `exe`/`GameAssembly.dll`/`brms.dll`/`Gbspy.dll`/`UnityPlayer.dll`/`global-metadata.dat` 中搜提示文案（UTF-8 与 UTF-16）** → 全部 0 命中；**32 位内存扫描存活实例** → 未命中，只在失败分支生成。【事实，实测记录】

**结论**：单实例限制由客户端主动实现，判据是**本机全局的内核对象级锁**，与进程名、安装路径、文件实体、窗口标题、注册表、锁文件全部无关；提示文案不在明文段，疑似运行期解密或走加密配置；锁对象名未定位，大概率由保护模块（`brms.dll` / `Gbspy.dll`）在运行期创建。**在不修改客户端的前提下，同一台机器只会有一个实例能进到登录流程。**【推断，排除法充分但锁对象本身【不可核对】】

**二进制分工（客观陈述）**：`hide_pc_launcher.exe`（3,960,168 B，4399 启动器/更新器，manifest `highestAvailable`，代号 snake）、`DmmdzzLoader.exe`（4,970,344 B，加载器）、`dmmdzz.exe`（672,016 B，Unity 本体，manifest `asInvoker`）、`brms.dll`（18,486,544 B，渠道 SDK 原生层 `BRMSDKSocket`）、`dmmdzz_pc_webview.exe` / `_7k.exe`（1.7 MB ×2，QQ 小游戏 / 7k7k 渠道网页宿主，内含 `minigame.qq.com/...appid=1106537358`，**不是 4399 登录窗**）、`port_scan.exe`（7,133,968 B，Go 写的端口扫描器，满是 Go runtime 符号）、`GameBabyConfig.dat`（185 B ×2 同 MD5，CrashSight 配置）。【事实】

**渠道域名与热更接口**：`update.ss.igreatdream.com/hide_pc/release/4400/…`、`dmm-pc-4399-core.brmyx.com`、`update.version.brmyx.com/get_verion_control_xml_string.xml`、`1.14.251.193`（ ICMP 可达但 80/443/8080 全超时，`tracert` 走到 `100.112.80.1 → 111.11.74.165` 运营商骨干后全丢；同时段 `update.ss.igreatdream.com` HTTP 200、`update.version.brmyx.com` HTTP 404，**证明本机网络与 DNS 正常，拦截发生在运营商侧之后**）。`HybridCLRVersionUpdateMgr._HttpPost >>> http://1.14.251.193/zgame/?m=snake&a=snake_require` 是卡点所在。【事实】

**这里必须记录一条方法论教训**：§2 的「卡热更接口」结论**在它自己的证据范围内是正确的**（日志确实显示超时），它的错误在于**把「我这条路径卡在这里」推广成「换任何启动方式都绕不过这一步」**——而 §8 证明换一个渠道参数就通了。**通用教训：从单一失败路径推导「不可能」，必须先把该路径的输入参数空间穷举完；否则结论只是在描述那一次运行。**【推断，方法论】

---

## 十、dump → 工程映射层：dump 不是研究材料，是编译期契约

**这是本次分析价值最高的一层，因为它把「读 dump」变成「dump 被谁消费、怎么消费、消费错了会怎样」。**

**闭环的第一环是出处声明**。`SR_DMM/src/core/dm_offsets_generated.h` 第 2 行原文：`// 源: il2cpp_out/dump.cs（Il2CppDumper v6.7.46 / metadata v31）`。**工程自己声明了它的真值来源就是这份权威 dump**，与用户手上的是同一份（不是内存提取版）。这解释了为什么 35 项字段偏移与 11 个方法 RVA 能逐项命中。【事实】

**第二环是中间真值表 `offsets.tsv`**。46 行数据 = **35 条 FIELD + 11 条 METHOD**，四列 `kind / type / member / offset_or_rva`。分布：`PlayerController` 8 条（`Inst 0x2C`、`m_MovementProperties 0x9C`、`m_ViewProperties 0xA0`、`m_BattleProperties 0xA4`、`m_TalentProperties 0xA8`、`m_IsLocalPlayer 0x201`、`m_DamagableTarget 0x1AC`、`m_VelocityCaculator 0x184`）；`PlayerController.MovementProperties` 8 条（0x8…0x40）；`PlayerController.BattleProperties` 6 条（`life 0x10`、`maxLife 0x18`、`radius 0x20`、`extraDamagableMaxLifeLimit 0x24`、`rebornSpeed 0x2C`、`ingameStoreColdDownSpeedUp 0x30`）；`PlayerController.ViewProperties` 4 条；`KeyFactory` 4 条；`AntiCheatingSetting` **16 条**（0x8…0x44）；METHOD 11 条（`EncFloat get_Dec 0x2F011C0` / `Enc 0x2F00B70`；`EncInt get_Dec 0x2F05610` / `Enc 0x2F05040`；`EncBool get_Dec 0x2F00680` / `Enc 0x2F00250`；`KeyFactory InitIntXorKey 0x2F0B5D0`；`PlayerController get_Num 0x1DBBDE0`；`ASys OnLogicNodeUpdate 0x1F0FD30` / `HandleEvent 0x1F0F930`）。**11/11 RVA 与 35/35 偏移全部在权威版 dump.cs 原文中存在**（一手证据包 §F 逐项核过）。【事实】

**第三环是三层防线，这是工程侧最值得学习的设计**【事实，代码原文】：

1. **`static_assert` 编译期对账**（`dm_enc.h:246-263`，共 14 条）。例如 `static_assert(dmgen::OFF_PLAYERCONTROLLER__M_MOVEMENTPROPERTIES == dm::off::PC_MOVEMENT, "MovementProperties 漂移");`、`static_assert(dm::off::MOV_JUMP_INTERVAL == 0x38, "m_JumpInterval drift");`、`static_assert(dmgen::OFF_KEYFACTORY__S_INTXORKEY == dm::off::KF_INT_KEYS, "s_IntXorKey 漂移");`。注释写得非常清楚：「手写偏移必须与 dump.cs 生成值一致，否则直接编不过……任何一次编译都会检查，改错直接编不过是比回归更早的拦截」。**更进一步的 `DMM_RANGE_CHECK` 宏把功能表的取值约束也做成编译期断言**（`static_assert((lo) <= (def) && (def) <= (hi), #id " 的默认值不在 [lo,hi] 内");`），注释理由是「比运行时被限幅悄悄改掉更容易发现」。
2. **`DmmLayoutHash()` 运行期校验**（`dm_shared.h:167`，在 `dm_bridge.cpp:38` 与 `SR_DMM.cpp:391` 两处比对 `mine`）。这是防「dump 与当前进程不一致」的第二道——编译期一致不代表运行期这个二进制就是那份 dump 对应的二进制。
3. **`/WX` 警告即错误**（build 层），把任何隐式收窄、符号比较都变成硬失败。

**「把外部元数据变成编译期契约」这三层是 dump 消费的范本**：dump 里的数字一旦被 `static_assert` 钉住，游戏更新导致偏移漂移时，工程会**在编译期就炸掉**，而不是在运行时写出错误的内存地址。这个思路可直接迁移到任何「外部结构描述 → 本地代码」的场景（协议表、配置 schema、ABI 描述）。【推断，评价】

**第四环是 RVA 兜底调用**。`RVA_PC_JUMP = 0x1DA37D0`（`PlayerController.Jump()`）在 `dm_host.cpp:354` 通过 `CallByRva((DWORD)dm::off::RVA_PC_JUMP, (void*)inst)` 调用。**当 `FindMethod` 按名字找不到时用 RVA 直调作为兜底**——这正好对应 §一讲的「RVA 是稳定坐标，名字会被混淆」：类型名可以变成 41 字符随机串，RVA 在同一个二进制里不变。【事实 + 推断】

**第五环是一处真实的 dump↔工程错配，必须写清楚**。dump.cs 第 8775 行的真实签名是：

```csharp
public int AddCoin(int reason, float random01, int overrideCoin = 0, float ratio = 0, Transform start, bool startInUI = False) { }
```

**六个参数**。而 `dm_host.cpp:269-286` 的 `DoAddCoin`：

```cpp
void* m = k ? il2::FindMethod(k, "AddCoin", 5) : nullptr;
if (!m) { m = k ? il2::FindMethod(k, "AddCoin", -1) : nullptr; }   // 参数个数不对时不校验个数再试一次
...
void* params[5] = { &reason, &rnd, &amount, &ratio, &star };
il2::Invoke(m, (void*)inst, params, err, sizeof(err));
```

**它先按 5 参查找，失败再用 `-1`（不校验个数）兜底，然后只压 5 个参数。** 后果分两种情形：① 若 `FindMethod(k,"AddCoin",5)` 按「精确参数个数」匹配，则**必然找不到**（dump 里 `PlayerController` 的 `AddCoin` 只有 6 参这一个定义，本次全文件检索确认 `AddCoin` 的方法定义仅此一处 + `SubCoin(int coin,int reason,int cardId)` 三参 + 无关的其他类型方法），走到 `-1` 兜底才拿到方法；② 若 `-1` 兜底拿到的是那个 6 参方法而 `Invoke` 只压 5 个参数，**第 6 个形参 `startInUI` 读到的是栈上的残留值**——`bool` 类型，非预期值会导致走进 UI 分支或判定异常。【事实（两侧代码与签名）+ 推断（后果，未实测）】

**必须严格限定**：这是**代码审查层面的静态错配**，本报告**不声称已在运行时观测到故障**——日志里是否真出现「ERR 未找到 AddCoin」或调用异常，需要实机日志才能确认，【不可核对】。但错配本身是确定的：`offsets.tsv` 与 `dm_enc.h` 那套「dump 真值钉死」的严谨，**没有延伸到方法签名这一维**——工程钉住了字段偏移与 RVA，却没有钉住参数个数与类型。这是一个真实的方法论缺口，也是本次分析中「dump→工程映射」最值得记录的一条教训。**修法方向（不作实施建议）：把方法签名也纳入 `offsets.tsv` 式的生成清单，或至少让 `FindMethod` 的参数个数断言进入 `static_assert` 体系。**【推断】

**顺带一条同源观察**：`SubCoin(int coin, int reason, int cardId)` 是 3 参，与 `AddCoin` 的 6 参不成对；而服务端侧 `LMNEvent_RPCAddCoin.CreateMsg(int reason, float random01, int overrideCoin, float ratio)` 是 4 参。**客户端方法签名、服务端事件工厂、工具调用三处的参数形态各不相同**，说明这条链路在三个位置被独立演化过，是最容易出错的地方。【事实】

**第六环：README 自我定位与代码实然的张力，用 dump 证据来定性**。

README 的定位声明很明确：只读一侧用于「状态显示（生命/速度/雾距）、字段表导出、il2cpp 方法清单、BRMS 导入探测、偏移对账」，「只读自检不写任何内存」；禁止清单写「不写服务端权威字段（生命/金币/结算），不进功能表、不进扫描候选」；§九写「项目不提供任何规避检测、注入第三方进程或规避授权的实现方案」。

但代码实然有三处越出：① **`LaunchAndInject` 自行构造命令行拉起游戏并注入**（`SR_DMM.cpp:318-383`）——按 §九的更正，参数本身不构成凭据伪造，但「注入第三方进程」这一动作与声明直接冲突；② **`UsingScaleFromAntiCheat()` 读取服务端下发的反作弊阈值反推「安全倍率」并钳在 1~3**（`dm_feature.cpp:1493-1504`）——把检测阈值当调参输入，性质上就是围绕检测边界做适配；③ **`docs/analysis/` 四份文档对反作弊体系与协议权威性的完整梳理**，其中 `协议层与伤害链路.md` 含「伪造扣血可行性」专章（虽已自标历史归档、不作为行动依据）。我上一轮审查报告把这三点并列为「张力」，本次用 dump 证据可以给出更精确的定性：**②是最实质的一条**——因为 §七已证明判定是打分制、阈值可热更、且有 15+ 个独立检测维度与表哈希对账，**任何基于单一阈值反推的「安全倍率」在结构上都是滞后的近似，它的存在本身就说明代码在做检测规避适配，而非纯粹的只读观测**。【推断，定性基于 dump 架构事实】

**最后，用 dump 证据正面回答「为什么 `AddCoin` / `set_Health` / `GameOver` / 锁血这类操作在服务端权威架构下本质上只能是本地表现」**：① 91 个上行 Cmd 中没有伤害、金币、死亡的动词，服务端不存在「客户端说加钱我就加」的处理路径；② 金币与伤害都是 `eLMNRPCModuleEvents` 1002/1003/1005 段的**服务端下发事件**，客户端收到的是结果；③ `BattleProperties.life/maxLife` 是 `EncFloat`，写入需运行时密钥环，且下一次服务端 `RPCApplyDamage` 会直接覆盖；④ `RPCReborn` 带 `m_RebornPos`，复活点服务端定；⑤ 表数值有 Time33 结构化哈希周期对账，改表必留痕；⑥ 结算带 `sign` 验签 + `SummaryVerify` 批量复核。**因此这类操作最多能让本机画面上数字好看一瞬，随即被下一次服务端下发覆盖，同时向服务端贡献一个「本地状态与权威状态不一致」的异常信号（`checkLocalFinalDead` 正是这一类校验的开关）。SR_DMM `FEATURE_AUTHORITY.md` 自己的分类也承认这一点：现实现的 26 项全部落在「客户端权威」与「客户端数值+服务端校验」两类，C 类（服务端权威）明确标为「不建议实现」。**【推断，六条证据均为字段级事实】

---

## 十一、方法论与可信度层：从 dump 能读什么，不能读什么

**能读（【事实】级，可回到行号复核）**：类型全名与继承链；字段类型、名称、实例偏移；枚举成员与**数值**；方法的名称、形参表（含默认值与参数名）、返回值、虚/覆写/抽象标记、Slot 号；RVA/Offset/VA 三列；Image 归属与类型表起点；命名空间；**带参特性及其参数值**（`[MessageID(30104)]`、`[CSEventID(1005, False)]`、`[Usage(256)]`、`[Serializable]`）；泛型约束；接口实现清单；编译器生成的 `<>c` / `k__BackingField` / `<>9__N_M` 等内部类与缓存字段（这些反而能反推出 LINQ/闭包/lambda 的使用位置）。

**不能读**：任何方法体逻辑；字符串常量（`dump分析报告.md` 自己也承认）；`property` 的默认值（`TableCount`、`VerifyInterval` 的值）；无参自定义特性的**实例标注**（`[CheckField]` 只出现 1 次就是这个机制的后果）；密钥数组的运行期内容；服务端调度与判罚代码（`localServer` 之外没有 `SvrRoomMgr` 之类）；泛型实例化后的具体类型集合。

**RVA 复用是判断「值不值得反汇编」的量化闸门**。§一的表已经给出：14,467 次复用集中在 8 个桩上，占全部 RVA 注释的 4.3%。**推论**：如果某个方法的 RVA 落在这些高频桩上，反汇编它毫无信息量（`return false`）；反之，**独立 RVA 才是「这里有真实逻辑」的信号**。§六发现 `IsForbidClientSend` 的 15 个 override 各有独立 RVA，正是用这条闸门筛出来的——**「独立 RVA」把一个原本「不可核对」的问题变成了「已定位 15 个候选点」，这是本次分析在方法论上最有价值的一次推进。** 下一步若要确认返回值，只需反汇编这 15 个地址（各几字节），成本极低；但那已进入「读行为」范畴，本报告不做。【推断，方法可复用】

**`docs/IL_NOTES.md` 的实测局限必须原样保留，它是可信度的锚**。该文档给出三条硬观测：① 反编译 `PlayerController` **仅约 11 KB，且无 speed 相关引用**（说明方法体不完整）；② `EncFloat` / `EncInt` / `EncBool` **在重建的 7 个 DLL（55 MB）中查不到**（因 struct 行缺失，TypeDef 由 dump.cs 反推重建）；③ 部分方法体报 `Unknown opcode 0xAF` / `ldarg out-of-bounds`。**结论是「反汇编（GameAssembly.dll）可信；重建 IL 只部分可用，且必须逐个方法确认是否完整，报错方法一律不采信」。** 这与 §一的 RVA 复用量化完全同向：**重建 IL 的天花板由 dump 的信息量决定，不是由工具决定的。**【事实，工程实测】

**「类型名混淆、成员明文」是可执行的映射思路**。既然 2,902 个类型名被替换成 41 字符随机串而成员名保持明文，那么可读性恢复的正确顺序是：① **先用明文字段名 + 字段偏移 + 方法 Slot 号建指纹**，把混淆类与已知语义对上（例如「有 `speed`/`jumpVelocity`/`jumpInterval` 8 个 EncFloat 字段、被 `PlayerController` 在 `0x9C` 引用」→ 就是 `MovementProperties`）；② **用 `IGEventListener` + `OnLogicNodeUpdate` + 具体事件参数类型做交叉约束**（每个混淆的私有处理器方法的唯一参数类型就是它处理的事件，这是一条极强的语义锚）；③ **用 `eLMNRPCModuleEvents` 的 ID 段反查**（`[CSEventID(1005,…)]` → `ApplyDamage`）；④ 最后才是按 RVA 反汇编确认。**这条路径的每一步都只依赖 dump 里已有的【事实】级信息，不需要猜测。**【推断，方法论】

**继续研究的合规路径（明确推荐）**：在**自建/单机环境**用自建工程复刻 `Time33 + CalcValueHash` 的结构化字段级哈希流程，对照「文件哈希 vs 字段级哈希」的定位能力差异，写成案例笔记；复刻「特性标注 + 反射收集字段 + 加密签名」这一典型的商业项目结算完整性模式，作为《游戏安全架构》「数据完整性校验」章节的配套样本；把 `AntiCheatingSetting` 的 16 项归纳为「距离/射速弹匣/时长同步/视野/结算时序」五类，作为 FPS/TPS 检测项分类学样本；用 `LocalServerMgr(roomId)` + `X2?Bridge` 在离线环境复现房间逻辑与帧同步推进。**这些路径的共同点是：不接触线上服务、不修改目标进程、不产出可执行的操作配方。**【推断，与 `反作弊分析.md` §八的 self-constraint 一致】

---

## 十二、研究边界与风险层

**可做的**：离线阅读与结构分析（本报告的全部内容）；自建/单机环境复刻签名与哈希流程；检测项分类学与架构案例笔记；协议与数据结构的类型学样本；以 `dump分析报告.md` / `服务端分析.md` 这类文档形式记录证据与推断的分层；对已开源或自研工程做 dump→代码的映射方法研究（如 §十的三层防线设计）。

**不做的**（本报告及后续研究一律不产出）：绕过检测的具体步骤、参数配方或工具；伪造、构造或重放协议包；修改目标进程内存或代码段；规避授权、账号鉴权或单实例限制的手段；任何可直接作用于线上环境的指令序列。用户材料自身的多处自我约束（`协议层与伤害链路.md` 顶部「不作为行动依据」、`反作弊分析.md`「不给如何绕过的操作细节」+「建议单机环境复刻」、SR_DMM README「不写服务端权威字段」「不提供任何规避检测、注入第三方进程或规避授权的实现方案」）与本报告口径一致，**本报告不越出这条线，也不把已有材料的自我约束当作可放宽的余地**。

**游戏用户协议与法域风险的客观提示**（不作法律定性）：对客户端程序做内存 dump、反汇编与签名/哈希机制的研究，通常涉及终端用户协议中的反向工程条款，不同法域对「互操作性目的的反编译」有不同程度的例外规定；对在线服务做未授权的协议交互可能触及计算机安全相关法规。**这些是客观存在的约束条件，本报告不对任何具体行为作合法性判断，只提示研究者自行核实适用条款与法域。**

**设备指纹与隐私的客观陈述**：工程侧存在硬件指纹采集模块（`src/license/fingerprint.cpp`、`fingerprint.pyw`、`lictool.pyw`，以及 `dm_hwid.cpp` 一类实现），采集项通常包括机器 GUID、SMBIOS UUID、磁盘序列号等设备标识。**此处仅作事实陈述**——这类标识属于个人设备关联信息，在任何分发、日志上传或第三方共享场景中都构成隐私面，需要明确的告知与最小化处理。本报告不涉及该模块的实现细节，也不评价其用途。

**一条容易被忽略的方法论风险**：本报告（及所依据的全部材料）对「服务端怎么判、怎么罚、权重如何分」的所有描述都是**从类型名与字段语义反推的【推断】**。dump 里没有服务端代码，包里也没有 `SvrRoomMgr` 之类的调度实现。**把这些推断当作「已确认的服务端行为」去设计任何对抗性方案，都会失败**——这不是道德劝告，是证据学结论：打分制 + 阈值热更 + 15 个独立检测维度 + 表哈希对账的组合，意味着客户端侧的局部观察永远无法闭合服务端策略空间。

---

## 十三、最终总结

### 最硬的八条结论

1. **版本辨识优先于一切分析**。用户手上的 `dump.cs` 是**权威磁盘版**（69,504,345 B / 1,872,604 行 / 字段偏移与 Image 索引齐全 / Il2CppDumper v6.7.46 + metadata v31），`dump分析报告.md` 描述的是**内存提取版**（76.2 MB / 1,093,144 行 / 字段偏移未写入）。类型总数 38,175 与 Image 123 一致说明同源，但规模口径差 78 万行、字段差 46,264。**工程侧 `dm_offsets_generated.h` 第 2 行自证了真值来源就是权威版，11 个 RVA + 35 个偏移全部命中。** 任何跨版本引用的数字都必须带版本标签。

2. **dump 的完整价值是「类型系统 + 内存布局 + 地址表」，不是「代码」**。338,407 条 RVA 注释只对应 283,791 个不同值，8 个编译器常量桩被 **14,467 个方法声明共用**（`0x5106E0` 6,262 次、`0x510860` 648 次），占全部注释的 4.3%。`docs/IL_NOTES.md` 的三条实测局限（PlayerController 反编译仅 11 KB 且无 speed 引用、EncFloat/EncInt/EncBool 在重建 DLL 中查不到、部分方法体报 Unknown opcode）与此完全同向。**重建 IL 的天花板由 dump 的信息量决定。**

3. **权威方向由协议面的不对称直接证明，不需要方法体**。91 个上行 `Cmd*` 对 339 个下行 RPC 事件（96 `Rpc*/RPC*` + 243 `LMNEvent_RPC*`），**且 91 个 Cmd 中不存在任何伤害、金币、死亡动词**；伤害被拆成 15 个按来源类型化的 RPC 变体，全部继承 `LMNEvent_RPCBase`(19865)；`RPCReborn` 带服务端指定的 `m_RebornPos`。**客户端在这套体系里是输入采样器与表现器，不是判定者。**

4. **`IsForbidClientSend` 的问题被推进了一格**。它的虚声明在 `CSEvent` 上、RVA 是通用 `return false` 桩 `0x510860`（该桩还被 `get_IsIgnoreQueue` 共用）；但本次逐条核对发现 **15 个具名子类 override，且每一处都有各自独立的 RVA，无一复用 `0x510860`**，且高度集中在 `Req*`/`Rsp*` 成对结构上（SetWeapon/RspSetWeapon、SetMagazine/RspSetMagazine、SpawnFire/RspSpawnFire）。**「是否存在覆盖」从「不可核对」升级为「已定位 15 个候选点」；「返回 true 还是 false」仍不可核对。** 同时 `[CSEventID]` 的 bool 是 `m_AutoSerialize`（538 例中 479 False / 59 True），**与禁发无关，误读会导致整套协议权限模型建错。**

5. **反作弊是四道独立机制，判定权全在服务端**：16 个阈值（`AntiCheatingSetting` 20986，偏移 0x8–0x44 全对上）+ 打分制权重热更；结算字段级签名（`sign` 21 处、`ComputeSign` 6 处、`GetSignFields` 18 处，key 不在客户端）；9 张具名表的 Time33 结构化字段级哈希 + `AHashVerifyMgr` 双端对账；ACE 三件套 + 黑名单 + CrashSight 旁路。**其中表哈希是唯一「不需要客户端配合就能验证」的一道，证据学上最可靠。** 但 `[CheckField]` 全文件只出现 1 次，**「签名覆盖哪些字段」是不可核对项**，既不能说覆盖了全部，也不能从「1 次」反推「只签 1 个」。

6. **加密数值类型的机理已被反汇编实证，不是推断**。`EncFloat`(37468) = `m_RawValue 0x0` + `m_KeyIndex 0x4`；`Dec @ 0x2F011C0` 的逻辑是 `bits = s_IntXorKey[keyIndex] ^ raw` 后按 float 解释，带越界检查与 `raw==0 && keyIndex==0` 快速路径；`Enc @ 0x2F00B70` 把 `keyIndex` 递增（轮转密钥槽）。`KeyFactory`(37473) 的 `s_IntXorKey` / `s_ByteXorKey` / `MaxKeyIndex` / `s_Random` 全在运行期填充，**磁盘上没有密钥常量**。这解释了「为什么写这些字段必须走游戏自己的 `Enc()`」——裸写会在下一次 `Dec()` 解出垃圾值。**同名类陷阱必须警惕**：`PlayerController.MovementProperties`(161，8 个 EncFloat，步距 8) 与 `Gameplay.Behavior.M.MovementProperties`(11880，10 个明文 float，步距 4) 是完全不同的两个类，按类名字符串查找必踩坑。

7. **启动链路的阻塞点被实测更正，且与 dump 的协议字段互证**。`启动与登录链路.md` §8（13:10 实测）推翻 §2–§7：真正差别只是 `Channel=PC4400`——裸直起 `pfID=0`、走 `...pc.0`（404）与 `1.14.251.193/zgame`（21 s 超时）；带参数直起 `pfID=36`、走 `dmm-pc-4399-core.brmyx.com`，正常进 SDK 登录。`ID/Key/PID/PROCPARA` 全是占位与魔数，**登录态由 `cookies.dat` 维护，不需要任何凭据伪造**。这与 `CmdHandshakeReq.PfID` 在握手期即校验渠道版本完全对齐。**连带撤销我上一轮审查报告第 109 行把 `LaunchAndInject` 参数列为「张力/待核」的判断**——参数性质已澄清（属渠道参数非登录凭据），但「注入第三方进程」与 README 声明的张力独立存在。单实例锁经九项排除法确认是内核对象级全局锁，与进程名/路径/窗口标题/注册表/锁文件全无关，锁对象名【不可核对】。

8. **dump→工程映射是本次最有价值的一层，且暴露了一处真实错配**。工程把 dump 变成**编译期契约**：`offsets.tsv`（35 FIELD + 11 METHOD）作中间真值 → `dm_enc.h:246-263` 的 14 条 `static_assert` 让偏移漂移直接编不过（连功能表的 `[lo,hi]` 默认值约束也做成编译期断言）→ `DmmLayoutHash()` 运行期二次校验 → `/WX` 警告即错误，共三层防线；RVA 兜底（`RVA_PC_JUMP = 0x1DA37D0`）应对类型名混淆。**但 `PlayerController.AddCoin` 的真实签名是 6 参**（`int reason, float random01, int overrideCoin=0, float ratio=0, Transform start, bool startInUI=False`），而 `dm_host.cpp:272-285` 用 `FindMethod(k,"AddCoin",5)` 找 5 参、失败退 `-1` 兜底并只压 5 个参数——**偏移与 RVA 被钉死了，方法签名的参数个数与类型却没有进入任何断言**，这是一处确定的静态错配（后果未实机验证，【不可核对】）。同理，`UsingScaleFromAntiCheat()` 读 `antiCheatX100[15]`（正是 `addUsingTimeThreshold 0x44`）反推「安全倍率」并钳在 1~3——**这条跨项目闭环既是 dump 被真实消费的最硬证据，也是「README 只读定位」与「代码实然做检测适配」之间张力最实质的一例。**

### 四象限总表

| 结论 | 分层 | 关键锚点 |
|---|---|---|
| 权威磁盘版 69,504,345 B / 1,872,604 行；123 Image；38,175 TypeDefIndex（class 30,498 / struct 2,775 / interface 885 / enum 4,009）；161,569 字段行；290,295 方法声明；338,407 条 RVA 注释 / 283,791 不同值；混淆 2,902 | **【事实】** | 证据包 §A/§B；逐行实测 |
| 两份 dump 不是同一份，数字不可混用 | **【事实】** | 证据包 §A；`dump分析报告.md` §一自称内存提取 |
| 27 个 `SvrRoomLogicNode` 子类；三个 `IThreadedLogicCore`（L 28076 / N 37516 / A 36883）；`eLogicCorePriority` N=999 / L=500 / **ServerRoomCore=500** / A=1；`eAppMode` Client=0/Server=1/Editing=2；`eSyncMode` FrameSync=0/StateSync=1；`eThreadIndex` M0 L1 N2 A3 R4 R1 5 R2 6；`eDMMGameThreadMode` 8 组合；`eConnectorType` 保留 BattleServer=2 | **【事实】** | 证据包 §C/§D；本次逐个核对 27 个子类 |
| 91 个 `Cmd*` 无伤害入口；15 个伤害 RPC 全继承 `LMNEvent_RPCBase`(19865)；`LMNEvent_RPCApplyDamage`(19879) 六字段 0x40–0x54；`eLMNRPCModuleEvents` AddCoin=1002/SubCoin=1003/ApplyDamage=1005；`eLMNAServerModuleEvents` 10 项 2071001…2071099；`eKickPlayerReason` ByBackendServer=0/ByDmmServer=1；`LMNAEvents_KickPlayer` 带 canReconnect；`LMNAEvents_ModifyAntiCheatSettings` 四份 JSON 热更 | **【事实】** | 证据包 §B.2/§D.2；本次实测枚举原文 |
| `AntiCheatingSetting`(20986) 16 字段偏移 0x8–0x44；`CheckField`=17093 全文件仅 1 处；`LMNAHashCalculateUtil`=20809，`Time33` RVA `0x2D6C8F0`；9 张具名表全部命中；`EncFloat`(37468) `m_RawValue 0x0`/`m_KeyIndex 0x4`，`Enc 0x2F00B70`/`Dec 0x2F011C0`；`KeyFactory`(37473) 四静态字段；`PlayerController`(172) 279 字段/606 方法，四 Properties 槽 `0x9C/A0/A4/A8`，`m_IsLocalPlayer 0x201` EncBool；**15 处 `IsForbidClientSend` override 各有独立 RVA** | **【事实】** | 证据包 §D/§E；本次逐条核对 |
| `AddCoin` 真实签名 6 参；`LMNEvent_RPCAddCoin.CreateMsg` 4 参；`SubCoin` 3 参；`offsets.tsv` 35+11 全命中；`dm_enc.h` 14 条 `static_assert`；`RVA_PC_JUMP=0x1DA37D0`；`antiCheatX100[15]` ↔ `addUsingTimeThreshold 0x44` | **【事实】** | dump.cs:8775 / 802714 / 8768；SR_DMM 各文件 |
| 发行包是纯客户端构建（调试与服务端分支被折叠）；服务端与客户端同源、一套 DLL 两种编译；判定是打分制且有延迟；客户端改数值只影响本地表现、会被下一次服务端下发覆盖；`X2?Bridge` 的 API 层区分跨线程/同线程是线程亲和性防护 | **【推断】** | `eAppMode`+`ServerRoomCore`+调试桩三条独立证据；协议不对称；`FEATURE_AUTHORITY.md` 自分类 |
| 按类名字符串查找会命中错误类型（同名类陷阱）；RVA 复用可当「值不值得反汇编」的量化闸门；「类型名混淆+成员明文」下应按「字段偏移+方法 Slot+事件参数类型」建指纹恢复可读性 | **【推断·方法论】** | §八对照表；§十一 |
| `[CheckField]` 覆盖的具体字段集合；签名 key 的来源；`TableCount` / `VerifyInterval` 的实际值；`IsForbidClientSend` 15 个 override 返回 true 还是 false；`m_LocalNum` 对账算法；`checkLocalFinalDead` 比对口径；服务端对非法包的处置；双模同步的切换条件；单实例锁的对象名；`CmdAceReportData.data` 的内容 | **【不可核对】** | dump 无方法体；服务端实现不在包内；文案运行期解密 |
| `CSEventID` 的 bool = 自动序列化，**不是** `IsForbidClientSend`；`IsForbidClientSend` 检查点不在 `0x510860` 单一桩上（有 15 处具名 override）；`BaseConnector.get_IsConnected()` 是 `0x6E9380` 而非 `0x510860`；Cmd 是 **91** 不是 93、下行是 **339** 不是 332；具名表是 **9 张 + 1 个 TableCount** 不是「10 张」；「初始化异常」与登录态**无关**，差别只是 `Channel=PC4400`，不需要凭据伪造；混淆 2,902 vs 3,266 是口径差；class 30,498 vs 37,290 是口径差 | **【已修正】** | 证据包 §E 七条 + 本次三项新增深化 |

### 按优先级排序的待验证清单

| 优先级 | 待验证项 | 需要什么证据才能升级为【事实】 |
|---|---|---|
| **P0** | `IsForbidClientSend` 的 15 个 override 各自返回 true 还是 false | 反汇编这 15 个独立 RVA（各几字节的常量返回）；这是唯一能判定「客户端禁发是否已在客户端侧生效」的证据 |
| **P0** | `[CheckField]` 覆盖的字段集合 | ① `GetSignFields(Type)` 的 RVA 反汇编（看它筛特性的条件）；② 或一个含该特性实例的完整 metadata 导出；③ 或服务端的验签实现 |
| **P0** | `PlayerController.AddCoin` 6 参错配的运行时后果 | 实机日志中 `DoAddCoin` 的 `err` 输出与 `BridgeLog` 记录；确认走的是 `FindMethod`-5 失败还是 `-1` 兜底，以及第 6 参 `startInUI` 的实际取值 |
| **P1** | `TableCount` 的真实值与第 10 张表是否存在 | `LMNAHashCalculateUtil.get_TableCount` 的方法体（RVA 反汇编）或服务端对偶实现 |
| **P1** | 服务端对非法/伪造包的处置策略（丢弃 / 计数 / 踢人 / 上报 ACE） | 服务端房间逻辑代码；或受控自建环境下的行为观测日志（不在线上做） |
| **P1** | `m_LocalNum` 的对账算法与 `checkLocalFinalDead` 的比对口径 | 服务端 `ASys` 对应处理方法体；或 `RpcNotifyCheating` 的 `m_Reason` 文本样本集（可作为黑盒探针，但不建议在线上触发） |
| **P1** | 双模同步（`FrameSync`/`StateSync`）的实际切换条件与并存范围 | `LMNADataMgr.CurSyncMode` 的写入点反汇编；不同玩法房间的实测日志 |
| **P2** | 签名 key 的来源与轮转策略 | `ComputeSign` / `Encrypt` 的方法体反汇编；握手或配置下发中携带 key 的字段确认 |
| **P2** | 单实例锁的内核对象名与创建者 | 内核对象枚举（受控环境）；或 `brms.dll`/`Gbspy.dll` 的字符串解密 |
| **P2** | `CmdAceReportData.data` 的字段构成 | ACE SDK 文档或受控环境下的结构分析；**不建议在线上做** |
| **P2** | 混淆类型名 → 语义的可读性映射表 | 按 §十一的四步指纹法离线构建；可用明文字段名 + 偏移 + Slot + 事件参数类型交叉约束，纯静态完成 |
| **P3** | HybridCLR 热更 DLL 中的方法体（可能比 GameAssembly 更完整） | 对 `StreamingAssets\HybridCLR` 的 CDPH 容器做解包与 IL 恢复——`docs/IL_NOTES.md` 已记录 7 个 DLL / 55 MB 可加载，但 `EncFloat` 等 struct 仍查不到，需逐方法验证完整性 |

---

## 证据索引表（关键结论 → 证据位置）

| 结论 | 一手证据位置 | 二手文档交叉 |
|---|---|---|
| 两份 dump 非同一份 | 证据包 §A；`dump_一手核验数据.json` → 规模 | `dump分析报告.md` §一/§七（自述内存提取、偏移未写入） |
| 38,175 / 123 / 161,569 / 290,295 / 338,407 | 证据包 §B | `dump分析报告.md` §一（口径不同） |
| RVA 复用 14,467 次 | 证据包 §B.3；`dump_一手核验数据2.json` → RVA.最常见RVA；本次补测 0x510850 / 0x2D66840 | `服务端分析.md` §3（严重低估）；`docs/IL_NOTES.md` §2 |
| 27 个 `SvrRoomLogicNode` 子类 | 本次 dump.cs  grep 逐条（27/27 命中） | `服务端分析.md` §二 |
| `eLogicCorePriority` 数值（ServerRoomCore=500） | 证据包 §D；`dump_一手核验数据2.json` → eLogicCorePriority | `服务端分析.md` §二（未给数值） |
| CSEvent 五字段 + 三虚属性 | dump.cs 第 869014–869050 行原文 | `协议层与伤害链路.md` §一关卡 1 |
| `CSEventID.m_AutoSerialize` | dump.cs 第 869085 行原文；538 例 479F/59T | **修正**二手文档的禁发读法 |
| 15 处 `IsForbidClientSend` override 独立 RVA | 本次逐条核对（17 处出现 = 1 虚 + 15 override + 1 重复） | 深化证据包 §E.2 |
| `[CheckField]` 仅 1 处 | 证据包 §E.3；`dump_一手核验数据3.json` → CheckField标注 | **修正**`反作弊分析.md` 开头「无特性标注」 |
| LightNet 打包特性类在、实例标注缺 | 本次实测：类定义 20760/20762/20799/20800/20801/20802/20806；`[FixedSizeString]`等 0 处、`[PackAsJsonString]` 29 处 | 收窄`服务端分析.md` §六、`协议层与伤害链路.md` §一关卡 4 |
| 91 Cmd / 96 Rpc / 243 LMNEvent_RPC | 证据包 §B.2 | **修正**`服务端分析.md` §七的 93 / 332 |
| 15 个伤害 RPC 变体全继承 RPCBase | 证据包 §D.2；`dump_一手核验数据2.json` → 15伤害RPC类定义 | `协议层与伤害链路.md` §一事实 2 |
| `eLMNAServerModuleEvents` 10 项 2071001…2071099 | dump.cs 第 800806 行原文 | `服务端分析.md` §六 |
| `AntiCheatingSetting` 16 字段偏移 | 证据包 §D.3；`offsets.tsv` 16 条 | `反作弊分析.md` §三（逐项对上） |
| 9 张具名表 + TableCount | 证据包 §E.6；`dump_一手核验数据2.json` → 表哈希清单核验（9 项计数） | **修正**`反作弊分析.md` §五「10 张」 |
| `EncFloat` / `KeyFactory` 偏移与 RVA | dump.cs 第 1851723 / 1853367 行原文 | `协议层与伤害链路.md` §一事实 3；`docs/IL_NOTES.md` §3 反汇编 |
| 同名类陷阱 161 vs 11880 | dump.cs 第 7410 / 487741 行原文；`dump_一手核验数据.json` 该项 `一致:false` | `docs/FINDINGS.md`；证据包 §C |
| `AddCoin` 6 参 vs 工程 5 参 | dump.cs 第 8775 行；`dm_host.cpp:269-286` | 证据包 §E.5 |
| offsets.tsv 35+11 全命中 / 14 条 static_assert | `dm_offsets_generated.h:2,65`；`dm_enc.h:246-263`；证据包 §F | 本报告 §十 |
| `UsingScaleFromAntiCheat` ↔ `addUsingTimeThreshold 0x44` | `dm_feature.cpp:1493-1504`；`offsets.tsv` | 证据包 §D.3 跨项目闭环 |
| `Channel=PC4400` 更正 | `启动与登录链路.md` §8 实测表 | **推翻**同文 §2–§7；连带修正`SR_DMM_全量代码审查报告.md` 第 109 行 |
| 单实例锁九项排除 | `启动与登录链路.md` §9 | — |
| BaseConnector.get_IsConnected = 0x6E9380 | 证据包 §B.3/§E.4 | **修正**`服务端分析.md` §3 |

## 术语 / TypeDefIndex 速查表

| 符号 | TypeDefIndex | 命名空间 / 程序集 | 一句话 |
|---|---|---|---|
| `PlayerController` | **172** | `<Global>` / Assembly-CSharp | 玩家主控，abstract，279 字段 / 606 方法，块 2,618 行（dump.cs:7661） |
| `PlayerController.MovementProperties` | **161** | 嵌套 | 8 个 **EncFloat**（0x8…0x40，步距 8） |
| `PlayerController.BattleProperties` | **162** | 嵌套 | life 0x10 / maxLife 0x18 / radius 0x20 / rebornSpeed 0x2C … |
| `PlayerController.ViewProperties` | **163** | 嵌套 | cameraHeight 0x8 / fogViewDistance 0x10 / damageShowTime 0x20 |
| `PlayerController.TalentProperties` | **164** | 嵌套 | 交互读条速度类 |
| `MovementProperties`（顶层，**同名陷阱**） | **11880** | `Gameplay.Behavior.M` | 10 个**明文 float**（0x8…0x2C，步距 4），行为树用 |
| `CheckField` | **17093** | `BattleModule.AntiCheat.M` | `[Usage(256)]`，签名标记特性，全文件仅出现 1 次 |
| `ASys`（混淆名 `kEogPI…`） | — | `BattleModule.AntiCheat.M` | 局内反作弊系统，`OnLogicNodeUpdate` `0x1F0FD30` / `HandleEvent` `0x1F0F930` |
| `HttpRequestMatchSummary` | **11500** | `GameMessages` | `[MessageID(30104)]`，约 35 字段 + `sign`，`giveUpGame 0xF3` |
| `eLMNAServerModuleEvents` | **19814** | `ServerModule.LMNA.Events` | 10 项，2071001…2071099 |
| `eKickPlayerReason` | **19815** | 同上 | ByBackendServer=0 / ByDmmServer=1 |
| `LMNAEvents_ModifyAntiCheatSettings` | **19816** | 同上 | 四份 JSON 热更（0x1C/0x20/0x24/0x28） |
| `LMNAEvents_KickPlayer` | **19817** | 同上 | roomId / roleId / reason / **canReconnect** |
| `eLMNRPCModuleEvents` | **19864** | `RPCModule.LMN` | AddCoin=1002 / SubCoin=1003 / ApplyDamage=1005 / Jump=1010 |
| `LMNEvent_RPCBase` | **19865** | `RPCModule.LMN.Events` | m_ViewId 0x30 / m_InstantiationId 0x34 / m_EntityId 0x38 / m_ViewPlayerUserId 0x3C |
| `LMNEvent_RPCAddCoin` / `RPCSubCoin` | **19876 / 19877** | 同上 | `CreateMsg(int reason, float random01, int overrideCoin, float ratio)` |
| `LMNEvent_RPCApplyDamage` | **19879** | 同上 | `[CSEventID(1005,False)]`；m_Damage 0x40 / m_NumID 0x44 / m_LocalNum 0x48 / m_Source 0x4C / m_Param 0x50 / m_ExtraInfo 0x54 |
| `CmdCheatBlacklist` | **15967** | `GameMessages` | 拉作弊黑名单 |
| `MessageID` | **20798** | — | `[UInt16 id]`；1,098 处实例，反射建表 |
| `LMNAHashCalculateUtil` | **20809** | `HashVerifyModule.LMNA` | `Time33` `0x2D6C8F0`；9 张具名表；`CalcAllTablesHashImmediatly` 仅 1 处 |
| `SvrRoomLogicNode` | **20862** | `GLogic.LMNA` | 27 个子类 = 引擎节点图 |
| `GLogicCoreThread` | **20864** | `GLogic` | `Thread mWorkingThread` + `IThreadedLogicCore` |
| `eDMMGameThreadMode` / `eThreadIndex` / `eLogicCorePriority` / `ePMGameNodeNameDefs` | **20854 / 20855 / 20858 / 20857** | `GLogic` | 8 组合 / M0..R2 / N999·L500·Server500·A1 / 5 节点名 |
| `BaseConnector` | **20606** | `NetModule.LMNA` | m_ConnectorType 0x60 / m_Ip 0x64 / m_Port 0x68；`get_IsConnected` = **0x6E9380** |
| `eConnectorType` | **20605** | `NetModule.LMNA` | Unknown0 / BattleClient1 / **BattleServer2** / LobbyClient3 |
| `AntiCheatingSetting` | **20986** | `GameMessages` | 16 阈值，偏移 0x8–0x44 |
| `CSEvent` / `UnreliableCSEvent` | **21157 / 21158** | `CustomSerializeEvent.LMNA.Events` | 5 字段 + 3 虚属性；子类只覆盖 IsReliable→`0x510850` |
| `CSEventID` / `CSEventRegister` | **21159 / 21161** | 同上 | `m_ID 0x8` / `m_AutoSerialize 0xC`；538 实例 |
| `RpcErrorCode` | **21117** | `LightNet` | `{UInt16 errorCode; bool critical}`，IsIgnoreQueue=true |
| `ServerBatchBlockHandler` / `ClientBatchBlockHandler` | **21122 / 37521** | `DmmNet` | 服务端合批 / 客户端拆分（+ m_StatFlow） |
| `CmdEvent` / `CmdSendSerializeReliable` | **21139 / 21149** | `DmmNet` | 两个透传通道（受 viewId / 身份 / eventCode 语义三重约束） |
| `LMNADataMgr` / `eAppMode` / `eSyncMode` | **21930 / 21932 / 21933** | `DataModule.LMNA` | 按 roomId 单例；Client0/Server1/Editing2；Frame0/State1 |
| `AHashVerifyMgr` | **36889** | `HashVerifyModule.A` / AThread.dll | 服务端侧对偶节点，`OnHashCalcSwitch` |
| `EncBool` / `EncFloat` / `EncInt` / `EncLong` | **37467 / 37468 / 37469 / 37470** | `EncryptionModule.LMNA` / DMM.EncryptionModule.dll (Image 64) | m_RawValue 0x0 + m_KeyIndex 0x4；Enc/Dec RVA 见 §八 |
| `KeyFactory` | **37473** | 同上 | MaxKeyIndex 0x0 / s_Random 0x4 / s_ByteXorKey 0x8 / s_IntXorKey 0xC |
| `HeartBeatPacemaker` | **37519** | `LocalServer`? / Image 122 区 | m_SRTT / m_IncludesKcpDelay |
| `LocalServerMgr` | **37523** | `LocalServer.N` | m_X2MBridge 0x64 / m_X2LBridge 0x68 / m_X2NBridge 0x6C；`.ctor(string roomId)` `0x45BB180` |
| `CmdHandshakeReq` / `Rsp` | **15292 / 15293** | `GameMessages` | 握手换 SecretKey，校验 ClientVersion + PfID |
| `CmdHttpRequestEncrypt` | **15290** | 同上 | HTTP 加密隧道 |
| `CmdAceReportData` / `CmdAceLogin` / `CmdAceLogout` | **15254 / 15255 / 15256** | 同上 | ACE 上报 / 登录 / 登出 |
| `HttpRequestAceServer` / `HttpResponseAceServer` | **15391 / 15392** | 同上 | 取 ACE 地址与临时凭证 |
| `RpcNotifyCheating` | — | `LightNet` | `{roleIDs, reasons}` 房间内公示 |

**附：三张图表与三份数据文件**（均在本报告同目录的 `dmmdzz_dump_assets/` 下；随交付的 `dmmdzz_dump_图表与数据.zip` 解压即得）

- `fig_1_rva_reuse.png` / `data_rva_reuse.csv`——8 个常量桩的复用规模
- `fig_2_two_dumps.png` / `data_two_dumps.csv`——两份 dump 的逐项规模对照
- `fig_3_protocol.png` / `data_protocol.csv`——协议面方向性与体量

## 引用来源

[1] `/data/inputs/dump.cs`（一手原件，69,504,345 B / 1,872,604 行，Il2CppDumper v6.7.46 / metadata v31）
> `// RVA: 0x2F011C0 Offset: 0x2EEE640 VA: 0x12F011C0`（EncFloat.get_Dec 三列坐标示例）

[2] `/data/workspace/dump_一手核验证据包.md`（三轮逐行一手核验结果，最高优先级事实源）
> 「本份是**权威磁盘版 dump**（有字段偏移、有 Image 索引），二手报告描述的是**内存提取版**」

[3] `/data/workspace/dump_一手核验数据.json`（机器可读核验数据一：规模、Image 列表、命名空间 Top20、40 项 TypeDefIndex 核对、67 项关键符号命中）

[4] `/data/workspace/dump_一手核验数据2.json`（机器可读核验数据二：RVA 复用 Top8、枚举原文、27 项 LocalServerMgr 段落、15 伤害 RPC、SR_DMM 偏移对账、表哈希计数）

[5] `/data/workspace/dump_一手核验数据3.json`（机器可读核验数据三：PlayerController 主类 279/606、CSEventID 分布 538=479F+59T、CheckField 出现 1 次、sign 21 处、ComputeSign 6 处、GetSignFields 18 处、11 项 RVA 闭环）

[6] `/data/inputs/dump分析报告.md`（二手：内存提取版规模、程序集、技术栈、混淆特征）
> 「文件体积 | 76.2 MB / 1,093,144 行」「字段偏移 | 未写入（fieldOffsets 表已定位，但含继承字段语义，避免误导）」

[7] `/data/inputs/服务端分析.md`（二手：M/L/N/A 线程架构、帧同步+状态同步、LightNet 协议面、服务端反作弊面）
> 「同一个 RVA 说明它们是同一个常量桩（`return false`），即**编译器已经把"服务端/调试"分支折叠掉了**」

[8] `/data/inputs/协议层与伤害链路.md`（二手，顶部自标历史归档、不作为行动依据）
> 「本文为内存版 dump 时代产物，部分结论已被权威 dump（il2cpp_out\dump.cs）修正；"伪造扣血可行性"章节仅为历史记录，**不作为行动依据**」

[9] `/data/inputs/反作弊分析.md`（二手：服务端权威 + CheckField 签名 + 表哈希对账 + 16 阈值 + ACE）
> 「依据：`dump.cs` 中的类型/字段/方法签名（无方法体、无特性标注、无字符串常量，因此只能做架构级还原，不给"如何绕过"的操作细节）」

[10] `/data/inputs/启动与登录链路.md`（二手：§8 为 13:10 实测更正，推翻 §2–§7 中间结论）
> 「`ID/Key/PID/PROCPARA` 四个字段都是占位/魔数，真正起作用的只有 `Channel`；登录态由 `PC4399SDK` 自己的 `cookies.dat` 维护……不需要任何凭据伪造」

[11] `/data/workspace/SR_DMM/src/core/dm_offsets_generated.h`（工程生成头，声明 dump 出处）
> `// 源: il2cpp_out/dump.cs（Il2CppDumper v6.7.46 / metadata v31）`

[12] `/data/workspace/SR_DMM/src/core/offsets.tsv`（中间真值表：35 FIELD + 11 METHOD）

[13] `/data/workspace/SR_DMM/src/core/dm_enc.h`（14 条 `static_assert` 编译期对账 + `DMM_RANGE_CHECK` 宏 + `RVA_PC_JUMP`）
> `static_assert(dmgen::OFF_PLAYERCONTROLLER__M_MOVEMENTPROPERTIES == dm::off::PC_MOVEMENT, "MovementProperties 漂移");`

[14] `/data/workspace/SR_DMM/src/dll/dm_host.cpp`（`DoAddCoin` 5 参错配、`DoActionImpl` 分发、`CallByRva(RVA_PC_JUMP)` 兜底）
> `void* m = k ? il2::FindMethod(k, "AddCoin", 5) : nullptr;`

[15] `/data/workspace/SR_DMM/src/dll/dm_feature.cpp`（`UsingScaleFromAntiCheat` 反推安全倍率并钳在 1~3）
> `int t = (int)g_shm->cmd.antiCheatX100[15];   // 第 16 项 = 0x44`

[16] `/data/workspace/SR_DMM/docs/IL_NOTES.md`（重建 IL 的三条实测局限 + EncFloat.Enc/Dec 反汇编）
> 「反编译 `PlayerController` | 仅约 11 KB，且 **无 speed 相关引用**（说明方法体不完整）」

[17] `/data/workspace/SR_DMM/docs/FEATURE_AUTHORITY.md`（客户端权威 / 服务端权威分类，承认 C 类「不建议实现」）
> 「现实现的 26 项**全部属于 A/B 两类**，没有 C 类。」

[18] `/data/workspace/SR_DMM/docs/FINDINGS.md`（同名类陷阱的记录）

[19] `/data/workspace/SR_DMM/README.md`（项目自我定位与禁止清单）
> 「不写服务端权威字段（生命 / 金币 / 结算），不进功能表、不进扫描候选」「项目不提供任何规避检测、注入第三方进程或规避授权的实现方案」

[20] `/data/workspace/SR_DMM_全量代码审查报告.md`（上一轮审查，第 109 行「张力/待核」判断由本报告 §九撤销）

[21] `dmmdzz_dump_assets/data_rva_reuse.csv`、`data_two_dumps.csv`、`data_protocol.csv` 及 `fig_1_rva_reuse.png`、`fig_2_two_dumps.png`、`fig_3_protocol.png`（本报告生成的数据与图表）

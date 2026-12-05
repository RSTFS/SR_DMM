# dump.cs 一手核验证据包（供深度分析引用）

**核验对象**：`/data/inputs/dump.cs`（用户以附件形式提供；前端显示「资源解析服务请求失败」，但沙盒内文件实际完整可读）
**核验方式**：Python 流式逐行解析 + 正则抽取原始段落，共三轮
**核验日期**：2026-12-04
**性质**：这是**一手证据**（直接读 dump 原文），与用户附带的 5 份 `.md` 衍生分析（二手）分开存放。凡本包与二手文档冲突，以本包为准，但需在报告中说明冲突原因。

---

## A. 文件本体与版本辨识（最重要的前提）

| 项 | 实测 | 二手文档说法 | 判定 |
|---|---|---|---|
| 文件大小 | 69,504,345 B（约 66.3 MiB） | `dump分析报告.md` 写 76.2 MB | **不是同一份 dump** |
| 总行数 | **1,872,604** | `dump分析报告.md` 写 1,093,144 | **不是同一份 dump** |
| 格式 | Il2CppDumper 标准输出：`// Image N: X.dll - 起始TypeIndex`、`// Namespace: X`、`// TypeDefIndex: N`、字段带 `// 0xNN` 偏移、方法带 `// RVA: ... Offset: ... VA: ...` | `dump分析报告.md` 自称「内存提取 v31 元数据 + 运行期 RVA + 运行期类型表，无 global-metadata.dat，字段偏移未写入」 | 本份是**权威磁盘版 dump**（有字段偏移、有 Image 索引），二手报告描述的是**内存提取版** |
| 程序集 Image 数 | **123**（Image 0..122，最后一个 `// Image 122: __Generated - 38170`） | 123 | 一致 |
| TypeDefIndex 条目 | **38,175**，最大值 **38,174** | 38,175 类型 | 一致 |
| 首行 Image 排序 | Image 0 = `Assembly-CSharp.dll`(0)、1 = `CommonLib.dll`(19266)、2 = `mscorlib.dll`(21951)…… | 前 12 程序集表 | 一致，且可推出 Assembly-CSharp 占 19,266 个类型 |

**交叉证据**：`/data/workspace/SR_DMM/src/core/dm_offsets_generated.h` 第 2 行原文：
```
// 源: il2cpp_out/dump.cs（Il2CppDumper v6.7.46 / metadata v31）
```
且该文件 35 项偏移、11 个方法 RVA **全部能在本份 dump.cs 原文中找到**（见 §F）。可确认：用户给的这份 dump.cs 就是 SR_DMM 工程生成偏移表的那一份权威 dump，5 份衍生文档中至少「权威 dump 修正内存版」的叙述（`docs/IL_NOTES.md`、`协议层与伤害链路.md` 顶部归档标注）与此吻合。

**结论**：报告必须区分三层证据——① 本份权威 dump 的字段/偏移/RVA/TypeDefIndex（可逐行核对）；② 二手文档基于签名做的架构推断（无方法体，不可直读）；③ 二手文档自标「历史归档/不作为行动依据」的内容。

---

## B. 规模统计（逐行实测）

| 指标 | 实测值 | `dump分析报告.md` 说法 | 差异说明 |
|---|---|---|---|
| 总行数 | 1,872,604 | 1,093,144 | 两份 dump |
| Image（程序集） | 123 | 123 | ✓ |
| TypeDefIndex 条目 | 38,175 | 38,175（class 37,290 / interface 885 / enum 4,010） | 总数 ✓ |
| └ class | **30,498** | 37,290 | 口径不同（二手可能把 struct+enum 并入 class） |
| └ struct | **2,775** | — | 本份单列 |
| └ interface | **885** | 885 | ✓ |
| └ enum | **4,009** | 4,010 | 差 1（边界/async 状态机） |
| 字段行（带 `// 0x` 偏移） | **161,569** | 207,833 字段 | 二手可能含静态字段/属性/继承字段/泛型实例 |
| 方法声明行 | **290,295** | 296,397 方法 | 接近 |
| `RVA:` 注释行 | **338,407** | 276,251 带有效 RVA（93.2%） | 本份含大量泛型/虚表 `|-RVA` 行（281 行）与复用桩 |
| 不同 RVA 值 | **283,791** | — | — |
| 41 字符随机混淆类名 | **2,902**（按 40–42 纯字母类名行计） | 3,266（8.6%） | 口径差异；混淆只动类型名、成员明文，这点可复核 |
| `<Global>` 无命名空间类型 | **14,391** | 14,293 | 接近 |
| `GameMessages` 命名空间 | **913 / 912**（类名去重 912） | 913 | ✓ |
| `RPCModule.LMN.Events` | **244** | 244 | ✓ |
| `PBGen.LMNA` | **253** | 253 | ✓ |
| `LogicFlow.Logic` | **822** | 822 | ✓ |

### B.2 命令/事件类名计数（按类名去重，与二手文档口径对照）

| 类别 | 实测 | `服务端分析.md` 说法 | 说明 |
|---|---|---|---|
| `Cmd*` | **91** | 93 | 差 2，可能含嵌套类/泛型或统计口径 |
| `Rpc*`/`RPC*` | **96** | — | — |
| `LMNEvent_RPC*` | **243** | 332（其中 RPCModule.LMN.Events 独占 244） | 二手把 `Rpc*`+`LMNEvent_RPC*` 合并成 332；本份 96+243=339，量级一致 |
| `HttpRequest*` | **920** | 1,681（Http 合计） | — |
| `HttpResponse*` | **754** | — | 920+754=**1,674**，与 1,681 差 7 |
| `[CSEventID(...)]` 特性实例 | **538**（False 479 / True 59） | 未提 | **见 §E，重要修正** |
| `[MessageID(...)]` | 存在，如 `HttpRequestMatchSummary` = **30104** | 未提 | 消息 ID 反射注册的一手证据 |

### B.3 RVA 复用（量化「dump 无方法体」）

| RVA | 出现次数 | 含义 |
|---|---|---|
| `0x5106E0` | **6,262** | 通用 `.ctor()` 空实现桩 |
| `0x517890` | **1,840** | `CheckField..ctor()` 等无参构造桩 |
| `0x5106F0` | 1,597 | 通用桩 |
| `0x525680` | 1,389 | 通用桩 |
| `0x51DB50` | 999 | 通用桩 |
| `0x510860` | **648** | `return false` / 默认 bool getter 桩 |

`0x510860` 原文实例（`LMNADataMgr` 内）：
```
// RVA: 0x510860 Offset: 0x4FDC60 VA: 0x10510860
public static bool get_IsDebug() { }
// RVA: 0x510860 ...
public static bool get_IsServerDemo() { }
// RVA: 0x510860 ...
public static bool get_IsServerEditor() { }
```
**修正**：`服务端分析.md` §3 说「这 4 个方法 RVA 全是 0x510860，说明编译器折叠了服务端/调试分支」——方向正确，但规模被严重低估：该桩被 **648 个方法**共用，是编译器的通用常量 getter 折叠，不是专门为服务端分支准备的。另外 `get_IsDebug` 在别处还有另一个实现 `RVA 0x622EF0`；`BaseConnector.get_IsConnected()` 的具体实现 RVA 为 `0x6E9380`（另有抽象声明 `RVA: -1`），**并非 0x510860** —— 二手文档这一处具体断言有误。

---

## C. 关键 TypeDefIndex 逐项核对（全部 OK）

| 符号 | 文档称 | 实测 | 符号 | 文档称 | 实测 |
|---|---|---|---|---|---|
| `CSEvent` | 21157 | 21157 | `UnreliableCSEvent` | 21158 | 21158 |
| `CSEventID` | 21159 | 21159 | `CSEventRegister` | 21161 | 21161 |
| `ServerBatchBlockHandler` | 21122 | 21122 | `ClientBatchBlockHandler` | 37521 | 37521 |
| `SvrRoomLogicNode` | 20862 | 20862 | `GLogicCoreThread` | 20864 | 20864 |
| `eThreadIndex` | 20855 | 20855 | `eDMMGameThreadMode` | 20854 | 20854 |
| `eLogicCorePriority` | 20858 | 20858 | `ePMGameNodeNameDefs` | 20857 | 20857 |
| `LMNADataMgr` | 21930 | 21930 | `eAppMode` | 21932 | 21932 |
| `eSyncMode` | 21933 | 21933 | `HeartBeatPacemaker` | 37519 | 37519 |
| `RpcErrorCode` | 21117 | 21117 | `CmdEvent` | 21139 | 21139 |
| `CmdSendSerializeReliable` | 21149 | 21149 | `LMNEvent_RPCBase` | 19865 | 19865 |
| `LMNEvent_RPCApplyDamage` | 19879 | 19879 | `eLMNAServerModuleEvents` | 19814 | 19814 |
| `eKickPlayerReason` | 19815 | 19815 | `LMNAEvents_ModifyAntiCheatSettings` | 19816 | 19816 |
| `LMNAEvents_KickPlayer` | 19817 | 19817 | `AntiCheatingSetting` | 20986 | 20986 |
| `HttpRequestAceServer` | 15391 | 15391 | `HttpResponseAceServer` | 15392 | 15392 |
| `CmdAceLogin` | 15255 | 15255 | `CmdAceReportData` | 15254 | 15254 |
| `CmdAceLogout` | 15256 | 15256 | `CmdCheatBlacklist` | 15967 | 15967 |
| `CmdHandshakeReq` | 15292 | 15292 | `CmdHandshakeRsp` | 15293 | 15293 |
| `CmdHttpRequestEncrypt` | 15290 | 15290 | `MessageID` | （未给） | **20798** |
| `BattleProperties` | 162 | 162 | `ViewProperties` | 163 | 163 |
| `TalentProperties` | 164 | 164 | `CheckField` | （未给） | **17093** |
| `LMNAHashCalculateUtil` | （未给） | **20809** | `LocalServerMgr` | （未给） | **37523** |
| `EncFloat` | 37468（dm_enc.h 注释） | **37468** | `HttpRequestMatchSummary` | （未给） | **11500** |

**唯一「不一致」是同名类歧义，不是错误**：
- `PlayerController.MovementProperties` → **TypeDefIndex 161**（8 个 `EncFloat` 字段，0x8/0x10/…/0x40）
- 顶层 `MovementProperties` → **TypeDefIndex 11880**，命名空间 `Gameplay.Behavior.M`，全是明文 `float`（`m_MoveSpeed 0x8`、`m_MaxSpeedLimit 0xC`、`m_SpeedUpFactor 0x10`……）
这精确印证 `docs/FINDINGS.md` 的「顶层同名类是另一个类」与 `协议层与伤害链路.md` 的「血量是 EncFloat」。**这是逆向中最典型的踩坑点**：按类名字符串查找会命中错误类型。

---

## D. 枚举与关键类原文（一手抽取）

| 枚举 | 实测值（二手文档只给了名字，数值是本包新增） |
|---|---|
| `eAppMode` (21932) | `Client=0, Server=1, Editing=2` |
| `eSyncMode` (21933) | `FrameSync=0, StateSync=1` |
| `eThreadIndex` (20855) | `M=0,L=1,N=2,A=3,R=4,R1=5,R2=6,ThreadCount=7` |
| `eDMMGameThreadMode` (20854) | `MLNA=0 … M_L_N_A=7`（8 种组合） |
| `eLogicCorePriority` (20858) | **`NLogicCore=999, LLogicCore=500, ServerRoomCore=500, ALogicCore=1`**（ServerRoomCore 与 LLogicCore 同优先级，二手文档未给数值） |
| `eConnectorType` (20605) | `Unknown=0, BattleClient=1, BattleServer=2, LobbyClient=3, Count=4` |
| `eLMNAServerModuleEvents` (19814) | `Begin=2071001 … End=2071099`，10 项，MID 连续 |
| `eKickPlayerReason` (19815) | `ByBackendServer=0, ByDmmServer=1` |
| `BaseConnector` | **TypeDefIndex 20606**，字段 `m_ConnectorType 0x60` / `m_Ip 0x64` / `m_Port 0x68`，`get_IsConnected()` 为 `public virtual` |
| `LocalServerMgr` | **TypeDefIndex 37523**，`LocalServer.N`，继承 `SvrRoomLogicNode, IGEventListener`，字段 `m_X2MBridge 0x64` / `m_X2LBridge 0x68` / `m_X2NBridge 0x6C`，`.ctor(string roomId)` RVA `0x45BB180` |
| `LMNAHashCalculateUtil` | **TypeDefIndex 20809**，静态类，`Time33(string)` RVA `0x2D6C8F0`，`TableCount` / `VerifyInterval` 为 property，`CalcAllTablesHashImmediatly()` 存在（全文仅 1 处） |
| `CheckField` | **TypeDefIndex 17093**，`BattleModule.AntiCheat.M`，`[Usage(256)]`，`.ctor()` RVA `0x517890` |
| `HttpRequestMatchSummary` | **TypeDefIndex 11500**，`[MessageID(30104)]`，字段含 `giveUpGame 0xF3`、`useVaultSeconds 0xF4`、`attackPoint 0x110`、`livePoint 0x120`、`thiefFinalDiedCount 0x130` 等 |
| `EncFloat` | **TypeDefIndex 37468**，命名空间 `EncryptionModule.LMNA`，`struct`，`m_RawValue 0x0` / `m_KeyIndex 0x4`，`Enc(float)` RVA `0x2F00B70`、`get_Dec()` RVA `0x2F011C0` |
| `LMNEvent_RPCApplyDamage` | **19879**，`[CSEventID(1005, False)]`，字段 `m_Damage 0x40` / `m_NumID 0x44` / `m_LocalNum 0x48` / `m_Source 0x4C` / `m_Param 0x50` / `m_ExtraInfo 0x54` |
| `LMNEvent_RPCBase` | **19865**，继承 `CSEvent`，字段 `m_ViewId 0x30` / `m_InstantiationId 0x34` / `m_EntityId 0x38` / `m_ViewPlayerUserId 0x3C` |
| `CmdEvent` | **21139**，`[CSEventID(1001016, False)]`，字段 `eventCode 0x30` / `content 0x34` |
| `CSEvent` | **21157**，字段 `m_RedundantSendCount 0x1C` / `senderID 0x1D` / `receiver 0x1E` / `ReceivedTime 0x20` / `m_IsToM 0x28`；三个虚属性 `IsReliable` / `IsIgnoreQueue` / `IsForbidClientSend` |
| `PlayerController` 主类 | **TypeDefIndex 172**，`public abstract class`，块 2,618 行，**279 字段 / 606 方法**（二手说 282/607，极接近）；`m_MovementProperties 0x9C` / `m_ViewProperties 0xA0` / `m_BattleProperties 0xA4` / `m_TalentProperties 0xA8` / `m_DamagableTarget 0x1AC` / `m_IsLocalPlayer 0x201` 全部实测到 |

### D.2 15 个伤害 RPC 变体：全部命中类定义

`LMNEvent_RPCApplyDamage`(19879)、`RPCDogApplyDamage`、`RPCGeniusApplyDamage`、`RPCMagicWallApplyDamage`、`RPCMineApplyDamage`、`RPCTrampolineApplyDamage`、`RPCVaultApplyDamage`、`RPCMobsApplyDamage`、`RPCBlockBarApplyDamage`(19922)、`RPCEggDragonApplyDamage`(19916)、`RPCImprisonApplyDamage`、`RPCWordTreasureBoxApplyDamage`、`RPCHitDamageInPath`、`RPCOnApplyDamageEvent`、`RPCImprisonPlayDamageEffect` —— 全部 `: LMNEvent_RPCBase`，并各有一处混淆命名的私有处理方法接收该事件作参数（如 `private void TrBEFHoY…(LMNEvent_RPCApplyDamage …)`）。**印证「伤害按来源类型化」为事实，不是推断。**

### D.3 反作弊阈值原文（`AntiCheatingSetting` TypeDefIndex 20986，`GameMessages`）

16 个字段逐一对上 `反作弊分析.md` §3：
```
projectileDistance 0x8 / grenadeDistance 0xC / medkitDistance 0x10 / saberDistance 0x14
fireCooldownTime 0x18 / magazineRemainedThreshold 0x1C / useDistanceThreshold 0x20
magazineAddThreshold 0x24 / magazineRemainedMax 0x28 / summaryRemainTimeThreshold 0x2C
clairvoyanceThreshold 0x30 / queryPlayGameTime 0x34 / checkSynGameTime 0x38
checkQueryPlayGameTime 0x3C / checkLocalFinalDead 0x40 / addUsingTimeThreshold 0x44
```
**跨项目闭环**：SR_DMM `src/dll/dm_feature.cpp:1496` 读 `g_shm->cmd.antiCheatX100[15]` 并注释「第 16 项 = 0x44」—— 与 dump 第 16 个字段 `addUsingTimeThreshold // 0x44` 精确吻合；`src/core/offsets.tsv` 也逐项登记了这 16 个偏移。这是 dump → 工具代码最硬的一条证据链，也说明工具作者确实是按这份权威 dump 反推「安全倍率」的。

---

## E. 二手推断的一手修正（报告必须写）

1. **`CSEventID` 的 bool 不是「禁发」标记**。原文：
   ```
   public class CSEventID : Attribute // TypeDefIndex: 21159
   {
       public uint m_ID; // 0x8
       public bool m_AutoSerialize; // 0xC
       public void .ctor(uint id, bool autoSerialize = False) { }
   }
   ```
   538 个 `[CSEventID(id, bool)]` 中 479 False / 59 True —— 这是「是否自动序列化」，**与 `IsForbidClientSend` 无关**。不要把它当成服务端禁发白名单的证据。

2. **`IsForbidClientSend` 在客户端构建里默认就是 `false`**。`CSEvent.get_IsForbidClientSend()` 的 RVA 是 **`0x510860`**（通用 `return false` 常量桩，出现 648 次）。所以「框架区分客户端可发/禁发」作为**设计意图**成立，但这份 dump **没有任何方法体证据表明某条消息把它覆盖为 true**。`协议层与伤害链路.md` 自己也标了「检查点位置需方法体才能确认」—— 一手核验进一步说明：连「是否存在覆盖」都无法从 dump 确认。

3. **`[CheckField]` 在整份 dump.cs 中只出现 1 次**（第 39,596 行）。特性类存在（17093）、`GetSignFields(Type)` 存在（18 处引用）、`ComputeSign` 存在（6 处）、`public string sign;` 存在（21 处）、`Encrypt/Decrypt` 存在，但**「哪些字段被标注」无法从 dump 枚举**。`反作弊分析.md` 开头说「无特性标注」不完全准确——dump 确实输出了 `[MessageID]` / `[CSEventID]` / `[Serializable]` / `[Usage]` 等带参数特性，只是无参数自定义标记基本没导出。结论：「签名覆盖字段集合」属**不可核对项**，不能写成已确认。

4. **`BaseConnector.get_IsConnected()` 的 RVA 不是 0x510860**（实测具体实现 `0x6E9380`，另有抽象声明 `RVA: -1`）。`服务端分析.md` §3 把它与 `get_IsDebug` 并列为同一常量桩，这一处具体断言不成立；但「发行包是纯客户端构建」的大结论仍由 `eAppMode` 存在 + `ServerRoomCore` 保留 + 大量分支折叠支撑。

5. **`AddCoin` 真实签名是 6 参数**：
   ```
   public int AddCoin(int reason, float random01, int overrideCoin = 0, float ratio = 0, Transform start, bool startInUI = False) { }
   ```
   而 SR_DMM `src/dll/dm_host.cpp:272-285` 先用 `FindMethod(k,"AddCoin",5)` 找 5 参数版本、失败才退 `FindMethod(k,"AddCoin",-1)`，并只传 5 个参数。**这是 dump 与工具代码的一处真实错配**，可解释工具日志中「未找到 AddCoin」或调用异常的可能原因。（同理 `set_Health` 不在 `PlayerController` 内，工具的 `SetHpViaTarget` 是去 `m_DamagableTarget` 对象上找，路径正确但需另验该目标类。）

6. **表哈希清单**：`反作弊分析.md` 说「10 张表」但只列出 9 个名字（BuffTable / CardGrowthTable / InGameStoreTable / ShapeShiftTable / WeaponTable / SkillTable / TalentTable / InGameCoinRewardTable / CharacterTable）；本份 dump 里 9 个名字全部出现（出现次数 3~95 不等），`TableCount` 是 property（值需方法体）。**「10」应为约数或含一张未命名表**，报告宜写「9 张具名 + 1 个 TableCount 计数」。

7. **启动链路文档内部有自我更正**：`启动与登录链路.md` §2–§5 结论是「卡在 `1.14.251.193` 热更接口、与登录态无关、不做替代 launcher」，但 **§8（13:10 实测）推翻了它**：真正差别只是 `Channel=PC4400` 参数，带参数直起即可进 SDK 登录，`ID/Key/PID/PROCPARA` 全是占位/魔数，登录态由 `PC4399SDK` 的 `cookies.dat` 维护，「不需要任何凭据伪造」。报告必须采用 §8，并把 §2–§7 标为被修正的中间结论。这一点也与 SR_DMM `LaunchAndInject():326` 构造 `ID=4399OpenID,Key=4399OpenKey,PID=4399_0,PROCPARA=66666,Channel=PC4400` 完全吻合 —— 上一轮审查报告里我把它列为「张力/待核」，现在有了一手文档证据，应改为「与 launcher 实测参数一致，属渠道参数而非登录凭据伪造」。

8. **`协议层与伤害链路.md` 顶部自标「历史归档，部分结论已被权威 dump 修正，伪造扣血可行性章节不作为行动依据」**。其「能确认/不能确认」清单（§6）与一手核验一致：消息模型、ID 反射注册、合批、握手、伤害方向 S→C、15 变体、EncFloat、死亡状态机都是字段级事实；`IsForbidClientSend` 检查点、服务端处置、`checkLocalFinalDead` 口径、`m_LocalNum` 对账算法都需方法体。

---

## F. dump → SR_DMM 工程闭环（11/11 RVA 全命中）

`src/core/dm_offsets_generated.h` 与 `src/core/offsets.tsv` 声明的 11 个方法 RVA，全部在本份 dump.cs 的 `// RVA:` 注释中存在：

| 常量 | 值 | dump 命中 | 常量 | 值 | dump 命中 |
|---|---|---|---|---|---|
| `RVA_ENC_FLOAT_DEC` | 0x2F011C0 | ✓ | `RVA_ENC_FLOAT_ENC` | 0x2F00B70 | ✓ |
| `RVA_ENC_INT_DEC` | 0x2F05610 | ✓ | `RVA_ENC_INT_ENC` | 0x2F05040 | ✓ |
| `RVA_ENC_BOOL_DEC` | 0x2F00680 | ✓ | `RVA_ENC_BOOL_ENC` | 0x2F00250 | ✓ |
| `RVA_KEYFACTORY_INIT` | 0x2F0B5D0 | ✓ | `RVA_PC_GET_NUM` | 0x1DBBDE0 | ✓ |
| `RVA_ASYS_UPDATE` | 0x1F0FD30 | ✓ | `RVA_ASYS_HANDLE` | 0x1F0F930 | ✓ |
| `RVA_PC_JUMP` | 0x1DA37D0 | ✓ | | | |

35 项字段偏移也逐项对上：`PlayerController.Inst 0x2C` / 四个 Properties `0x9C/A0/A4/A8` / `m_IsLocalPlayer 0x201` / `m_DamagableTarget 0x1AC` / `m_VelocityCaculator 0x184`；`MovementProperties` 8 个 EncFloat；`BattleProperties` life/maxLife/radius/extra…/rebornSpeed/ingameStoreColdDownSpeedUp；`ViewProperties` 4 项；`KeyFactory` 4 项；`AntiCheatingSetting` 16 项。**并且 `dm_enc.h:246-263` 的 11 条 `static_assert` 就是拿这些生成常量与手写 `dm::off::*` 对账** —— 这是「dump 不只是研究材料，而是工程编译期契约」的关键结论。

---

## G. 证据边界（报告必须显式声明）

- ✅ **可直接核对**：类型/字段/偏移/枚举值/TypeDefIndex/RVA/Image/命名空间/特性参数（本次已逐项核）。
- ⚠️ **只能推断**：任何「服务端怎么算」「检查发生在哪一层」「阈值权重如何打分」「踢人判罚策略」—— dump 无方法体，且本份 dump 里 648 个方法共用同一 `return false` 桩、6,262 个共用 `.ctor` 桩，方法体还原价值极低（与 `docs/IL_NOTES.md`「重建 IL 只部分可用、PlayerController 反编译仅 11 KB 且无 speed 引用、EncFloat/EncInt/EncBool 在重建 DLL 中查不到」一致）。
- ❌ **不可核对**：`[CheckField]` 覆盖的具体字段集合、签名 key 的来源、`TableCount` 的实际值、`IsForbidClientSend` 是否有子类覆盖、`m_LocalNum` 对账算法。
- 🚫 **不产出**：任何绕过检测、伪造协议包、改内存/代码段的操作步骤。用户材料本身多处自我约束（「不作为行动依据」「不给如何绕过的操作细节」「建议单机/自建环境复刻」），报告须保持同一边界。
- 📌 **版本提示**：`dump分析报告.md` 描述的内存提取版（76.2 MB / 1,093,144 行 / 字段偏移未写入）与本份权威磁盘版（69.5 MB / 1,872,604 行 / 字段偏移齐全）**不是同一份**；两套数字不可混用，报告中所有数字须注明取自哪一份。

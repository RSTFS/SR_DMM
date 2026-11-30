# SR_DMM 深度分析 v2 —— 偏移可复现性核验

> 对象：`D:\RS_TFS\AA\SR_DMM` + 其数据源 `D:\RS_TFS\AA\Dump\dmmdzz_dump`
> 方法：用本机 Il2CppDumper 6.7.46 对**当前** `GameAssembly.dll` + metadata v31 重跑一次权威 dump，再把仓库里的 46 条偏移常量逐条对账
> 结论性质：这条链上每一项都跑出了可复现的结果，不是推断

---

## 0. 摘要

| # | 结论 | 性质 |
|---|---|---|
| 1 | **46 条偏移常量全部正确**：对账 35/35 PASS，`gen_offsets.py` 输出与仓库里的 `dm_offsets_generated.h` **逐字节一致**（56 条、0 MISSING） | 已实测 |
| 2 | **上一版我的"对账链已断"判断要更正**：链没断，是**输入文件被换掉了** | 已实测 |
| 3 | 自家 dumper 不出偏移/RVA 的根因确认：只解 metadata，从不读 `Il2CppMetadataRegistration.fieldOffsets` | 源码级确认 |
| 4 | 真正的 P0 不在偏移，而在 `restoreAll` 粘滞、自检用编译期常量、运行时字段导出失效、堆扫描阻塞 | 沿用 v1，未变 |

一句话：**偏移这座地基是稳的，坏的是地基上面的四个零件。**

---

## 1. 为什么上一版会误判（这条最值得记）

`il2cpp_out` 里同时躺着两个 dump：

| 文件 | 来源 | 字段注释 | RVA |
|---|---|---|---|
| `dump.cs`（66.3 MB，上一版被删/被覆盖） | 真 Il2CppDumper 6.7.46 | `; // 0x9C` **真偏移** | `// RVA: 0x...` 有值 |
| `dump_14132.cs`（67.0 MB，现役） | 自家 `Dump\dumper\il2cppdump` | `; // 0x4000433` **字段 token** | 全为 `-1`，`// RVA: 0x` 行数 = 0 |

`gen_offsets.py` / `verify_offsets.py` 的正则都是"取 `;` 后面的第一个 `0x…`"，于是对着 `dump_14132.cs` 跑就得到：

```
FIELD  PlayerController.m_MovementProperties   EXPECT 0x9C   ACTUAL 0x400043A   FAIL
...
TOTAL 35 checks, 35 failed
```

**数字是 token，不是偏移** —— 0x400043A 正好是 `m_MovementProperties` 的 FieldDef token。也就是说上一版那张"35/35 FAIL"表，全是拿 token 比偏移。

自家 dumper 为什么没有偏移，根因在源码：

| 检查项 | 结果 |
|---|---|
| `Dump\dumper\il2cppdump\*.cs` 里 `fieldOffsets` / `MetadataRegistration` / `CodeRegistration` 出现次数 | **0** |
| 它输出的字段行（Il2CppRunner.cs:107） | `public T0 name; // 0x` + `f.Token` |
| 真 dumper 的做法（Il2Cpp.cs:180-192、279-290） | 读 `pMetadataRegistration.fieldOffsets`；V>21 时按 `fieldOffsets[typeIndex]` 取每类偏移数组，再 `+4*fieldIndexInType` |

metadata v31 本身**不存字段偏移**，偏移在二进制的注册表里。所以"只解 metadata 的 dumper"必然拿不到偏移——这不是 bug，是能力没实现。

---

## 2. 核验过程（可复现）

| 步骤 | 命令 | 结果 |
|---|---|---|
| 1 | `Il2CppDumper.exe GameAssembly.dll il2cpp_meta_14132.dat <out>` | 32s 完成；`CodeRegistration 152b6bc0`、`MetadataRegistration 15aa7890` |
| 2 | 检查产物格式 | 字段 `; // 0x9C`，`// RVA: 0x` 有值，`typeIndex=` 残留 0 |
| 3 | `python tools\verify_offsets.py dump.cs` | **35 项全 PASS，0 failed** |
| 4 | `python tools\gen_offsets.py dump.cs <tmp>` | 56 条、0 MISSING |
| 5 | 与仓库 `src\core\dm_offsets_generated.h` 比对 | **0 差异（逐字节一致）** |
| 6 | 复制回 `il2cpp_out\dump.cs`（66.3 MB） | 与早期文档记载的 66.3 MB 完全吻合，确认是同一份 |

> 坑记录：Il2CppDumper 6.7.46 **会忽略第三个输出参数**，直接把 `dump.cs` / `DummyDll` 写进它自己的 exe 目录（实测）。所以"输出到指定目录"要自己复制。

---

## 3. 权威偏移 vs 代码常量

### 3.1 PlayerController（TypeDefIndex 172）

| 字段 | dump 偏移 | 代码常量 | 判定 |
|---|---|---|---|
| `m_MeshRendererGroup` | 0x90 | — | — |
| `m_MovementProperties` | 0x9C | `PC_MOVEMENT` 0x9C | ✅ |
| `m_ViewProperties` | 0xA0 | `PC_VIEW` 0xA0 | ✅ |
| `m_BattleProperties` | 0xA4 | `PC_BATTLE` 0xA4 | ✅ |
| `m_TalentProperties` | 0xA8 | `PC_TALENT` 0xA8 | ✅ |
| `m_PhotonViewForTransform` | 0xAC | `PC_PHOTON_VIEW` 0xAC | ✅ |
| `m_Body` | 0xB8 | `PC_BODY` 0xB8 | ✅ |
| `BbaKKWhsPnwNKsbYgDDzthTSPXUtvcRBBNbWEwaH`(Transform) | 0xC8 | `PC_TRANSFORM_CACHE` 0xC8 | ✅ |
| `couFVJFfjnnkgiWslyXCyMQRReZaASizPDzUYccO`(Vector3) | 0xE0 | `PC_POS_CACHE` 0xE0 | ✅ |
| `m_AirSlopeComponent` | 0x15C | `PC_AIR_SLOPE` 0x15C | ✅ |
| `m_VelocityCaculator` | 0x184 | `PC_VELOCITY_CALC` 0x184 | ✅ |
| `m_DamagableTarget` | 0x1AC | `PC_DAMAGABLE` 0x1AC | ✅ |
| `m_IsLocalPlayer`(EncBool) | 0x201 | `PC_IS_LOCAL` 0x201 | ✅ |
| `public static PlayerController Inst` | 0x2C | `PC_INST` 0x2C | ✅ |

### 3.2 MovementProperties（TD 161，8 个字段全是 EncFloat）

| 字段 | dump | 代码 | 判定 |
|---|---|---|---|
| speed | 0x8 | 0x8 | ✅ |
| speedUpFactor | 0x10 | 0x10 | ✅ |
| speedDownFactor | 0x18 | 0x18 | ✅ |
| rotationFactor | 0x20 | 0x20 | ✅ |
| jumpVelocity | 0x28 | 0x28 | ✅ |
| jumpVariance | 0x30 | 0x30 | ✅ |
| jumpInterval | 0x38 | 0x38 | ✅ |
| dyingMove | 0x40 | 0x40 | ✅ |

### 3.3 Battle / View / Talent / KeyFactory

| 类 | dump | 代码 | 判定 |
|---|---|---|---|
| Battle.life / maxLife | 0x10 / 0x18 | 同 | ✅ |
| Battle.radius / extraDamagableMaxLifeLimit | 0x20 / 0x24 | 同 | ✅ |
| Battle.rebornSpeed / ingameStoreColdDownSpeedUp | 0x2C / 0x30 | 同 | ✅ |
| View.cameraHeight / fogViewDistance / hidingPlayerViewDistance / damageShowTime | 0x8 / 0x10 / 0x18 / 0x20 | 同 | ✅ |
| Talent.doorSpeedUp / trap / jailDoor / lock / supplement / rescue / superMan | 0x8 / 0x10 / 0x18 / 0x20 / 0x28 / 0x30 / 0x38 | 代码用到 0x8 / 0x18 / 0x20 | ✅ |
| KeyFactory.MaxKeyIndex / s_Random / s_ByteXorKey / s_IntXorKey | 0x0 / 0x4 / 0x8 / 0xC | 同 | ✅ |

---

## 4. 顺手核出的两个"功能级"事实（不是 bug，是设计问题）

| 现象 | 证据 | 影响 |
|---|---|---|
| 「满级天赋」与「开物加速」写的是**同一个字段** | 功能表里两条都是 `PC_OFF_TALENT, 0x08`；而 0x08 是 `doorSpeedUp` | 两条功能实际等价，"满级天赋"并不会把开锁/陷阱也拉满（那是 0x20 / 0x10） |
| 「完美开锁」写 0x20 = `lockSpeedUp` | 与描述"保险柜开锁速度"一致 | ✅ 但描述里"配合「屏蔽出锁」可跳过小游戏（未实现）"——确认未实现 |

---

## 5. 仍然成立、且比偏移更该修的清单

| 优先级 | 项 | 证据 | 修法 |
|---|---|---|---|
| P0-1 | 「全部还原并禁用」点一次后功能永久失效 | GUI 只置 `restoreAll=1`（SR_DMM.cpp:563），全工程无归零；DLL 见到就还原并 return（dm_cheat.cpp:210-219），且不读后续命令 | DLL 处理完立刻 `cmd.restoreAll=0`；GUI 同时清 `cmd.on[]` |
| P0-2 | 偏移自检检查编译期常量而非运行期校准值 | `SelfCheckOffsets` 用 `PC_OFF_*`（dm_cheat.cpp:127-132），读写却用可被 `SetOffsets` 覆盖的 `PC_*` | 自检改读 `GetMoveOff()` 等 |
| P0-3 | 运行时字段导出只出 1 个字段/类 | `fields_PlayerController.txt` 每层 `count=1`；`FindFieldsArray` 猜 `klass+0x40/44/3C/48/50` 与 stride∈{16,12,20,24} | **建议直接删这个功能**：现在离线 dump.cs 已能给出权威字段表，运行期导出是冗余且不可靠的一条 |
| P1-1 | 堆扫描阻塞 50~60s | srlog 130787→130839；全地址空间每 4 字节 VirtualQuery + 解引用 + 字符串比较 | 独立线程；只扫 MEM_PRIVATE；先缓存 klass 指针再全量比指针 |
| P1-2 | 堆扫描 `strstr` 子串匹配 → 误报 | 日志里 `11721C28` 与 `29AA5B18` 两种 klass 都被当候选 | 精确比较 + 校验 parent 链 |
| P1-5 | 共享内存版本号从不比较 | 两侧只在 magic 不匹配时写 version | magic 命中后比对 version，不等则拒绝连接并上报 stage=9 |
| P1-6 | 模块名伪装成 `msvcrt.dll` | dm_cheat.cpp:751 | 换非冲突假名；或只擦 PE 头 |
| P1-7 | 注入器无提权/无最小权限/重试留痕 | SR_DMM.cpp:117-129 | AdjustTokenPrivileges + 最小权限 + 回收上一次分配 |

> 上一版把"编译期对账"列为"最值得保留的设计"是对的；这一版补一句：它现在**没在跑**（没人执行 verify_offsets），建议挂进 build.bat，跑不过就中止编译。

---

## 6. 版本更新时的标准动作（把这次的坑固化成流程）

```
1. 从游戏目录取 GameAssembly.dll，并运行时 dump 同一次启动的 global-metadata.dat
2. 工具链\Il2CppDumper\Il2CppDumper-win-v6.7.46\Il2CppDumper.exe <dll> <dat>
   （注意：输出写进它自己的目录，不在参数里）
3. 复制 dump.cs -> Dump\dmmdzz_dump\il2cpp_out\dump.cs
   校验格式：必须存在 " ; // 0x" 形式的纯偏移注释；若出现 "typeIndex=" 说明拿错文件了
4. python tools\gen_offsets.py  il2cpp_out\dump.cs ..\..\SR_DMM\src\core
5. python tools\verify_offsets.py il2cpp_out\dump.cs
6. 判定：verify 全 PASS 且 gen 输出与仓库一致 -> 偏移可用；有 FAIL -> 按行改，别手改头文件
```

判定口径要写死一条：**只认 `dump.cs`；`dump_14132.cs` 是自家 dumper 的产物，只能用来查类型名/字段名，不能用来取偏移。**

---

## 7. 仍未解决 / 待实测

| 项 | 状态 |
|---|---|
| 运行时字段导出为什么只出 1 条 | 未定论。需游戏在线时一次只读探针：dump `klass+0x30..0x58` 各候选指针前 32 个 dword，逐 4 字节尝试当 name 解引用，即可唯一确定起点与 stride。已知真相在 §3，可离线比对 |
| 服务端是否校验移动速度/位移 | 未定论，需服务端侧数据 |
| EncFloat 的 keyIndex 是否必须递增 | 未定论，需游戏侧解码实现或长测 |
| BRMS 上报是否真被 IAT 钩到 | 未核（需看 D180 命中数与 OUT wsasend 的调用方分布） |

---

## 8. 我建议下一步做的（按性价比）

1. **P0-1 + P0-2**（约半小时）：改两处，改完点一次"全部还原"再勾功能即可验证
2. **把 verify_offsets 挂进 build.bat**：跑不过就 `exit /b 1`，以后版本漂移在编译期就炸
3. **删运行时字段导出**（P0-3），界面上去掉那个按钮
4. **P1-1/P1-2 重构堆扫描**（约 1 小时），顺带把候选校验改精确
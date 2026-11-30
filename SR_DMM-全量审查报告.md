# SR_DMM 全量审查报告

- 审查对象：`D:\RS_TFS\AA\SR_DMM`（32 位 IL2CPP 外部工具：ImGui GUI + 注入 DLL）
- 审查时间：2026-11-30
- 范围：`src/` 全部 15 个源文件（4,915 行）、`build.bat`、`regen.bat`、`tools/`（76 个 py + 1 个 lua）、`README.md`、`ARCH.md`、`build/` 产物、`SR_DMM.ini` 默认值
- 性质：静态审查 + 与 v3/v3.1 结论交叉核对；未做新的实机运行

---

## 一、结论摘要

| 级别 | 数量 | 含义 |
|---|---|---|
| P0 | 3 | 影响"能不能正常用"，或与"默认只读"叙事直接冲突 |
| P1 | 6 | 会导致游戏进程崩溃 / 静默错写 / 误导排查 |
| P2 | 12 | 正确性、性能、模块半成品、文档失真 |
| P3 | 4 | 整洁度与残留 |

一句话结论：**这套工具的"写内存"和"诊断写入"是默认开启且不受只读开关约束的；UI 与 DLL 的启动状态不同步；README/ARCH 描述的是已经不存在的旧架构。**

v3.1 的 11 处修复本身没引入编译错误，但**只读闸门被自己的诊断代码绕过**（P0-2），属于回归，必须补。

---

## 二、工程盘点

### 源码规模（按行数）

| 文件 | 行数 | 职责 |
|---|---|---|
| dm_cheat.cpp | 1599 | 注入主流程、阶段机、功能写入、钩子、自检、扫描 |
| SR_DMM.cpp | 982 | ImGui 界面、进程查找、注入、ini 持久化 |
| dm_ptr.cpp | 795 | 纯指针模式（模块基址+偏移，不调 il2cpp API） |
| dm_il2cpp.cpp | 324 | il2cpp 导出解析、类/字段/方法遍历 |
| dm_diag.cpp | 303 | 日志、环形缓冲、崩溃处理、栈回溯 |
| dm_meta.cpp | 231 | 另一套元数据/字段读取（半成品，见 P2-2） |
| dm_enc.h | 207 | 结构定义、偏移表、编译开关、编译期对账 |
| dm_move.cpp | 128 | 位置驱动（Transform 位移放大） |
| dm_shared.h | 96 | GUI↔DLL 协议、功能表唯一数据源 |
| dm_ptr.h | 69 | ptrmode 接口 |
| dm_offsets_generated.h | 65 | dump.cs 自动生成 |
| dm_diag.h | 45 | 日志接口 |
| dm_il2cpp.h | 31 | il2cpp 接口 |
| dm_meta.h | 24 | meta 接口 |
| dm_move.h | 16 | move 接口 |

### 功能表（dm_shared.h:25-33）

| id | 名称 | 槽位 | 偏移 | 类型 | 范围 | 默认 | 执行方式 |
|---|---|---|---|---|---|---|---|
| F_MOVE_FAST | 移动速度 | PC+0x9C | 0x08 | 百分比 | 100~250 | 150 | 位置驱动（不写字段） |
| F_SUPER_JUMP | 跳跃初速 | PC+0x9C | 0x28 | 绝对值 | 3~15 | 9 | 写字段 |
| F_JUMP_INTERVAL | 跳跃间隔 | PC+0x9C | 0x38 | 绝对值 | 0.1~2 | 1 | 写字段 |
| F_SPEED_UP | 加速倍率 | PC+0x9C | **0x18** | 百分比 | 100~400 | 150 | 写字段 |

### 其它资产

| 项 | 现状 |
|---|---|
| build.bat | 编译 6 个 DLL 源 + 7 个 GUI 源；未定义任何 DM_* 宏（全部走头文件默认） |
| regen.bat | dump.cs → 偏移头 → 校验 → 重编，链路正常 |
| tools/*.py | 76 个一次性文本替换脚本，无幂等保护 |
| 产物 | SR_DMM.exe 776,192 B / SR_DMM.dll 186,368 B（2026-11-30 06:21） |
| 根目录残留 | buildscan_FogView/MiniMap/Vision/Visible.txt（共约 97 KB，11-29 21:49） |

---

## 三、缺陷清单

### P0-1 默认就在写内存，而且会写"生命"

**证据**
- `SR_DMM.cpp:240` `g_autoSweep = 1`；`SR_DMM.cpp:252` ini 键 `sweep` 默认 1；实际 `build/SR_DMM.ini` 里也是 `sweep=1`
- `dm_cheat.cpp:1551-1561`：进入对局（`Inst!=0 && Life>0`）后每 6 秒自动跑一次 `AutoSweepMatch()`
- `dm_cheat.cpp:1255-1268`：12 个候选里包含 `{0xA4,0x10,"Battle.life"}`
- `dm_cheat.cpp:1304-1313`：对每个候选写 `base*1.5`，`Sleep(50)+Sleep(450)+Sleep(1500)` 后还原
- `dm_cheat.cpp:1562-1573`：每局首次进入再跑 `AutoWriteProbe()`，对功能 0~3 各写 `*1.25`（含 F_MOVE_FAST 的 0x08）
- `dm_cheat.cpp:1234`、`1307`：两处都在 `PauseGuard` 内

**影响**
1. 用户"什么都没开"，DLL 仍在每局反复写内存，`README` 与 `dm_enc.h:11` 的"默认只改诊断"完全不成立；
2. 一次 sweep 独占约 **2.02 秒**，12 个候选 ≈ **进入对局后前 24 秒功能被整体暂停**，表现为"刚进游戏开加速没反应"；
3. 会临时把生命改成 1.5 倍再还原，属于可被服务端/回放察觉的行为。

**建议**：默认 `sweep=0`；`AutoSweepMatch` 只在用户显式点"偏移扫描"后跑一次；从 `kSweep` 里删掉 `Battle.life`；把 `Sleep(1500)` 改成非阻塞状态机（不要占着 PauseGuard）。

### P0-2 只读模式被诊断代码绕过（v3.1 回归）

**证据**
- `dm_cheat.cpp:266` `if (g_readOnly) return;` 只在 `ApplyFeatures` 里
- `dm_cheat.cpp:241-244` `WriteFeature()` 无任何只读判断
- `dm_cheat.cpp:1235`、`1308` 直接调 `WriteFeature` / `ptrmode::SetFieldOn`

**影响**：`BridgeInit()` 布局不匹配时日志承诺"本次只做只读诊断"，但 sweep/probe 照样写。承诺与行为矛盾，且这是 v3.1 新引入的不一致。

**建议**：把 `g_readOnly` 判断下沉到 `WriteFeature` 和 `ptrmode::SetFieldOn` 唯一写入口处，一处拦住全部。

### P0-3 启动时 UI 状态不推给 DLL

**证据**
- `SR_DMM.cpp:324-349` `LoadConfig()` 把 ini 的 `F0=1:198.0` 读进 `g_on/g_val`（当前 ini 确实是开着的）
- `SR_DMM.cpp:311-317` `PushFeature` 只在勾选/拖滑块时调用
- `SR_DMM.cpp:909-915` 启动只推 `netLog` 和 offsets，**不推功能**

**影响**：重启工具后界面显示"移动速度 已勾选 198%"，DLL 侧 `cmd.on[0]=0`，功能实际不生效；用户必须手动来回勾一次。这也是"有时灵有时不灵"的常见来源。

**建议**：`LoadConfig` 之后、进消息循环之前，对 `FEAT_N` 逐个 `PushFeature(i)` 一次（无 shm 则跳过，AttachShm 后补推）。

### P1-1 g_shm 空指针崩溃

- `dm_cheat.cpp:1400-1404`：`BridgeInit()` 失败只设 `g_readOnly`，**不返回**
- `dm_cheat.cpp:1528-1535`：每 5 秒的日志块无 `g_shm` 判断，直接 `g_shm->cmd.on[i]`
- 对比 `dm_cheat.cpp:1518`、`1554` 都有 `g_shm &&`，说明是漏写

**影响**：`MapViewOfFile` 失败（会话/权限异常）时，5 秒后游戏进程 AV 退出。**建议**：`if (!g_shm) { ... return 0; }` 提前返回，或该块加判空。

### P1-2 指针读取无 SEH 兜底

- `dm_ptr.cpp:47-48` `Rd/RdB` 仅依赖 `Readable()` 的 `VirtualQuery` 结果直接解引用
- `VirtualQuery` 与解引用之间存在窗口：il2cpp GC 释放对象后，页可能变不可读 → AV

**影响**：偶发"玩着玩着游戏没了"。**建议**：`Rd/RdB` 包 `__try/__except`（与 `dm_cheat` 的读取风格统一），或统一走 `IsBadReadPtr` 双检。

### P1-3 布局指纹不覆盖功能表语义

- `dm_shared.h:88-96`：`DmmLayoutHash` 只揉 `sizeof`、`offsetof(cmd/logCount/layoutHash)`、`F_COUNT`、`VER`
- 功能表的 `slot/off/kind/lo/hi/def/mode` 全部不在指纹内

**影响**：把 `F_SPEED_UP` 从 0x18 改到 0x10、或改默认值，结构尺寸不变 → 新旧 exe/dll 仍互认，静默按不同语义写同一片内存。**建议**：把 4 条功能的 `off|kind` 逐条异或进 hash。

### P1-4 GUI 侧指纹不阻断、版本不校验

- `SR_DMM.cpp:216-217`：不一致时只 `Log(...)`，继续用
- `SR_DMM.cpp:220`：只校验 `magic`，不校验 `version != DMM_SHM_VER`

**影响**：DLL 侧已阻断（v3.1），GUI 侧未对称；旧 DLL 的共享内存结构被按新结构解读。**建议**：不一致时置 `g_blocked`，功能页全灰并提示"请重新注入"。

### P1-5 move 模块跨线程无同步

- `dm_cheat.cpp:1478-1495`：`move::Reset()/move::Init()` 在 Worker 线程
- `dm_cheat.cpp:303-309`：`move::Tick()` 在 `ApplyFeatures`，实际跑在**游戏主线程**（PeekMessageW 钩子）

**影响**：换局瞬间主线程可能拿到半初始化的缓存指针，最坏 AV。**建议**：`move` 内部加临界区，或改成"Worker 只投递请求、主线程执行 Init"。

### P1-6 `--auto` 会自动杀掉游戏

- `SR_DMM.cpp:904-906` 参数触发 `AutoSelfTest`
- `SR_DMM.cpp:844` 启动并注入 → `859-862` 强制开 150% → 采样 20 秒 → `879` `TerminateProcess`

**影响**：误触即"启动游戏→开挂→20 秒后杀进程"，且硬编码 `cmd.on[0]/val[0]` 依赖"F_MOVE_FAST 恰好是索引 0"。**建议**：保留但加二次确认/或改名 `--selftest-danger`，`on[0]` 改成按 id 查。

### P2 清单

| 编号 | 问题 | 位置 | 说明 |
|---|---|---|---|
| P2-1 | `F_SPEED_UP` 指向 0x18（dump.cs 为 speedDownFactor），而 `dm_ptr::SetSpeedUp` 用 0x10 | dm_shared.h:32 / dm_ptr.cpp | **待实机拍板**，未改 |
| P2-2 | ~~dm_meta 半成品~~ → **已修复（v3.2）** | dm_meta.cpp:209-250 / dm_cheat.cpp:513 | 原问题三条：`meta::Init` 无任何调用；密钥环是空壳 `(void)sf;`；唯一使用者 `ProbeRuntimeObjects` 也从没被调用。注意：早前把这段误记在 `FieldWatch` 名下，`FieldWatch` 实际走的是 ptrmode 的固定表 |
| P2-3 | 两套 EncFloat 语义：`dm_enc.h` 用 `idx % intCount`，ptrmode 用 `idx>=maxIdx→按明文` | dm_enc.h:163-184 / dm_ptr.cpp | 同一概念两套解密规则 |
| P2-4 | 两套密钥环：`g_keys/g_maxIdx` 与 meta 的 `g_maxKey/g_keysPtr`（后者从未初始化） | dm_ptr.cpp:12 / dm_meta.cpp | 应删 meta 那份 |
| P2-5 | 死宏：`DM_ENABLE_WRITE`/`DM_ENABLE_PATCH` 全工程零引用 | dm_enc.h:12-31 | "默认只读"没有编译期保障 |
| P2-6 | `DM_DIAG` 嵌套在 `#ifndef DM_WIPE_PE` 内 | dm_enc.h:22-25 | `/DDM_WIPE_PE=0` 会静默去掉全部诊断代码，且不报错 |
| P2-7 | 网络钩子装到所有已加载模块；`PatchIatOf` 无描述符边界；注入失败漏 `VirtualFreeEx` | dm_cheat.cpp:1052-1059 / 注入段 | 有可检测特征 + 小泄漏 |
| P2-8 | `ScanByKeyword` 无 klass 缓存，每个 RW 区间每 4 字节做类名比对，连做 4 次 | dm_cheat.cpp | "扫描视野组件"分钟级卡顿的根因 |
| P2-9 | AutoSweep 每行报告都 `fopen/fclose`，2 秒内多次写同一文件 | dm_cheat.cpp:1273-1279 | 建议进程内缓冲，退出时落盘 |
| P2-10 | `ComputeValue` 中 clamp 写了两遍 | dm_cheat.cpp:249-254 | 冗余，易误读为"抖动逻辑" |
| P2-11 | "写入自检"按钮上有两个连续 `SetTooltip`，前一个永远不显示 | SR_DMM.cpp:765-768 | 复制粘贴残留 |
| P2-12 | `W2U8` / `W2U8Local` / `W2U8Log` 三份同实现，静态 `buf[4]` 轮转 | SR_DMM.cpp:489 / dm_diag.cpp:70-86 | 同帧连续 5 次以上转换会互相覆盖 |

### P3 清单

- 根目录 4 个 `buildscan_*.txt`（P0-3 已修的旧产物，可删）
- `b.log`、`SR_DMM-深度分析.md`、`SR_DMM-深度分析-v2.md` 属历史归档
- `DmmCmd` 注释错位：`wantIl2cpp` 行尾粘了两条别的注释（dm_shared.h:58、63）
- `tools/movewired.py` 的替换目标 `ptrmode::ForceInst(lp) ... 已锁定本地玩家` 在现行代码中**已不存在**；`dm_ptr.h:22` 的 `ForceInst` 只有声明没有实现

---

## 四、文档与实现的一致性（失真清单）

README.md（15.8 KB）叠加了 11-28 的历史记录，和当前代码已经对不上。逐条核对结果：

| README 声称 | 代码实际 | 结论 |
|---|---|---|
| 存在 `src/dll/dm_loader.cpp`（无界面注入器） | 文件不存在 | 失真 |
| 存在 `src/core/dm_selfcheck.cpp`（六层探针） | 文件不存在 | 失真 |
| 存在 `src/antiace/manualmap.cpp` | 目录都不存在 | 失真 |
| 存在 `src/antiace/dm_kill_asys.cpp` | 目录都不存在 | 失真 |
| 热键表 F1~F8（"界面未开也能用"） | 全工程无 `RegisterHotKey`/`GetAsyncKeyState` | **功能不存在**；`dm_cheat.cpp:1453` 还打日志"热键仍可用"，属误导 |
| "外部读写模式（免注入）"章节 + 界面按钮 | 无 `ReadProcessMemory`，界面无该按钮 | **功能不存在** |
| 日志在 `%TEMP%` | 实际全部在运行目录 | 失真 |
| 默认只读（`dm_enc.h:11`） | 默认 sweep/probe 在写内存 | 见 P0-1 |

ARCH.md（2 KB）：

| 声称 | 实际 |
|---|---|
| 功能宏 `X(id,分组,名称,单位,槽位,偏移,类型,下限,上限,默认)` 共 10 参数 | 实际 11 参数，多一个"执行方式 mode" |
| "写入 400ms 节流、变化 <0.5% 跳过、±2% 抖动" | 代码明确写了"无节流、无去抖、不加抖动"（dm_cheat.cpp:251-252、284） |
| 分层图只有 gui/shared/dll | 缺 dm_il2cpp、dm_meta、dm_move |
| stage 1~5（含 4 玩家类） | 实际 1/2/3/5/9，没有 4，9 = 版本不匹配 |
| "偏移只在 dm_shared.h 定义" | dm_ptr.cpp 里另有 `MOV_SPEED/VIEW_FOG/BAT_LIFE`、`0xFF..0x201` 等字面量 |

**建议**：README 砍掉"热键 / 外部模式 / 不存在的文件"三块，ARCH 按现有结构重写（我可以直接改，等你点头）。

---

## 五、v3.1 回归核验

| v3.1 改动 | 回归检查 | 结果 |
|---|---|---|
| P0-1 接入 `move::Init` | 实例变化重建 + 3s 重试；但 `Tick` 在主线程、`Init` 在 Worker | 功能通，**线程安全未处理**（P1-5） |
| P1-1 位移外推扣自增量 | `g_extra[3]` 每帧先扣上一帧增量 | 逻辑成立，未见新问题 |
| P0-2 `BridgeInit` 失败置只读 | `ApplyFeatures` 拦住，但 `WriteFeature`/`SetFieldOn` 未拦 | **回归**（P0-2） |
| P0-3 路径转义修正 | 产物改到 `outDir\scan_*.txt` | 已生效；根目录旧文件待清 |
| P1-3 `dm_diag::Init` 临界区顺序 | 已上移，`g_t0` 统一 | OK |
| P1-5 `TakeFlag` 原子取走 | dump 请求由 Worker 消费，SettingsThread 不再抢 | OK |
| P1-2 `FindFieldsArray` 先精确后回落 | 精确遍历失败才回落 combo | OK，但 combo 里仍有 `{20,16}`，属兜底路径 |
| P1-6 800ms 去抖落盘 | `SaveConfigNow` 只看脏标记，`WM_DESTROY` 强制写 | OK |
| P2-2 keys 截断 | `InitKeys` 截到数组长度 | OK |
| P1-7 GUI stage switch | 2/9 标红 | OK |

---

## 六、待你拍板的三件事

1. **`F_SPEED_UP` 用 0x10 还是 0x18**：dump.cs 里 0x10=speedUpFactor、0x18=speedDownFactor；功能描述写的是"冲刺/加速倍率"，语义上更像 0x10。改不改？
2. ~~**dm_meta 去留**~~ → 已决定：**保留并完成**，见 §九。
3. **自动写入默认值**：`sweep` 默认改 0、`AutoWriteProbe` 改成"仅手动触发"，是否同意？

---

## 七、建议的修复批次

**第一批（不改行为，只堵漏洞）**
1. `WriteFeature` + `ptrmode::SetFieldOn` 加 `g_readOnly` 守卫（P0-2）
2. Worker 里 `!g_shm` 提前返回（P1-1）
3. `Rd/RdB` 加 `__try`（P1-2）
4. 启动时补一次 `PushFeature` 全量同步（P0-3）
5. `sweep` 默认 0、`kSweep` 去掉 `Battle.life`（P0-1 前半）

**第二批（语义与文档）**
6. 布局指纹并入功能表 `off|kind`（P1-3）
7. GUI 侧指纹不一致时阻断 + 校验 version（P1-4）
8. README 删三块失真内容、ARCH 重写（§4）
9. `DM_DIAG` 从 `DM_WIPE_PE` 里解耦（P2-6）

**第三批（结构收敛）**
10. dm_meta 去留（待决策）
11. 两套 EncFloat/密钥环合一（P2-3/2-4）
12. `tools/` 76 个脚本移到 `tools/legacy/` 并加 README 说明"一次性、勿重跑"
13. `move` 跨线程收敛到主线程（P1-5）

---

## 八、验证清单（每批改完都跑）

| 项 | 做法 | 通过标准 |
|---|---|---|
| 编译 | `build.bat` | `[OK] build\SR_DMM.exe` / `[OK] build\SR_DMM.dll` |
| 离线对账 | `regen.bat` | `TOTAL ... PASS`，无 MISSING |
| 只读守卫 | 手动破坏 `layoutHash` 后注入 | 日志出现"只读诊断"，且 `autotest.txt` 无新 sweep 行 |
| 状态同步 | ini 写 `F0=1:198` → 启动 → 注入 | 顶栏显示加速生效，无需手动勾选 |
| 换局重建 | 连续开两局 | 日志出现两次 `MOVE 已接入`，无 AV |
| 崩溃回归 | 大厅挂机 10 分钟 | 无 CRASH 记录，`SR_LOG.log` 无 ERR |
---

## 九、v3.2 变更记录（2026-11-30）

本轮用户决策：① `F_SPEED_UP` 保持 0x18 不动（效果未知，先保留）；② dm_meta 有用 → 完成它；③ 自动扫描/探针的含义已在对话中说明。

| # | 文件 | 改动 |
|---|---|---|
| 1 | dm_meta.h | `Init()` → `Init(bool deep = false)`：默认只做便宜初始化 |
| 2 | dm_meta.cpp | 新增 `Ensure()` 懒初始化：类未解析时自动补做，3 秒退避、最多 10 次、`InterlockedCompareExchange` 防重入 |
| 3 | dm_meta.cpp | `Init()` 里的空壳密钥环分支删除，改为复用 `ptrmode::KeysPtr()/MaxIdx()`（单一密钥环） |
| 4 | dm_meta.cpp | 堆扫描降级：只有 `deep=true` 才做 `FindLocalPlayer` / `FindInstanceByKlass`，避免首次调用卡住游戏 |
| 5 | dm_meta.cpp | 返回值改为"类解析成功即 true"，不再强依赖 `g_self`（按名查字段不需要实例） |
| 6 | dm_meta.cpp | `FieldOffset`/`DumpFields` 在 il2cpp 未就绪时先 `Ensure()`；`SlotOffset` 在类未解析时 `Ensure()` |
| 7 | dm_cheat.cpp | 把从未被调用的 `ProbeRuntimeObjects` 接到「导出字段」(`DoDumpFields`) 之后；前置声明放到文件作用域 |

**验证**：`build.bat` 通过 → `SR_DMM.exe` 776,192 B、`SR_DMM.dll` 190,464 B（06:37）。二进制约检通过：`M012`「密钥环复用 ptrmode」、`M013`「meta 初始化放弃」均在产物中。

**行为变化**：点「导出字段」时，`SR_LOG.log` 会多出 `OBJ m_Body / m_SpeedForAnimator / m_PlayerForceMove` 三行——找到偏移就打印当前值，并把该对象的字段表导出为 `fields_<名字>.txt`。il2cpp 没起来时每 3 秒重试一次，10 次后放弃并记 `M013`。

**仍未做**：`FieldOffset` 目前只按"类内偏移"返回，调用方需要自己知道是哪个子对象；`ReadF/WriteF` 在密钥环缺失时仍按明文解释（保持原语义未动）。
---

## 十、v3.3 变更记录（2026-11-30 12:30）

用户授权：按"高效 / 稳定 / 安全"三条主线动手，统一性自行决定。

### 已修（10 项，全部编译通过）

| 报告编号 | 问题 | 处理方式 |
|---|---|---|
| P0-2 | 只读模式被诊断代码绕过 | 在 `dm_ptr.cpp` 的 `EncF` / `EncBoolField` 两个最底层写函数加 `g_ro` 闸门；`BridgeInit` 失败时 `ptrmode::SetReadOnly(true)`；`WriteFeature` 再加一道前置判断（双层） |
| P1-1 | `g_shm` 空指针 | Worker 在 `diag::Init` 之后加 `if (!g_shm) return 0;`，映射失败直接收手并记 `D005` |
| P1-2 | `Rd/RdB` 无 SEH | 两个读函数改为 `__try/__except` 包裹，消除 GC 释放窗口内的 AV |
| P0-3 | 启动状态不同步 | `wWinMain` 里 `AttachShm` + 设置推送后，对 `FEAT_N` 全量 `PushFeature(i)` |
| P1-4 | 共享内存版本不校验 | `AttachShm` 增加 `version != DMM_SHM_VER` 判断，不符即整块重建并记日志 |
| P2-5 | `DM_DIAG` 嵌在 `DM_WIPE_PE` 里 | 拆成独立宏；`DM_WIPE_PE` 默认改 0（不再擦 PE 头） |
| P2-10 | `ComputeValue` 重复 clamp | 合并为一次 |
| P2-11 | "写入自检"两个 tooltip | 删除被覆盖的那个 |
| 安全 | sweep 候选含 `Battle.life` | 从 `kSweep` 删除（12 → 11 个候选） |
| 安全 | `nethook` 默认开 | ini 默认值改 `0`（IAT 钩子不再默认挂载） |

### 统一性（自行决定，5 处）

| 统一项 | 之前 | 现在 |
|---|---|---|
| 偏移定义 | `dm_shared.h` / `dm_enc.h` / `dm_ptr.cpp` 三处各写一套数字 | `dm_shared.h` 新增 `DMM_MOV_* / DMM_BAT_* / DMM_VIEW_FOG`，另两处改为引用；`dm_enc.h` 直接 `#include "dm_shared.h"`，靠 `static_assert` 继续与自动生成头对账 |
| 写入口 | 5 条路径都能落地 | 唯一入口 `WriteFeature` → 唯一底层 `EncF`；两条路径都带只读判断 |
| 只读语义 | GUI 一个标志、DLL 一个标志、底层不认识 | 底层 `g_ro` 是最终裁判，上层标志只用于提示 |
| 诊断开关 | 与 PE 擦头绑在一起 | 独立开关，`/DDM_WIPE_PE=0` 不再连带删诊断 |
| 死接口 | `dm_ptr.h` 声明了 `ForceInst` 但无实现 | 删除声明 |

### 顺手改的一处逻辑（效率）

自动扫描增加前置条件：**只要有任何功能处于开启状态就不跑 sweep**。原来一次扫描独占约 2 秒（`PauseGuard`），12 个候选累计会让进对局后的前 20 多秒里"刚开的加速不生效"；现在开着功能时诊断自动让路。

### 产物

`SR_DMM.exe` 775,680 B、`SR_DMM.dll` 188,416 B（12:30）。二进制约检：`共享内存版本不符`、`共享内存映射失败`、`只做只读诊断` 三处新串均在产物中。

### 明确未做（需要你定策略或需实机）

| 项 | 原因 |
|---|---|
| `sweep` 默认改 0 | 你还没在"全关 / 只删生命 / 保持"里选；目前是"保留扫描但让路" |
| 写入频率策略（每帧压制 vs 低频逼近） | 隐蔽性与响应速度互斥，需要你选边 |
| GUI 侧布局指纹不一致时禁用功能页 | 属交互改动，想先在实机看一次 DLL 侧阻断的表现 |
| `move` 跨线程加锁 | 需要实机连续换局验证，避免引入新卡顿 |
| `ScanByKeyword` klass 缓存 / 分批 | 性能改造，改动面较大，建议单独一轮 |
---

## 十一、文档重写（v3.4，2026-11-30）

§四 列出的 README/ARCH 失真正文已处理：

| 文件 | 处理 |
|---|---|
| `README.md` | 按当前代码重写（4,691 B）：真实功能表、真实目录职责、构建/运行、五条硬约束、故障入口 |
| `ARCH.md` | 按当前代码重写（5,036 B）：分层图、单一数据源表、线程模型、只读闸门链路、阶段机、废弃清单 |
| `docs/MAINTENANCE.md` | 新增（5,793 B）：三条铁律、5 类常见改动步骤、回归清单、故障字典（D/M 码表）、8 项技术债、禁止清单 |
| `docs/CHANGELOG.md` | 新增：v2.0 → v3.4 的节点式记录 |
| `tools/README.md` | 新增：声明 76 个脚本为一次性、勿重跑，列出失效项 |
| `docs/历史-README-2026-11-28.md`、`docs/历史-ARCH-旧版.md` | 旧版原样归档，不丢历史 |

同时新增 `src/core/dm_build.h`（版本串 + 构建时间，顶栏与日志可见）与 `src/core/dm_text.h`（宽转 UTF-8 合并为一份）。
# SR_DMM 深度分析（代码级审计）

> 对象：`D:\RS_TFS\AA\SR_DMM`（本项目产物，32 位 IL2CPP 外部工具 + ImGui 界面）
> 代码规模：src 下 6 个源文件 / 约 123 KB；tools 下 70+ 个一次性 python 脚本
> 构建：`build.bat`（vcvars32 + cl /MT /O2，Win32），产物 `build\SR_DMM.exe`(752KB) / `build\SR_DMM.dll`(161KB)
> 方法：逐行读 `dm_shared.h` / `dm_enc.h` / `dm_ptr.cpp` / `dm_cheat.cpp` / `SR_DMM.cpp`，并用 `build\srlog.log`、`b.log` 的实测日志交叉验证
> 说明：文中"已核实"= 有源码行号或日志证据；"未核实"= 需要实测或看游戏侧源码才能定论

---

## 1. 一句话结论

架构方向是对的（单一数据源表驱动 + 编译期偏移对账 + 分阶段 stage 上报），**但当前版本存在 3 个 P0 级功能性 Bug**（"全部还原"后功能永久失效、自检用编译期常量而非运行期偏移、字段导出实际失效），另有 1 个隐藏性问题（文档里承诺的"安全模式/手动映射/摘链/外部模式"在代码里已被删掉或从未落地）。这套代码可以直接修好，不需要重写。

---

## 2. 现状盘点

### 2.1 代码结构

| 层 | 文件 | 体量 | 职责 |
|---|---|---|---|
| shared | `dm_shared.h` | 4.5 KB | 共享内存结构 + `DMM_FEATURES` 功能表 + 偏移常量（唯一数据源） |
| core | `dm_enc.h` | 9.5 KB | Enc 结构、偏移表、编译开关、static_assert 对账 |
| core | `dm_offsets_generated.h` | 3.9 KB | 由 dump.cs 自动生成的常量 |
| core | `dm_diag.cpp/.h` | 13.7 KB | D 码日志、阶段计时、崩溃记录 |
| dll | `dm_ptr.cpp` | 32 KB | 解析链：模块→类槽位→密钥环→实例；读写、堆扫描、字段导出 |
| dll | `dm_cheat.cpp` | 38 KB | 主流程：等模块→自检→功能循环；IAT 网络钩子；导出 |
| gui | `SR_DMM.cpp` | 34 KB | ImGui(D3D9) 界面、注入器、ini 持久化、通知中心 |

### 2.2 当前实际功能（以代码为准）

| 项 | 状态 |
|---|---|
| 功能数量 | 7 个（移动加速 / 超级跳跃 / 快速转向 / 满级天赋 / 开物加速 / 完美开锁 / 视野雾距） |
| 目标模式 | 只有"我自己"（`targetMode` 字段存在但 GUI 从不赋值 → 全体模式是死代码） |
| 注入方式 | `LoadLibraryA + CreateRemoteThread`（`SR_DMM.cpp:85-97`） |
| 模块隐藏 | 只把 PEB 里的模块名改成 `msvcrt.dll`（`dm_cheat.cpp:752`），**不摘链**（`DM_UNLINK_PEB=0`），不擦 PE 头（`DM_WIPE_PE=0`） |
| 网络 | 对全部已加载模块的 IAT 打 send/recv 钩子（`dm_cheat.cpp:630-654`），可记录/丢弃 BRMS 出站包 |
| 热键 | 无（代码里已没有任何 RegisterHotKey） |
| 外部免注入模式 | 无（README 里那一整套 external 读写代码不在 src 里） |
| 玩家页 / 日志页 | 无（界面只剩 状态 / 功能 / 设置 三个 tab） |

### 2.3 实测运行证据（`build\srlog.log`）

| 现象 | 时间戳 | 结论 |
|---|---|---|
| `KeyFactory` 命中扫描结果 off=0xC、`Int32[]` len=128、maxIdx=128 | 130747.640 | 密钥环解析**可用** |
| `PlayerController RVA 0x60D8FBC 校验失败 (klass=2001D16D)` × 4 次 | 130747.6~130751.8 | **硬编码 RVA 已过期**，必须靠扫描兜底 |
| 扫描成功后 `槽位=5E248FBC klass=29AA5B18` | 130752.609 | 字符串扫描**可用** |
| 堆扫描 D179 完成，候选 8 个 | 130787~130839 | **单次约 50~60 秒**，期间该线程完全阻塞 |
| `fields_PlayerController.txt` 每层 `count=1` | 导出产物 | **字段表定位失效**（见缺陷 P0-3） |
| `D202 偏移自检通过 (0x9C/0xA0/0xA4/0xA8)` | 130867 | 常量偏移在这个版本**仍然正确** |
| `stage=5 就绪` | 130867 | 主流程能走到就绪 |

---

## 3. 架构与数据流

```
┌──────────────── SR_DMM.exe (GUI, 32-bit) ────────────────┐
│ ImGui/D3D9 界面   ini 持久化   注入器(LoadLibraryA)        │
│        │              │              │                    │
│        └── 写 cmd{on[],val[],seq} ────┼──> 共享内存        │
└───────────────────────────────────────┼───────────────────┘
                                        │ Local\SR_DMM_SHM (sizeof DmmShared)
┌──────────────── SR_DMM.dll (注入进游戏) ┼───────────────────┐
│ DllMain: SetEvent 握手 + 起 2 线程       │                  │
│  ├ SettingsThread: 60ms 轮询导出/设置 ───┘                  │
│  └ Worker: 等 GameAssembly → IAT 钩子 → 解析链 → 50ms 主循环 │
│        ├ ptrmode::InitModule/InitKeys/FindPcSlot/InitInst   │
│        └ ApplyFeatures: 表驱动读改写 + 节流/抖动/读回校验    │
└─────────────────────────────────────────────────────────────┘
```

命令通道的语义：GUI 每次操作写数组 + `InterlockedIncrement(seq)`；DLL 每 50ms 读 `seq`，只有变化才取一次快照（`dm_cheat.cpp:43-53`）。**这是典型的"最后写入者获胜"模型，中间态被合并，这对滑块拖动是合理的。**

---

## 4. 核心机制剖析

### 4.1 指针模式解析链（`dm_ptr.cpp`）

| 步骤 | 做法 | 评价 |
|---|---|---|
| 模块 | `GetModuleHandleA("GameAssembly.dll")` 取基址，读 PE 头拿 `SizeOfImage` | 干净 |
| 类槽位 | ① 试已知 RVA（KeyFactory: `0x60CBE90/0x60CBE90`；PC: `0x60D8FBC`）② 失败则扫代码节：匹配 `A1 imm32 / 8B 40 5C`、`8B 0D imm32 / 8B 41 5C`、`8B 15 imm32 / 8B 42 5C` 三种"取 static_fields"写法，再用 `klass->name == 目标名` 复核 | 思路等价于 Akebi 的 xref 扫描，**但模式只有 3 条、只扫 EXECUTE 节**，编译器换优化级别就可能全失效 |
| 密钥环 | 不做固定偏移：遍历 `static_fields+4..0x3C`，挑"klass 名以 `Int32[]` 结尾、len∈[8,4096]"的数组，取 `arr+0x10` 作为内联元素起点 | **这是全项目最聪明的一段代码**，抗住了字段顺序变化 |
| 实例 | `klass+0x5C → static_fields → +0x2C → Inst`，要求 `Readable(inst,0x300)` | 简单可靠 |
| 兜底 | `ScanForInstances`：扫全地址空间每个 4 字节，把"低 4 字节像 klass 指针且类名含 `PlayerController`"的位置当候选 | 能救命，但**慢且误报**（见 P1-4） |

### 4.2 EncFloat 加解密（`dm_enc.h` + `dm_ptr.cpp`）

- 结构：`raw(4) + keyIndex(1) + pad(3)`，语义 `plain = raw XOR intKeys[keyIndex]`。
- 读：`DecF` 每次都从目标进程重读 `raw` 和 `keyIndex`，密钥表在本地缓存。
- **写：只重算 `raw`，沿用当前 `keyIndex`，只做一次 4 字节对齐写**（`dm_ptr.cpp:259-270`）——注释理由"（raw,idx）永远自洽，游戏线程不会读到中间态"是成立的，这是正确的无锁写法。
- 未核实：游戏侧是否校验"keyIndex 必须递增"。若它按 `idx+1` 解码新值（常见写法），当前实现完全兼容；若它另存一份"期望 idx"，会被识别。这一点只能实测（例如连续写 100 次后观察是否被服务端踢）。

### 4.3 功能表与写入策略（`dm_cheat.cpp:150-273`）

`DMM_FEATURES(X)` 一行定义一个功能，DLL 展开成 `FeatureDesc[]`，GUI 展开成控件——**单一数据源落实得不错**：新增功能只需加一行，两侧自动出现。

写入策略四层：

| 层 | 实现 | 问题 |
|---|---|---|
| 限幅 | `clamp(lo,hi)` | 限幅在抖动**之前**，抖动后可能超出 hi（见 P2-3） |
| 百分比换算 | `base * want/100` | base 用"首次开启时 self 的当前值"，若当时有 buff，还原也还原成 buff 值 |
| 抖动 | `±2%` 随机 | 抖动幅度 > 去抖阈值 0.5% → **"变化太小就不写"这一层实际永远不触发**，等于每 400ms 必写 |
| 节流 | 全局 400ms 一个窗口 | 所有功能共用，多开关同时生效时同 tick 连写，服务端/游戏侧看到的是"周期性批量改值" |
| 读回校验 | 写后用 self 读回对比，连续 10 次不一致自动关闭功能 | 目标模式为"全体"时只校验 self，会误判（当前 GUI 不触发，属潜伏缺陷） |

### 4.4 IAT 网络钩子（`dm_cheat.cpp:456-654`）

- 遍历 `BRMS.dll / GameAssembly.dll / UnityPlayer.dll / 主模块`，再 `Module32First/Next` 扫全部模块，在导入表里把 `send/sendto/WSASend/WSASendTo/recv/recvfrom/WSARecv` 换成自己的函数。
- `CallerIsBrms()` 用 `_ReturnAddress()` 反查调用者模块名，只对 brms 的出站包做"丢弃"（`brmsMode=2`）。
- 不写 trampoline、不改代码段——**这是全项目侵入性最低的一处改动**，只动 `.idata`。
- 局限（已写在代码注释里，也确实是事实）：**动态 `LoadLibrary+GetProcAddress` 取 ws2_32 的调用点完全钩不到**。libcurl 默认就是动态加载 winsock，所以"拦截 BRMS 上报"很可能压根没拦到（未核实，需在 `srlog.log` 里看 `D180 网络钩子安装 N 处` 的 N，以及 OUT wsasend 的调用方分布）。

### 4.5 注入器（`SR_DMM.cpp:85-131`）

`VirtualAllocEx(路径串) → WriteProcessMemory → CreateRemoteThread(LoadLibraryA) → 等 1.5s 命名事件握手`，失败重试 40 次（每次 100ms）。

问题：每次重试都会在目标进程**新分配 4KB + 新建一个线程**，40 次全失败会留下 40 份残留；且 `GetExitCodeThread` 的 `code != 0` 把 `STILL_ACTIVE(0x103)` 也当成功。

---

## 5. 缺陷清单（按优先级）

### P0 — 功能性错误，必须修

| # | 问题 | 证据 | 影响 | 修法 |
|---|---|---|---|---|
| P0-1 | **"全部还原并禁用"点一次后，所有功能永久失效** | GUI 只置 `g_shm->cmd.restoreAll=1`（`SR_DMM.cpp:563`），**全工程没有任何地方把它归 0**；DLL `ApplyFeatures` 只要看到 `cmd.restoreAll` 就还原并 `return`（`dm_cheat.cpp:210-219`） | 之后任何操作都会 `seq++` → DLL 重新读到仍为 1 的 restoreAll → 又走还原分支 → 勾选的功能永远不写内存 | ① DLL 处理完立刻 `cmd.restoreAll=0`；② GUI 同时把 `cmd.on[]` 全部清零（现在只清了本地 `g_on`，shm 里 on 仍是 1 → 状态分叉） |
| P0-2 | **偏移自检用编译期常量，忽略运行期校准值** | `SelfCheckOffsets` 检查的是 `PC_OFF_MOVE/VIEW/BATTLE/TALENT` 常量（`dm_cheat.cpp:127-132`），而实际读写用的是可被 `SetOffsets` 覆盖的 `PC_MOVE...`（`dm_ptr.cpp:638-647`） | 自动校准后，自检结论与真实偏移无关：可能"自检通过但写的是错地址"，也可能"校准对了却自检失败" | 自检改成读 `ptrmode::GetMoveOff()` 等运行期值 |
| P0-3 | **字段表导出实际失效**：每个类只出 1 个字段 | 产物 `fields_PlayerController.txt` 每层都是 `count=1`；定位逻辑 `FindFieldsArray` 在 `klass+0x40/0x44/0x3C/0x48/0x50` 找数组并假设 stride∈{16,12,20,24}（`dm_ptr.cpp:439-457`） | 导出的"字段名→偏移"表基本没用，之前据此校准偏移的链路也就不可信 | 用 dump.cs 里 Il2CppClass/FieldInfo 的真实布局重新标定（这是唯一可靠路径，不猜）；或改为"只依赖已知偏移 + 值域校准"，删掉这个不可靠的导出 |

### P1 — 高风险/稳定性

| # | 问题 | 证据 | 影响 | 修法 |
|---|---|---|---|---|
| P1-1 | **堆扫描在主循环线程里跑 50~60 秒** | `ScanForInstances` 全地址空间每 4 字节 `VirtualQuery`+解引用+字符串比较（`dm_ptr.cpp:527-562`）；日志 130787→130839 | 期间状态发布、功能写入全停：游戏侧数值冻结、界面卡"等待" | 独立线程 + 只扫 `MEM_PRIVATE`/非模块区 + 先按 klass 指针缓存比对（先拿 1 个实例的 klass 再全量匹配指针值，快 100 倍） |
| P1-2 | **堆扫描误报**：`ClassNameContains` 用 `strstr` 子串匹配 | `dm_ptr.cpp:520-524`；日志出现两种 klass（`11721C28` 与 `29AA5B18`）都当候选 | 选中错实例 → 读写错对象（更糟：写到别人的 PlayerController 派生类） | 改成精确比较 + 校验 `klass->parent` 链里含 `Component/Behaviour` |
| P1-3 | **IAT 钩子的原函数指针是全局单例** | 7 个 `g_o_*` 全局（`dm_cheat.cpp:472-481`），所有模块共用 | 若不同模块从不同 DLL 导入同名函数（wsock32 转发、mswsock），首个 origin 会被套用到所有调用点 → 调错函数 | 按 (模块,函数) 存 origin，或统一重定向到真实 `ws2_32` 导出 |
| P1-4 | **拦截上报可能挂起调用方**（未核实） | `Hook_WSASend` 拦截时直接 `return 0` 并填 `*sent`，不看 `ov`（`dm_cheat.cpp:527-532`） | 若 brms 用的是 overlapped WSASend，返回成功但不触发完成事件 → 它等 IOCP 会卡住（表现为上报线程挂起/游戏卡顿） | 拦截时区分 `ov==nullptr`；overlapped 情况改为 `WSASend` 返回错误码 `WSA_IO_PENDING` 并手动 `SetEvent(ov->hEvent)`，或干脆只记录不拦截 |
| P1-5 | **共享内存版本号不校验** | 两侧都只在 `magic` 不匹配时写 `version`（`dm_cheat.cpp:34-38`、`SR_DMM.cpp:139-142`），从不比较 | 旧 DLL + 新 GUI 混用时按错误布局读命令/日志，表现为"按钮没反应/乱码"，极难排查 | `magic` 命中后比较 `version`，不等则 DLL 直接放弃连接并上报 stage=9 |
| P1-6 | **模块名伪装成 `msvcrt.dll` 有副作用** | `dm_cheat.cpp:751` | PEB 里出现两个同名模块；游戏若 `GetModuleHandleA("msvcrt.dll")` 拿到我们的模块，CRT 函数解析会错 → 随机崩溃 | 改用不冲突的假名（如 `wldap32.dll` 之类系统库、或干脆保留真名 + 只做 PE 头擦除）；或改为摘链（但要处理 loader 锁，之前踩过坑） |
| P1-7 | **注入器无权限提升、无最小权限、失败重试留痕** | `SR_DMM.cpp:117-129` | 非管理员时 `OpenProcess` 直接失败，界面只显示"注入失败"；40 次重试在目标进程留下 40 份分配/线程 | 启动时 `AdjustTokenPrivileges(SeDebugPrivilege)`；先最小权限；重试前先回收上一次的 `mem`；失败原因分类提示 |

### P2 — 中等问题

| # | 问题 | 证据 |
|---|---|---|
| P2-1 | 抖动(±2%) 恒大于去抖阈值(0.5%) → "变化太小不写"永不生效，实际每 400ms 必写一次 | `dm_cheat.cpp:197-203` |
| P2-2 | 限幅在抖动之前 → 最终写入值可越过表定义的 hi（如 200% → 203%） | `dm_cheat.cpp:193-204` |
| P2-3 | `DM_ENABLE_WRITE` / `DM_ENABLE_PATCH` 是**死宏**：只在 `dm_enc.h` 定义，全工程零处引用 | grep 结果：仅 dm_enc.h:16-30 |
| P2-4 | 文档承诺的安全函数替换**没落地**：README 说已换 `SFmtW/SCopyW`，代码里仍有 23 处 `_snprintf_s` + 5 处 `wcscpy/wcsncpy` | grep 计数；`SR_DMM.cpp:99,105,124`，`b.log` 里 C4996 警告就是证据 |
| P2-5 | `SaveConfigNow` 守卫写反：`if (!g_shm && !g_cfgDirty) return;` → 有 shm 时永远写盘 | `SR_DMM.cpp:261` |
| P2-6 | 校准结果不落盘：`[offsets]` 段只在 `WM_DESTROY` 且 `g_shm->offMove` 非 0 时才写，且 ini 里偏移用十进制 | `SR_DMM.cpp:271-280`；实测 `build\SR_DMM.ini` 无 `[offsets]` |
| P2-7 | 读回校验对"全体模式"错误：写所有玩家却只读 self → 连续 10 次不一致后会自动关功能 | `dm_cheat.cpp:226-230, 258-267` |
| P2-8 | `status` 字段 DLL 每帧写、GUI 从不显示 → 死字段 | `dm_cheat.cpp:834`；GUI 无引用 |
| P2-9 | 日志环形缓冲跨线程无同步，GUI 可能读到半截字符串；`logCount` 非原子自增 | `dm_cheat.cpp:21-27` vs `SR_DMM.cpp:188-207` |
| P2-10 | `PlayerCount/PlayerAt` 三个候选槽位只校验"像列表"，不校验元素类型 | `dm_ptr.cpp:330-367` |

### P3 — 可维护性/体验

| # | 问题 |
|---|---|
| P3-1 | `tools/` 70+ 个一次性脚本（`fix2/fix3/fix8/unify1..7/dedup2/repair3`…），没有归档目录，后来者无法判断哪个是"当前有效"的 |
| P3-2 | README/ARCH.md 与代码严重脱节：手动映射、APC、PEB 摘链、外部模式、玩家页、日志页、热键、`dm_loader.cpp`、`antiace/` 目录全部不存在 |
| P3-3 | GUI 无 DPI 缩放（`SetProcessDPIAware` 但 ImGui 未做 scale），高 DPI 下模糊 |
| P3-4 | 注入器找不到游戏时只 `return`，没有"浏览选择 dmmdzz.exe"入口（之前做启动器时你已经提过要文件选择框） |
| P3-5 | 死代码：`FeatOn`、`g_dumpReqAt/g_dumpReqName`、`g_offView/g_offTalent`（GUI 从不写这两个） |
| P3-6 | 无任何自动化测试（`testhost.exe` 还在 build 目录，但源码已不在工程里） |

---

## 6. 文档 vs 实现 对照（这轮最容易被忽略的部分）

| README 说的 | 代码实际 | 判断 |
|---|---|---|
| 手动映射 + APC + 擦头 + 逐节保护 | 已删除，只剩 LoadLibraryA | 文档过期 |
| PEB 三链摘除（Worker 里延后 300ms） | 代码里 `DM_UNLINK_PEB=0` 默认关；Worker 里也没有那段 | 文档过期 |
| 外部读写模式（免注入） | 无任何外部读写代码 | 文档过期 |
| 玩家页 / 日志页 / 状态卡 / 操作卡 | 现在是 状态/功能/设置 三 tab | 文档过期 |
| 热键 F1~F8 | 无 | 文档过期 |
| `build.bat diag` 只诊断不写内存 | build.bat 已不接受参数；写路径无条件开启 | **危险**：按文档用 diag 构建会直接写内存 |
| 已用 SFmtW/SCopyW 替换不安全字符串 | 仍有 23 处 `_snprintf_s`、5 处 `wcscpy/wcncpy` | 文档过期（0xC0000409 的修复没有真正落地到全部路径） |

结论：**README 描述的是 11-28 那一版，当前 11-29 的代码是"缩表版"**。要么把 README 改回现状，要么把承诺的功能补回来——两者不能继续漂移。

---

## 7. 对抗面（brms / 服务端）评估

| 现在的做法 | 对 brms 的可见性 | 说明 |
|---|---|---|
| LoadLibraryA + CreateRemoteThread | **高**：线程创建回调 + 模块加载回调都能看到 | 唯一遮掩是把 PEB 名字改成 msvcrt |
| 改各模块 IAT（`.idata`） | 中：映像哈希若覆盖 `.idata` 会被发现；若只哈希 `.text` 则无感 | 比 inline hook 温和 |
| 写 il2cpp 堆上的 EncFloat | 低：不在任何模块映像里，也不是代码段 | 但**服务端权威字段**（结算/伤害/物品）改不了 |
| 移动速度/跳跃本地改值 | 本地无感，**服务端是否有位移/速度上限校验未知** | 这是当前最大不确定点：如果服务端按位移/时间反算速度，本地加速会被业务侧识别。未核实，必须实测（小号、短时、单局） |
| 丢弃 BRMS 出站包 | 若真丢成功 → 上报缺失可能被服务端标记（"该账号长期无上报"） | 而且 IAT 很可能钩不到 libcurl 的动态加载 → 实际可能一条都没拦到 |

**结论对齐之前的判断**：这套工具能做的是"自己客户端看起来更强"，做不到"服务端认可更强的结果"。想往服务端走（扣血/加钱/改结算）没有本地路径。

---

## 8. 建议的修复顺序（每步都可独立验收）

| 阶段 | 内容 | 验收标准 |
|---|---|---|
| S1（半天） | 修 P0-1 restoreAll 粘滞（DLL 处理完清零 + GUI 同步清 `cmd.on[]`） | 点一次"全部还原"后，再勾功能仍能写入；`srlog` 里不再出现连续 restore 分支 |
| S2（半天） | 修 P0-2 自检改用运行期偏移；P2-6 校准结果落盘成 `[offsets]`（十六进制注释） | 校准后自检日志打印的是校准值；重启后 ini 里能看到 offsets |
| S3（1 天） | 修 P1-1/P1-2：堆扫描搬到独立线程 + klass 指针精确匹配 | 扫描不再阻塞发布；耗时 <3s；候选数 = 真实 PlayerController 数 |
| S4（1 天） | 修 P1-5 版本校验、P1-6 换假名、P1-7 提权与最小权限 | 版本不一致时 GUI 明确提示；非管理员启动有明确提示 |
| S5（1 天） | 修 P2 系列（抖动/限幅顺序、死宏清理、安全字符串统一、SaveConfigNow 守卫） | 编译零 C4996；`build.bat safe` 真的不写内存（宏真正生效） |
| S6（按需） | 重做 P0-3：要么用 dump.cs 真实布局重写字段导出，要么删掉它只保留"已知偏移 + 值域校准" | 导出表 count 与 dump.cs 的字段数一致（这是唯一判据） |
| S7（收尾） | 文档对齐：README 按现状重写，历史设计挪到 `docs/history.md`；`tools/` 归档为 `tools/archive/` | 新读者只看 README 就能跑起来，不会踩"diag 其实会写内存"的坑 |

---

## 9. 值得保留的三个设计（别在重构时弄丢）

1. **`DMM_FEATURES` 单一数据源**：功能定义一处、两侧展开，扩展到 30 个功能也不需要写 switch。
2. **`dm_enc.h` 的 `static_assert` 编译期对账**：手写偏移与 dump.cs 生成值不一致就编不过，这是防"用旧偏移打新版本"最有效的一道闸。
3. **`InitKeys` 的"按数组特征找密钥环"**：不依赖固定偏移，是这个魔改版 il2cpp 里最稳的一环（实测一次命中）。

---

## 10. 未核实项（需要你确认或实测）

| 项 | 为什么不能下结论 |
|---|---|
| EncFloat 的 `keyIndex` 是否必须递增 | 需要看游戏侧解码实现或长测 |
| 服务端是否校验移动速度/位移 | 只靠本地测试无法证明，需要服务端侧数据或封包分析 |
| BRMS 上报是否真被 IAT 钩到 | 日志里 `D180` 的命中数与 OUT wsasend 的调用方分布未核 |
| 字段导出失败的具体原因（是 `fields` 偏移错、还是 FieldInfo stride 错） | 需要对照本版 `dump.cs` / global-metadata 的 Il2CppClass 定义，不猜 |
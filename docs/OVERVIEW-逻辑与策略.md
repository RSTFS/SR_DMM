# SR_DMM 逻辑与策略总览

> 目标：一个人接手后，读完这一篇就能说清"它是怎么跑的、为什么这么写、改哪里会炸"。
> 细枝末节看 `ARCH.md`（分层）与 `docs/MAINTENANCE.md`（改动流程、故障字典）。
> 本文写于 v3.4 维护线（P1 结构拆分完成后）。

## 一、一句话定位

`SR_DMM.exe`（32 位 ImGui 控制台）负责界面与配置，`SR_DMM.dll` 注入 `dmmdzz.exe` 后按共享内存里的指令改游戏内存；两边用 `Local\SR_DMM_SHM` 这一段共享内存通信，谁也不直接调对方的函数。

## 二、运行时全景

| 角色 | 载体 | 干的事 |
|---|---|---|
| GUI | `SR_DMM.exe` | 画界面、读写 ini、写命令到 shm、读状态/日志显示 |
| 注入件 | `SR_DMM.dll` | 找指针链、写字段、导出取证、跑自检 |
| 共享内存 | `Local\SR_DMM_SHM`（`DmmShared`，协议 v13） | 命令区 `cmd` + 状态区 + 48 条环形日志 |
| 日志文件 | `SR_DMM.log` / `dm_diag_*.zip` | 崩溃与回归取证 |

**线程模型**（DLL 内）：

| 线程 | 职责 | 注意 |
|---|---|---|
| `Worker` | 等引擎 → 找实例 → 阶段机 → 轮询命令 → 发布状态 | 主循环，`Sleep` 节流 |
| `SettingsThread` | 处理 GUI 的导出/自检/开关切换 | 每 60ms 扫一次 `cmd` |
| 游戏主线程（借用） | `ApplyFeatures` 写内存 | 由 `PeekMessageW` IAT 钩子或窗口 `WM_TIMER` 驱动 |
| 钩子回调 | 网络收发观测、BRMS 解析观测 | 只读统计，不阻塞 |

三个线程之间**不用锁**：所有共享状态都是 `volatile long` + `InterlockedExchange`，写入靠 `PauseGuard`（RAII）临时让出，避免"暂停标志忘了复位导致功能永久失效"。

## 三、启动与阶段机

| 阶段 | 含义 | 处理 |
|---|---|---|
| 1 | 等引擎（`GameAssembly.dll`） | 最多 90s，超时继续等 |
| 2 | 模块异常 | 提示重开游戏 |
| 3 | 密钥/指针未就绪 | 等对局开始 |
| 5 | 就绪 | 正常施法 |
| 9 | 布局/协议版本不匹配 | 进只读诊断，功能全部失效但可导出取证 |

关键判据是**双指纹**：`DmmLayoutHash()`（结构体布局）与 `DMM_SHM_VER`（协议版本）。任一不一致就让 `BridgeInit()` 返回 false，DLL 主动降级为只读——这比"假装成功然后乱写内存"安全得多。

只读降级有**两道闸**：`g_readOnly`（`WriteFeature` 检查）+ `ptrmode::SetReadOnly`（最底层 `EncF`/`EncBoolField` 拒绝写）。启动时还会自检这两道闸是否真的落下（`D010`），正常启动却处于只读会报 `D011`。

## 四、写入链路（核心 6 步）

1. GUI 勾选 → 写 `shm->cmd.on[f]` / `val[f]`，`seq+1`
2. `BridgePoll()` **电平触发**读回全部开关（不是只看 seq 变化，否则消费一次后功能会被当成关闭）
3. `ApplyFeatures(cmd)`：按功能表 `g_fd[]` 逐项
4. `ComputeValue()`：百分比换算 → 限幅 → 不去抖（去抖会让被重算的字段永远不写）
5. `WriteFeature()`：`g_readOnly` / `ptrmode::ReadOnly()` 双检查 → `ptrmode::SetFieldOn()`
6. `EncF()`：`MultiLevelPointer` 解密 + 写入，`Rd/RdB` 全程 SEH

读回验证：写完立刻读一次，偏差超过 5% 记 `g_rbRevert[d.id]++`；Worker 每 5 秒把 `g_rbTotal/g_rbRevert` 推给 GUI，用来判断"到底写进去了没有"。这条统计是排查"勾了不生效"的第一现场。

## 五、状态发布链路

`BridgePublish()` 每次刷新：`ready` / `keysOk` / `maxKeyIndex` / `selfAddr` / `selfLife` / `selfMaxLife` / `selfSpeed` / `selfFog` / `baseSpeed` / `baseFog` + `frame++`。GUI 只认这一份快照，不自己算。

## 六、模块分层（依赖只能单向向下）

| 文件 | 行数 | 职责 | 依赖 |
|---|---|---|---|
| `dm_entry.cpp` | 573 | 反检测、设置线程、主线程调度、`Worker`、`DllMain` | 下面全部 |
| `dm_feature.cpp` | 451 | 功能表、`ApplyFeatures`、自检、校准、扫描探针 | ptr / move / bridge |
| `dm_hook.cpp` | 365 | IAT 级 ws2_32 钩子、BRMS 解析观测、导入表探测 | bridge |
| `dm_probe.cpp` | 125 | BRMS 映像、il2cpp 元数据、字段表、对象探针 | ptr / il2cpp / meta / bridge |
| `dm_bridge.cpp` | 111 | 共享内存、日志、命令、阶段、导出目录、跨模块开关 | 无（最底） |
| `dm_motion.cpp` | 128 | 位置驱动（连点/瞬移） | ptr |
| `dm_ptr.cpp` | 811 | 纯指针读写、只读闸门、堆/类扫描 | enc |
| `dm_il2cpp.cpp` | 324 | il2cpp API 解析与反射 | — |
| `dm_fieldmap.cpp` | 254 | 字段名 → 偏移 | il2cpp |

原则：**上层可以 include 下层，下层绝不 include 上层**。`dm_bridge` 是最底层，`g_shm/g_readOnly/g_paused/g_mtEnabled/g_mtAlive/PauseGuard` 都在这里，是跨模块唯一真值。

## 七、配置与开关

**ini（`SR_DMM.ini`）**

| 段 | 键 | 作用 |
|---|---|---|
| `[features]` | `F0=1:198.0` … | 功能默认开关与数值 |
| `[offsets]` | `ver/move/battle/life` | 上次自动扫描得到的偏移缓存 |
| 设置段 | `nethook / netlog / brms / sweep / wtrace / mthook` | 网络钩子、日志、上报拦截、自动扫描、写入追踪、主线程调度 |

**编译期宏（`src/core/dm_enc.h`）**

| 宏 | 默认 | 含义 |
|---|---|---|
| `DM_DIAG` | 1 | 诊断探针（扫描/字段监视）编译进来 |
| `DM_ENABLE_WRITE` | 0 | 总写入开关，0 = 只读构建 |
| `DM_HIDE_NAME` | 0 | 伪装模块名（有副作用，关） |
| `DM_WIPE_PE` | 0 | 擦 PE 头（非标准镜像本身就是特征，关） |
| `DM_UNLINK_PEB` | 0 | 从 PEB 模块链摘除（关） |
| `DM_ENABLE_PATCH` | 0 | 代码段补丁（关） |

## 八、诊断体系

| 产物 | 内容 | 用途 |
|---|---|---|
| `SR_DMM.log` | `D001`~`D280` 编号日志 | 按编号定位是哪个环节 |
| `autotest.txt` | 自动扫描分类结果 | 判断字段是"可持续/被重算/无响应" |
| `scan_*.txt` | 视野组件（FogView/MiniMap/Vision/Visible） | 找视野相关类 |
| `fields_*.txt` | 实例链、堆实例、类字段表 | 对偏移、找新字段 |
| `brms_imports.txt` | BRMS 运行时导入表 | 决定拦截挂哪层 |
| `brms_dump_*.bin` / `il2cpp_meta_*.dat` | 运行时镜像 | 静态分析输入 |

编号规则：`D0xx` 启动/通道，`D1xx` 偏移与导出，`D2xx` 钩子与探测，`D0xx5/D009` 降级。看日志先看首个 `ERR`，再倒查前一条 `D1xx`。

## 九、策略（为什么这么写）

1. **机械搬移，不改逻辑**：拆文件只做"剪切 + 去 static + 加 extern"，diff 里不出现行为改动，出问题一眼能看出来。
2. **单点真值**：偏移只从 `dm_shared.h` 宏出，跨模块状态只从 `dm_bridge` 出；代码里不出现第二份魔法数。
3. **可回滚**：一次提交一件事，中文提交信息写"改了什么/为什么"，任何一步都能 `git revert`。
4. **门禁靠脚本，不靠自觉**：`verify.bat` 编译 → 产物 → 版本串，涉及偏移再跑 `full`；通过才算完。
5. **不猜**：结论必须有源码、dump 或实机日志支撑；测不了的在文档里标"待实机"，不写成结论。
6. **安全默认值**：所有隐蔽手段（擦头/摘链/改名/补丁）默认关，只读降级默认开——出问题时宁可少功能，也不能乱写内存。

## 十、已知边界

| 边界 | 说明 |
|---|---|
| 只改客户端 | 服务端权威字段（金币/结算/他人生命）不碰，写了也是假的 |
| 偏移会过期 | 游戏更新后靠 `regen.bat` + 扫描回退；扫描失败就吃上次缓存 |
| 自动扫描有开销 | 逐 4 字节比对类名，分钟级阻塞，所以"有功能开着就不跑" |
| 写入频率未定策略 | 现在每帧压制（跟手），隐蔽模式（低频逼近）还没做 |
| `F_SPEED_UP` 语义存疑 | 0x18 是 `speedDownFactor`，是否真影响冲刺待实机确认 |

## 十一、变更索引

| 版本 | 主题 |
|---|---|
| v3.2 | 接通 `dm_meta`，字段名→偏移可用 |
| v3.3 | 只读闸门下移、SEH 全覆盖、协议版本校验、启动全量推送 |
| v3.4 | 维护性改造：版本串、日志首行、`verify.bat`、文档重写、脚本归档 |
| 维护线 | 纳入 git；拆出 `dm_bridge` / `dm_probe` / `dm_hook` / `dm_feature`，`dm_entry` 1386 → 583 行 |

# SR_DMM 路线图（2026-11-30 起）

> 这份文档是给"下一个动手的人"看的作战地图，也是我自己的任务清单。
> 原则：每一阶段都必须能独立编译、回归通过、可单点回滚；不做"大爆炸式重写"。

## 现状快照

| 项 | 现状 |
|---|---|
| 版本 | `v3.4`（`src/core/dm_build.h`，版本串写进 GUI 顶栏与 DLL 首行日志 `D001`） |
| 结构 | 32 位 IL2CPP：`SR_DMM.exe`（ImGui GUI）+ `SR_DMM.dll`（注入件），共享内存 `Local\SR_DMM_SHM` 协议 v13 |
| 源码 | 30 个源文件 + `tests\test_main.cpp`；DLL 侧最大单文件 `dm_entry.cpp` 583 行，其次 `dm_dump.cpp` 336 行 |
| 产物 | `build\SR_DMM.exe` 776,704 B / `build\SR_DMM.dll` 188,416 B |
| 版本控制 | git 已启用（`.gitattributes`：`* -text`，`*.bat eol=crlf`）；每块改动一次提交 |
| 回归 | `verify.bat full` 六步：构建 / 产物 / 版本串 / 编码 / 偏移再生成 / 离线单测，第 6 步后追加负例回归（约 100 s） |
| 编码 | 源码 UTF-8 带 BOM + LF，`.bat` 无 BOM + CRLF，规则见 `.editorconfig` |
| 已完成拆分 | `dm_bridge`（共享内存桥）、`dm_probe`（导出与探测）、`dm_hook`（网络钩子）、`dm_feature`（功能表与自检） |

## 指导原则

1. **先稳住再变快**：任何结构性改动不得改变运行时行为，diff 只允许"搬移 + 改名"。
2. **一处真值**：偏移只从 `dm_shared.h` / `offsets.tsv` 出，代码里不出现魔法数。
3. **可回滚**：一次提交一件事，能 `git revert` 单点撤销。
4. **不猜**：结论必须有源码、dump 或实机日志支撑，测不了的就标"待实机"。

## 阶段总览

| 阶段 | 目标 | 关键结果 | 验收 | 估算 |
|---|---|---|---|---|
| P0 稳定 | 不崩、不静默失效 | SEH 与只读闸门全覆盖；异常路径有日志 | `verify.bat` PASS + 连续 3 局无崩溃 | 1–2 轮 |
| P1 结构 | 职责单层，一个文件一件事 | 钩子/导出/写入自检各自成文件；主流程只剩调度与生命周期 | 编译零 error，行为零变更 | 2–3 轮 |
| P2 正确性 | 偏移与字段可复现 | 偏移全量核对进 `verify.bat full`；指纹覆盖功能表 | 重生成后 35/35 通过 | 1–2 轮 |
| P3 体验 | GUI 能自解释 | 功能分组 + 写入频率可见 + 一键诊断包 | 不看文档能完成"注入→开功能→导出" | 2 轮 |
| P4 隐蔽 | 降低被检测面 | 线程/模块/PE 处理收敛到一处开关 | 无新增可疑句柄与模块链残留 | 1–2 轮 |
| P5 工程 | 交付可重复 | 发布打包脚本 + 语义化版本 + CHANGELOG 门禁 | 一条命令产出可分发 zip | 1 轮 |
| P6 功能 | 补完已知语义空白 | `F_SPEED_UP` 语义定论；写入频率策略落地 | 实机效果可复述、可复现 | 2 轮 |

## P0 稳定（优先做，风险最低收益最高）

- [ ] 给 `dm_ptr.cpp` 所有 `ReadPtr` 调用链补 SEH 兜底（当前 `Rd/RdB` 有，派生路径未全覆盖）
- [x] 只读闸门自检：`BridgeInit` 失败后，`EncF`/`EncBoolField` 必须全部拒绝写，加一条启动断言日志 `D010`（连同 `D011` 已落地，提交 `9596800`）
- [ ] GUI 异常退出时清理共享内存与定时器，避免"残留进程/占位"弹窗
- [ ] Worker 退出路径统一走 `SetStage(2, ...)`，不留半初始化状态
- [x] 日志脱敏：地址只留低 3 字节，避免日志外泄时暴露基址（`dm_diag.h` 的 `MaskAddr`，11 处日志点已改）

## P1 结构（进行中）

- [x] 共享内存桥 → `src/dll/dm_bridge.h/.cpp`
- [x] 导出与探测 → `src/dll/dm_probe.h/.cpp`
- [x] 钩子簇 → `src/dll/dm_hook.cpp`：`Hook_send/WSASend/sendto/WSASendTo/recv/recvfrom/WSARecv` + `PatchIatOf/PatchModule/InstallNetHooks/InstallBrmsResolveHooks` + `EnsureWs2/CallerIsBrms/HexHead`（约 400 行）
- [x] 自检与扫描 → `src/dll/dm_feature.cpp`：`SelfCheckOffsets/ApplyFeatures/RestoreAllFeatures/AutoCalibrate/SelfTestFeatures/AutoWriteProbe/AutoSweepMatch/FieldWatch`（451 行）
- [ ] 主线程调度 → 随钩子簇合并，`MainThreadWork/Hook_PeekMessageW/InstallMainThreadHook/MtWndProc/PinSelf`
- [x] 收敛跨文件全局：`g_paused/g_mtEnabled/g_mtAlive` + `PauseGuard` 已收进 `dm_bridge`
- [x] 指针层拆分 → `dm_ptr_state` / `dm_mem` / `dm_discover` / `dm_field` / `dm_dump` 五个编译单元，对外 `dm_ptr.h` 零改动；偏移统一取 `dm::off`、可读窗口取 `dm::sz`（2026-11-30）
- [x] 工具链与依赖路径收编到 `tools\env.bat`（`DMM_VCVARS` / `DMM_IMGUI` / `DMM_DUMP` 可覆盖），`build` / `test` / `regen` 不再各抄一份 vcvars 与相对路径（2026-11-30）
- [ ] 拆分完成后 `dm_entry.cpp` 只留：`DllMain` + `Worker` 主循环 + 功能表定义
- [ ] GUI 拆分：`ui_draw` / `ui_config` / `inject` / `main`，982 行的 `SR_DMM.cpp` 按职责切四块（切完必须实机点一遍）
- [ ] ini 加 `schema=1`：字段改名或增删后能识别旧配置并迁移，而不是静默丢弃
- [ ] 全局状态收成 `DmmRuntime` + `ResetForNewMatch()`：换局清理不再散落在各模块

## P2 正确性

- [x] 离线单测进 `verify.bat` 第 6 步：58 条断言覆盖编解码 / 脱敏 / 默认值 / 哈希基线，改坏纯逻辑立刻变红（2026-11-30）
- [x] 功能表取值范围也是编译期断言（`lo ≤ def ≤ hi`、`kind/mode ∈ {0,1}`）
- [x] 功能表涉及的每个字段偏移都由 `static_assert` 钉死（`dm_enc.h`，共 19 条）——比运行时核对更早：改错偏移直接编不过，不用等 `verify` 跑到第 5 步
- [x] 共享内存 `layoutHash` 纳入 `DMM_FEATURES` 指纹（`DmmFeatureFingerprint()` + 17 个字段偏移常量一起并入，改偏移或改默认值不 bump 版本也能被拦）
- [ ] 双 dump 交叉核对：`dmmdzz_dump/dump.cs` 与运行时 `fields_*.txt` 对比脚本化
- [x] 负例回归：哈希锁 / 编码闸 / 锁文件三对用例，控制组必须绿、弄坏的必须红（2026-11-30）
- [ ] 记录 `dump_14132.cs` 类误判案例到 `docs/`，防止后来者再用 `0x400043A` 当偏移

## P3 体验

- [ ] 功能页按"移动 / 视野 / 战斗 / 诊断"分组，替代平铺勾选框
- [ ] 写入频率可见：显示"实际写入 Hz"，让用户自己判断跟手/隐蔽
- [ ] 一键诊断包：把日志 + `fields_*.txt` + 偏移表打成一个 zip
- [ ] 状态灯：引擎/密钥/只读/阶段 4 个灯，替代读文本

## P4 隐蔽

- [ ] 线程隐藏、PE 擦头、模块摘链集中到 `dm_stealth.cpp`，只留一个总开关
- [ ] `DM_DIAG` 与 `DM_WIPE_PE` 运行期互斥校验（诊断模式禁止擦头）
- [ ] 卸载路径：`DllMain` 的 `PROCESS_DETACH` 恢复全部 IAT

## P5 工程

- [x] `pack.bat`：产物 + README + docs + 校验和 → `dist/SR_DMM-vX.Y.zip`（无 ini——配置在共享内存里，随 zip 附带 `BUILD.txt` 记版本/commit/构建时间）
- [x] 版本号单一来源校验：`tools\ps\pack.ps1` 读 `dm_build.h` 的 `DMM_VERSION_STR`，再核对 exe / dll 二进制里确实含该串、README 里也提到它，任一处漂移就拒绝打包（负例：`-Version v9.9` → 退出码 1）
- [ ] git tag `v3.5` 起按"功能发布"打点，重构不占 tag
- [ ] 提交信息规范：`refactor/` `fix/` `docs/` `feat/` 前缀

## P6 功能

- [ ] `F_SPEED_UP`（0x18 speedDownFactor）实机验证：冲刺速度是否受影响，决定保留或改名
- [ ] 写入频率策略二选一落地（见"待拍板"）
- [ ] 自动扫描默认值确定（见"待拍板"）
- [ ] 跳跃相关三字段联动测试（`m_JumpVelocity/Variance/Interval`）

## 里程碑与门禁

| 里程碑 | 内容 | 门禁 |
|---|---|---|
| M1 | P0 完成 | 连续 3 局注入稳定，`verify.bat` PASS |
| M2 | P1 完成 | 每个文件职责单一、依赖单向；全部独立编译通过，行为零变更 |
| M3 | P2 完成 | `verify.bat full` 全绿 |
| M4 | P3+P5 完成 | 发布包可由他人按 README 独立跑通 |
| M5 | P6 完成 | 三个待拍板问题全部有结论并写进 CHANGELOG |

## 风险登记

| 风险 | 影响 | 应对 | 触发信号 |
|---|---|---|---|
| 拆分引入隐性行为变化 | 功能"看起来正常但不生效" | 每块只搬移不改逻辑；拆完立即实机开一轮功能 | 自检 `SelfTestFeatures` 失败 |
| 游戏更新导致偏移全废 | 工具整体不可用 | 偏移集中在 `offsets.tsv` + 扫描回退路径 | 阶段机停在 3/9 |
| 写入过频被反作弊盯上 | 账号风险 | 低频逼近模式 + 写入 Hz 可见 | 异常掉线/回档 |
| 文档与代码再次漂移 | 维护者误判 | 每块改动同提交内更新 CHANGELOG/MAINTENANCE | 文档里的行号对不上 |
| GUI/DLL 不同次编译 | 布局指纹不匹配，只读降级 | 指纹含协议版本 + 功能表；GUI 侧禁灰功能页 | 阶段 9 |

## 每次改动的固定流程

1. `git status` 确认干净 → 2. 改一处 → 3. `build.bat` → 4. `verify.bat`（涉及偏移则 `full`）→
5. 更新 `docs/CHANGELOG.md` 与相关文档 → 6. 单次提交（中文，说明"改了什么/为什么"）→ 7. 需要实机验证的项记入"待实机"

## 待拍板（会阻塞 P6）

| 问题 | 选项 | 我的建议 |
|---|---|---|
| 自动扫描默认值 | 默认关 / 保持"有功能开就让路" / 默认开 | 默认关，只在诊断页手动触发 |
| 写入频率策略 | 每帧压制（跟手）/ 低频逼近（隐蔽） | 默认每帧，设置页给"隐蔽模式"开关 |
| `F_SPEED_UP` 语义 | 保留 / 改名 / 删除 | 先实机测，再决定；不动语义只改文案 |

## 度量（做完要能报数）

| 指标 | 现值 | 目标 |
|---|---|---|
| 最大单文件行数 | 811（`dm_ptr.cpp`） | 只记录，不设硬门禁 |
| 编译 error | 0 | 0 |
| 编译 warning | 十余条（CRT 弃用） | ≤5 |
| `verify.bat` | PASS | 持续 PASS |
| 从零到可用（新人） | 未知 | ≤30 分钟（按 README 走） |

# SR_DMM 架构（v3.4）

## 一、分层

```
 ┌─────────────── GUI 进程（SR_DMM.exe） ───────────────┐
 │  SR_DMM.cpp   ImGui/D3D9：状态 / 功能 / 设置三页       │
 │  进程查找 · CreateProcessW 挂起启动 · 远程 LoadLibrary │
 └───────────────┬──────────────────────────────────────┘
                 │  共享内存 Local\SR_DMM_SHM（DmmShared）
                 │  cmd：开关/数值/一次性请求 + seq
                 │  state：stage / keysOk / 玩家数值 / 日志环
 ┌───────────────┴─────────────── 游戏进程 ──────────────┐
 │  dm_bridge.cpp 共享内存桥：g_shm / 日志 / 命令 / 阶段 / 导出目录 │
│  dm_feature.cpp   功能表 / 写入 / 自检 / 校准 / 扫描探针   │
│  dm_hook.cpp   网络钩子：IAT 级 ws2_32 + BRMS 解析观测  │
│  dm_probe.cpp 导出探针：BRMS / 元数据 / 字段表 / 对象 │
│  dm_entry.cpp  注入件主流程                            │
 │    ├ Worker 线程：解析 → 阶段机 → 命令轮询 → 自检/扫描  │
 │    └ PeekMessageW IAT 钩子：把写内存搬回游戏主线程      │
 │  dm_ptr_*      纯指针读写（模块基址+RVA，不调 il2cpp API）│
 │    dm_ptr_state 状态 + 偏移覆盖唯一写入口                │
 │    dm_mem       原语 / SEH / EncFloat·EncBool 编解码     │
 │    dm_discover  PE 扫描、RVA/名单兜底、static_fields     │
 │    dm_field     字段访问器（唯一写闸门 EncF 在这条链上） │
 │    dm_dump      只读诊断导出（类字段表/类链/堆扫描）     │
 │  dm_il2cpp.cpp il2cpp 导出（类/字段/方法遍历）           │
 │  dm_fieldmap.cpp   按字段名查偏移（可选能力）                │
 │  dm_motion.cpp   位置驱动（读 Transform，放大位移增量）    │
 │  dm_diag.cpp   日志 / 崩溃捕获 / 栈回溯                  │
 └────────────────────────────────────────────────────────┘
```

两侧只通过共享内存耦合；DLL 不 include GUI 的任何东西，GUI 也不直接碰游戏内存。

## 二、单一数据源

| 内容 | 唯一定义处 | 谁引用 |
|---|---|---|
| 功能表 `DMM_FEATURES(X)` | `src/shared/dm_shared.h` | DLL 展开成 `FeatureDesc` 表，GUI 展开成控件表 |
| 槽位偏移 `PC_OFF_*`、`SF_OFF` | 同上 | `dm_ptr_state.cpp`（默认值取自 `dm::off`）、`dm_enc.h` |
| 子字段 `DMM_MOV_*` / `DMM_BAT_*` / `DMM_VIEW_FOG` | 同上 | `dm_ptr_state.cpp`、`dm_enc.h`、功能表 |
| 协议版本 `DMM_SHM_VER` | 同上 | 两侧指纹 `DmmLayoutHash()` |
| 生成偏移 `dmgen::OFF_*` | `dm_offsets_generated.h`（dump.cs 生成） | `dm_enc.h` 的 `static_assert` 对账 |

新增功能只需要在 `DMM_FEATURES` 加一行，GUI 和 DLL 自动出现；不需要两侧各写一份 switch。

## 三、线程模型

| 线程 | 职责 | 注意 |
|---|---|---|
| GUI 主线程 | ImGui 绘制、ini 落盘、注入 | 不碰游戏内存 |
| DLL Worker | 解析链、阶段机、命令轮询、自检/扫描/导出 | 长耗时操作都在这里，不要放 DrawUI 里 |
| 游戏主线程 | `Hook_PeekMessageW` → `MainThreadWork` → `ApplyFeatures` | 每 8 次 PeekMessage 执行一次，写入与游戏同线程，避免同帧覆盖 |
| `dm_move` | `Init` 在 Worker、`Tick` 在主线程 | 换局瞬间是唯一的竞态窗口（待加锁） |

`g_mtAlive` 为主线程钩子心跳：10 秒没心跳，Worker 自动退化为后台写入并告警。

## 四、只读闸门（v3.3 起的硬约束）

```
BridgeInit() 失败（布局/版本不符）
      ↓
g_readOnly = 1  ─┐
ptrmode::SetReadOnly(true)
      ↓          │
WriteFeature() ──┴→ ptrmode::SetFieldOn() → EncF() ──[g_ro]──→ 写内存
                                          → EncBoolField() ─[g_ro]──→ 写内存
```

扫描（`AutoSweepMatch`）、探针（`AutoWriteProbe`）、自检（`SelfTestFeatures`）都走 `EncF`，因此同样被拦。
`EncF` 还是唯一做 EncFloat 编码的地方（不移动 keyIndex，只重写 raw，保证 `(raw,idx)` 自洽）。

## 五、阶段机

`stage`（DLL 上报，GUI 直接显示）：

| 值 | 含义 | GUI 表现 |
|---|---|---|
| 1 | 等待 GameAssembly 加载 | 灰 |
| 2 | 模块异常 | 红 |
| 3 | 密钥环未就绪 | 灰 |
| 5 | 就绪 | 绿 |
| 9 | 布局/版本不匹配（已进只读） | 红 |

`DMM_SHM_VER` 与 `DmmLayoutHash` 任一不符，`BridgeInit` 返回 false → stage 9 + 只读。

## 六、失败策略

- 解析层任何一步失败都不退线程，转定时重试并更新 `stage`；
- 所有内存读先 `VirtualQuery` 判可读，再 `__try` 兜底（`dm_mem.cpp` 的 `Rd/RdB` 已全量覆盖）；
- 共享内存映射失败 → 记 `D005` 后 Worker 直接返回，不做任何后续动作；
- 未处理异常进 `CrashFilter`：写 CRASH 段（EIP/ESP/EBP + 访问类型 + 最近 64 行日志）并走 EBP 链回溯。

## 七、已废弃/不再存在的部分

| 曾经有 | 现状 | 归档 |
|---|---|---|
| 手动映射（manualmap / CRT shellcode / APC） | 已移除，改为 CreateRemoteThread + LoadLibrary | git 历史（`git log --diff-filter=D -- docs/`） |
| 外部免注入模式（ReadProcessMemory） | 代码中不存在 | 同上 |
| 热键 F1~F8 | 代码中不存在 | 同上 |
| 托管反作弊 methodPointer 补丁 | 未启用（`DM_ENABLE_PATCH` 默认 0 且无引用） | 同上 |
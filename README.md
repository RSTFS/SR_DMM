# SR_DMM

dmmdzz（4399 逃跑吧少年）的 32 位 IL2CPP 外部工具：ImGui 界面 + 注入 DLL，通过共享内存通信。
当前版本 **v3.4**（版本串在 `src/core/dm_build.h`，界面顶栏与日志首行都会打印）。

> 本文只描述**代码里真实存在**的东西；早期设计讨论与一次性脚本已清理，需要回溯请查 git 历史（`git log --diff-filter=D`）。
> 维护流程、故障字典、改动清单见 `docs/MAINTENANCE.md`；架构见 `ARCH.md`；分阶段计划见 `docs/ROADMAP.md`；逻辑与策略总览见 `docs/OVERVIEW-逻辑与策略.md`。

---

## 一、能做什么

| 功能 | 机制 | 说明 |
|---|---|---|
| 移动速度 100~250% | 位置驱动（放大实际位移增量） | 不写任何配置字段，见 `dm_motion.cpp` |
| 跳跃初速 3~15 | 写 `MovementProperties + 0x28` | EncFloat |
| 跳跃间隔 0.1~2s | 写 `MovementProperties + 0x38` | EncFloat |
| 加速倍率 100~400% | 写 `MovementProperties + 0x18` | EncFloat，字段语义待实机确认 |

另有只读一侧：状态显示（生命/速度/雾距）、字段表导出、il2cpp 方法清单、BRMS 导入探测、偏移对账。

## 二、目录与职责

```
src/shared/dm_shared.h      GUI↔DLL 协议 + 功能表 + 所有偏移的唯一来源
src/core/dm_enc.h           结构定义、编译开关、与 dump.cs 的编译期对账
src/core/dm_offsets_generated.h   由 dump.cs 自动生成（勿手改）
src/core/dm_diag.*          日志、环形缓冲、崩溃处理、栈回溯
src/core/dm_text.h          宽字符串→UTF-8（GUI 与日志共用）
src/core/dm_build.h         版本串与构建时间
src/dll/dm_ptr.h            纯指针层的对外 API（读写/字段访问器/诊断导出）
src/dll/dm_ptr_internal.h   该层内部共享的状态与原语声明（不对外）
src/dll/dm_ptr_state.cpp    运行期状态 + 偏移覆盖的唯一写入口（SetOffsets）
src/dll/dm_mem.cpp          内存原语 / SEH 包装 / EncFloat·EncBool 编解码
src/dll/dm_discover.cpp     类槽位、static_fields、实例发现（PE 扫描 + RVA/名单兜底）
src/dll/dm_field.cpp        字段访问器（三件套解析 + 单字段读写）
src/dll/dm_dump.cpp         只读诊断导出：类字段表、类链、堆扫描、子对象探测
src/dll/dm_il2cpp.*         il2cpp 导出解析（类/字段/方法遍历）
src/dll/dm_fieldmap.*       按字段名查偏移（运行时对象探针用）
src/dll/dm_motion.*         位置驱动（读 Transform，放大位移增量）
src/dll/dm_bridge.cpp       共享内存桥：g_shm / 日志 / 命令拉取 / 状态推送 / 阶段机 / 导出目录
src/dll/dm_feature.cpp         功能表 / 写入 / 自检 / 校准 / 扫描探针
src/dll/dm_hook.cpp         网络钩子：IAT 级 ws2_32 拦截 + BRMS 解析观测
src/dll/dm_probe.cpp       导出与探测：BRMS 映像、il2cpp 元数据、字段表、运行时对象
src/dll/dm_entry.cpp        注入主流程：阶段机、命令循环、钩子、自检
src/gui/SR_DMM.cpp          界面、进程查找、注入、ini 持久化
tests/test_main.cpp         离线单测（纯逻辑，不注入）
tools/env.bat             工具链路径唯一来源（vcvars32 / ImGui / dump.cs），换机器只改这里
tools/negtest.bat         负例回归入口（逻辑在 tools/ps/negtest.ps1，见 docs/MAINTENANCE.md 3.6）
tools/ps/                   PowerShell 7 工具脚本（编码检查 / BOM 归一 / 打包，见 docs/MAINTENANCE.md 3.2）
docs/                       维护手册、变更日志、路线图、逻辑总览
```

## 三、构建

```bat
verify.bat       :: 一键回归：编译 → 产物 → 版本串（日常改动先跑这个）
verify.bat full  :: 额外跑 regen：从 dump.cs 重新生成偏移头 → 校验 → 重编
build.bat        :: 只编译
regen.bat        :: 只做偏移再生成 + 重编
pack.bat         :: 打包发布：产物 + docs + SHA256 → dist\SR_DMM-v3.4.zip
test.bat         :: 离线单测：字符串转换 / EncFloat / EncBool / 脱敏 / 哈希基线（不需要游戏）
negtest.bat      :: 负例回归：证明守门真的会红（哈希锁 / 编码闸 / 锁文件），约 20s
negtest.bat full :: 加上"产物被占用 → verify 退 2"用例，约 40s
```

依赖路径只存在于 `tools\env.bat` 一处，换机器改它（或用同名环境变量覆盖，不改仓库）：

| 项 | 默认值 | 覆盖变量 |
|---|---|---|
| MSVC | `D:\EF\VisualStudio\VC\Auxiliary\Build\vcvars32.bat` | `DMM_VCVARS` |
| ImGui | `D:\RS_TFS\AA\imgui-1.93.1` | `DMM_IMGUI` |
| dump 目录 | `D:\RS_TFS\AA\Dump\dmmdzz_dump` | `DMM_DUMP` |

`build.bat` / `test.bat` / `regen.bat` 都先 `call tools\env.bat`：它调 vcvars32，顺带做 INCLUDE 兜底（本机 vcvars 有时留空 `WindowsSDK_IncludePath`，`cl` 就找不到 `windows.h`），然后确认 `cl` 在 PATH 上；路径不对时立刻 `[ENV] ERROR` 退出，不会编到一半才炸。

编译参数：`/LD /MT /O2 /EHsc /W3 /utf-8 /D_WIN32_WINNT=0x0601`，32 位。
产物被占用时会自动落到 `build\SR_DMM_ui.exe` / `build\SR_DMM_next.dll`（说明有实例在跑，先关掉再编）。

## 四、运行

1. 管理员运行 `build\SR_DMM.exe`；
2. 「状态」页点 **启动并注入**（内置 `CreateProcessW` + `LoadLibraryA` + 远程线程，握手上限 1.5 秒）；
3. 游戏进大厅后顶栏三个灯变成：注入已连接 / 密钥就绪 / 玩家对象；
4. 「功能」页勾选即写，拖动即改，ini 自动保存（800ms 去抖）。

只想看不想改：点 **只读自检**，不写任何内存。

## 五、几条硬约束（改代码前先看）

- **默认只读**：`g_readOnly` / `ptrmode::SetReadOnly` 置位后，`EncF`、`EncBoolField` 一律拒绝写入，诊断代码也绕不过去。
- **写入口唯一**：功能写入只能走 `WriteFeature` → `ptrmode::SetFieldOn` → `EncF`。新增写入路径等于绕过只读闸门。
- **偏移唯一来源**：`dm_shared.h`。改偏移先跑 `regen.bat`，`dm_enc.h` 里的 `static_assert` 会拦住不一致。
- **协议变更要 bump**：改 `DmmShared`/`DmmCmd` 结构或功能表语义时，把 `DMM_SHM_VER` 加 1，否则旧 DLL 会被当成兼容版本继续跑。
- **不碰服务端权威字段**：生命、金币、结算结果不进功能表；诊断扫描的候选里也不许写生命。
- **不伪造登录凭据、不改客户端登录流程**：这条是底线，任何"绕过"需求都不做实现。

## 六、出问题看哪里

| 现象 | 先看 |
|---|---|
| 界面起来但注入失败 | `build\SR_DMM.log`（GUI 与 DLL 写同一个文件：GUI 通过共享内存把路径交给 DLL） |
| 注入成功但功能无效 | 顶栏"密钥就绪"灯；日志 `D3xx`（KeyFactory/密钥环） |
| 游戏闪退 | `SR_DMM.log` 里 `===== CRASH =====` 段（含 EIP/ESP 与最近 64 行） |
| 数值改了没反应 | `D260`（写入次数/被改回次数）、`D276`（自动扫描结论） |
| 卡顿 | `D271`（主线程钩子心跳）、`D179`（堆扫描耗时） |

完整故障字典见 `docs/MAINTENANCE.md` 第四节。
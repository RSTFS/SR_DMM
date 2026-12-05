> ⚠️ **历史记录**：本文记录当时的模块名与目录结构，部分模块（dm_entry / dm_motion / dm_fieldmap）已被合并或删除，当前装配以 [README](../README.md) 与 [ARCHITECTURE.md](ARCHITECTURE.md) 为准。

# 变更日志

只记"对维护有意义"的节点，不逐条列 bug。

## 回归 — 负例回归：证明守门真的会红（2026-11-30，版本号仍为 v3.4）

- 守门脚本最危险的失败模式是"永远绿"，它跟正常工作无法区分。新增 `tools\negtest.bat` + `tools\ps\negtest.ps1`：每道闸跑一对用例，控制组必须绿、故意弄坏的那份必须红；两种失败措辞不同（夹具坏了 vs 闸死了）
- 用例 1 布局哈希锁：临时副本里把 `F_SUPER_JUMP` 默认值 9→10（仍在编译期约束 3..15 内，编译不报错），单测必须红在 `h == EXPECT_LAYOUT_HASH`，实测 hash `0x425BC1CF` ≠ 基线 `0x2CC4F6D7`
- 用例 2 编码闸：合成极小 repo，干净文件 PASS；加入无 BOM 的 `.cpp` 与只有 LF 的 `.bat` 后必须按文件名报违规并退 1
- 用例 3 产物占用：独占打开 `SR_DMM.exe` 再跑 `verify.bat`，必须退 2 并提示 `SR_DMM_ui.exe`；解锁后重编、产物复原。只在 `full` 跑，`DMM_SKIP_NEG` 防递归
- **搭夹具时抓到一个真 bug**：`encoding-check.ps1` 在 StrictMode 下对单文件结果取 `.Count` 会抛错并退 1 —— 真实仓库 `src` 有 30 个文件所以永远是数组，这个洞一直藏着；"只有一个 .cpp 的极小仓库"必崩。已用 `@()` 强制数组
- 接入：`verify.bat` 第 6 步单测后自动跑 negtest；`full` 追加用例 3。日常 verify 约 +20 s，full 约 100 s
- 回归：`[ENC] PASS src=30 bat=7 doc=10 total=47`、`TOTAL 35 checks, 0 failed`、`58 passed, 0 failed`、`[NEG] PASS`

## 构建 — 工具链路径收编到 `tools\env.bat`，顺手修掉 verify 的假绿（2026-11-30，版本号仍为 v3.4）

- 三个机器相关路径（vcvars32 / ImGui 树 / dump 目录）原先在 `build.bat`、`test.bat` 里各抄一遍，`regen.bat` 还靠 `..\Dump\...` 这种相对位置猜；现在只写在新增的 `tools\env.bat`，可用 `DMM_VCVARS` / `DMM_IMGUI` / `DMM_DUMP` 覆盖，换机器不动仓库
- env.bat 一处做完三件事：调 vcvars32、补 INCLUDE（原先 build/test 各一份的兜底）、`where cl` 确认编译器真在 PATH 上；失败打 `[ENV] ERROR` 并指出是哪个变量，调用方立刻退出
- **修掉一个假绿 bug**：`verify.bat` 第 6 步用的是 `( echo ... ^& exit /b 1 )`。`^` 把 `&` 转义成普通字符，echo 把 `& exit /b 1` 当文本打出来然后继续往下跑——于是单测失败时 verify 仍会走到 `[VERIFY] PASS` 并返回 0。改成不加 `^` 的写法，用"临时让 test.bat 必失败"的负例复验，现在退出码为 1
- 负例：`DMM_VCVARS` / `DMM_DUMP` 指向不存在的路径 → `[ENV] ERROR` / `[ERROR]` 并退出 1，不会编到一半才炸
- 回归：`verify.bat full` → `[ENC] PASS src=30 bat=6 doc=9 total=45`、`TOTAL 35 checks, 0 failed`、`result: 58 passed, 0 failed`

## 测试 — 离线单测进 verify，顺手修掉一个真 bug（2026-11-30，版本号仍为 v3.4）

- 新增 `test.bat` + `tests\test_main.cpp`：58 条断言，编译成控制台程序直接跑，不需要游戏进程（栈缓冲冒充游戏对象，`EncF/DecF` 的 `VirtualQuery` 路径照样走通）
- 覆盖：UTF-16↔UTF-8 往返、EncFloat 往返（负数 / 次正规 / 大值 / 索引越界）、EncBool 兜底 key 与 key 复用、`MaskAddr`、非法地址读取必须安全返回 0、偏移默认值与覆盖位图、布局哈希基线
- **测出真 bug**：`EncF` 在密钥索引越界时回落到 0 号密钥写，但不动 `idx` 字节，写进去的是引擎解不开的值（`DecF` 读该索引直接返回 0）。改为直接拒绝写——宁可这次不生效，也不留下脏值
- `dm_enc.h` 新增功能表编译期取值约束：每条功能 `lo ≤ def ≤ hi`、`kind/mode` 只能是 0/1
- `verify.bat` 5 步扩到 6 步，第 6 步跑单测；`verify.bat full` → `TOTAL 35 checks 0 failed`、`result: 58 passed, 0 failed`

## 命名 — 模块按职责改名，日志统一 SR_DMM.log（2026-11-30，版本号仍为 v3.4）

- 五个文件名跟着历史走、跟职责无关，全部 `git mv`：`dm_cheat`→`dm_entry`（只有 DllMain + Worker）、`dm_meta`→`dm_fieldmap`、`dm_scan`→`dm_feature`、`dm_move`→`dm_motion`、`dm_export`→`dm_probe`
- 引用同步：include、`build.bat`、README/ARCH/OVERVIEW/ROADMAP 全改；标识符与命名空间未动，属纯文件名迁移
- 日志统一：GUI 原来写 `SR_LOG.log`，文档却一直写 `srlog.log`（该名早已不存在）。现在 GUI 与 DLL 统一 `SR_DMM.log`（GUI 通过共享内存把路径交给 DLL 合并写），无统一日志时 DLL 回退 `SR_DMM-<tag>-<pid>.log`
- `.gitignore` 改为 `/SR_DMM*.log`，并保留旧名以便清理历史残留

## 结构 — dm_ptr 拆五件套 + 偏移单一来源（2026-11-30，版本号仍为 v3.4）

- `dm_ptr.cpp` 833 行、五件事混在一个编译单元（原语 / 发现 / 访问器 / 编解码 / 诊断导出），且字段偏移同时存在于三处：90 处裸十六进制、6 个可变全局、只用 `static_assert` 引用的 `dm::off` 常量
- 按职责切分，对外 API（`dm_ptr.h`）零改动：`dm_ptr_state.cpp`（状态 + 偏移覆盖唯一写入口）、`dm_mem.cpp`（原语 / SEH / EncFloat·EncBool）、`dm_discover.cpp`（PE 扫描 / RVA 名单兜底 / static_fields / 实例）、`dm_field.cpp`（访问器）、`dm_dump.cpp`（只读导出）；内部声明集中在 `dm_ptr_internal.h`
- 偏移收敛：101 处字面量与别名全部换成 `dm::off::*`；`dm_enc.h` 新增类/字段布局、天赋子字段、历史类槽位 RVA、EncBool 约定共 20 余个常量；新增 `dm::sz` 承载"可读窗口"（校验字节数，不是字段偏移），从此 `0x20`/`0x40` 这类数字也有了名字
- `SetOffsets()` 记覆盖位图（`OffsetOverrideMask()`，同时进 `D210` 日志）：诊断能一眼看出当前用的是 dump 默认值还是校准值
- 顺带清掉 5 个从未被引用的常量（`SF_S_RANDOM` / `SF_BYTE_KEYS` / `SF_INT_KEYS` / `KEYFACTORY_SLOT_RVA` / `BAT_LIFE`/`BAT_MAXLIFE` 别名）
- `build.bat`：本机 vcvars32 会留空 `WindowsSDK_IncludePath`，导致 `INCLUDE` 缺 SDK 的 `um` 目录、`cl` 找不到 `windows.h`；改为缺就按 `WindowsSdkDir` 重建并前置（幂等）
- 验证：`verify.bat full` → `[ENC] PASS src=30 bat=4 doc=9 total=43`、`TOTAL 35 checks, 0 failed`、warnings=0 errors=0；产物 exe 776,704 B / dll **188,416 B**（比 190,464 少 2 KB，原因是旧文件里的 `DecF/EncF` 是文件静态、现在跨编译单元不再内联）

## 打包 — pack.bat 一条命令出可分发包（2026-11-30，版本号仍为 v3.4）

- 新增 `pack.bat` + `tools\ps\pack.ps1`：`dist\SR_DMM-v3.4.zip`（549,816 B），内含 exe / dll / README / `docs\*.md` / `BUILD.txt`（版本 + commit + 构建时间，脏工作区标 `-dirty`）/ `SHA256SUMS.txt`
- 三道闸：产物缺失 → 退出码 2；exe 或 dll 二进制不含 `DMM_VERSION_STR` → 判定产物过期；README 未提及该版本串 → 判定版本漂移。负例实测 `-Version v9.9` 被拦
- `dist/` 进 `.gitignore`；MAINTENANCE 增 3.3 节「打包发布」含六步发版清单（改版本串 → 改 README → 必要时 bump `DMM_SHM_VER` → `verify.bat full` → `pack.bat` → `git tag`）
- 顺带：`pack.bat` 初次落盘是 LF，被 `[ENC]` 当场判 FAIL（`bare LF without CR, count=16`），改 CRLF 后 PASS——编码闸对新增文件同样生效

## 日志脱敏 + 功能字段编译期钉死（2026-11-30，版本号仍为 v3.4）

- 日志脱敏：`dm_diag.h` 新增 `inline void* MaskAddr(const void*)`（只留低 3 字节），`dm_diag.cpp` / `dm_entry.cpp` / `dm_fieldmap.cpp` / `dm_motion.cpp` 共 11 处打地址的地方全部改走它——日志外发做支持时不再连带暴露被注入进程的完整 32 位地址
- `dm_enc.h` 再加 9 条 `static_assert`，把功能表能写的字段全部与 `dump.cs` 生成常量对账（talent / speedUp / speedDown / rotation / jumpVelocity / jumpVariance / jumpInterval / dyingMove / maxLife），累计 19 条。配合 `/WX`，偏移写错会变成**编译错误**，不必等运行时才暴露
- 新增 `tools\ps\ensure-bom.ps1`：`gen_offsets.py` 输出无 BOM，`regen.bat` 生成后与 `verify.bat` 第 4 步检查前各调一次，实测重生成后 `dm_offsets_generated.h` 与入库版本逐字节一致、`git status` 干净（此前每次 full 都刷出 280 行假 diff）
- 本轮踩坑实录：脚本化改 4 个源文件用了 `UTF8Encoding($false)`，BOM 丢失，被 `[ENC] FAIL violations=4` 当场抓住——守门脚本抓自己的错，值了。凡是脚本改源码，事后必跑 `ensure-bom.ps1`
- 验证：`verify.bat full` → `[ENC] PASS src=25 bat=3 doc=8 total=36`、`TOTAL 35 checks, 0 failed`、warnings=0 errors=0；产物 776,192 / **190,464 B**（+512 B，新增代码所致）

## 清理 — 删历史文件 + 0 警告（2026-11-30，版本号仍为 v3.4）

- 删除 89 个历史文件：`tools/legacy/`（77 个一次性补丁脚本并删 `tools/README.md`）、`docs/archive/`（4 份 buildscan + `b.log`）、`docs/历史-*.md`（2 份旧版文档）、根目录 5 份旧分析稿（全量审查 / 深度分析 ×2 / 修复记录 / 源码精读）
- 文档去引用：`README.md` 目录树与历史说明、`ARCH.md` 已废弃表、`MAINTENANCE.md` 技术债 #6 全部改为"已删除，git 历史可查"
- 0 警告：`build.bat` 两条 cl 加 `/D_CRT_SECURE_NO_WARNINGS`——日志与格式化路径**刻意**用截断式 `_snprintf` / `_vsnprintf`，`_s` 版在参数异常时 `__fastfail`，会直接带崩被注入的游戏进程（理由原就写在 `dm_diag.cpp` 顶部）
- 同时加 `/WX`：警告升级为错误，从此"0 警告"由编译器守，不靠自觉
- 验证：`build.bat` 输出 warnings=0 errors=0；`verify.bat` PASS；产物 776,192 / 189,952 B 不变；`[ENC] PASS src=25 bat=3 doc=7`
- 回滚：本提交可用 `git revert` 整批恢复（含所有被删文件）

## 防呆 — 布局指纹纳入功能表与偏移（2026-11-30，版本号仍为 v3.4）

- 新增 `DmmFeatureFingerprint()`：把每条功能的槽位 / 字段偏移 / 类型 / 上下限 / 默认值 / 执行方式揉进 FNV 哈希
- `DmmLayoutHash()` 追加：功能表指纹 + 17 个字段偏移常量（`PC_OFF_*`、`DMM_MOV_*`、`DMM_BAT_*`、`DMM_VIEW_FOG`）
- 效果：改偏移或改默认值却忘了 bump `DMM_SHM_VER` 时，GUI 与 DLL 也会因指纹不同而拒绝工作（DLL 侧 `stage=9` + `D009`）
- 实测（临时探针，非改仓库）：把 `DMM_MOV_JUMP_VELOCITY` 由 `0x28` 改成 `0x2C`，`DmmLayoutHash()` 从 `2CC4F6D7` 变为 `BEABBBE7`，协议版本未动
- 顺带修 `dm_feature.cpp`：一处乱码注释复原（"声明见 dm_feature.h"）、一条过期注释改为实情（不是"每 120ms 一轮"，是无节流每轮写）、`g_fd` 初始化加 `(float)` 显式转换消除 C4305 截断警告
- 文档：ROADMAP 现状快照按实际更新（25 个文件 / 573 行 / 189,952 B / verify 5 步），P0 只读闸门自检与 P2 指纹两项打勾

## 工具链 — PowerShell 7 + 编码守门（2026-11-30，版本号仍为 v3.4）

- 确认本机 PowerShell 7 可用（MSIX 7.7.0，命令 `pwsh`）；`build.bat` / `regen.bat` / `verify.bat` 保持纯 cmd，不引入 PS 依赖
- 新增 `tools\ps\encoding-check.ps1`（`#requires -Version 7.0`）：校验源码 BOM+LF、bat 无 BOM+CRLF、md/tsv/ps1 无 BOM，违规退出码 1
- `verify.bat` 从 4 步扩到 5 步，第 4 步跑编码检查；`pwsh` 缺席时只告警，不判失败
- 三个 `.bat` 归一为 CRLF（此前工作区是 LF，与 `.gitattributes` 的 `eol=crlf` 长期不一致）
- 验证：`verify.bat` PASS，`[ENC] PASS checked=43 files`；构造无 BOM 的探针文件能被判 FAIL（退出码 1），删除后回到 PASS

## 编码统一 — UTF-8 BOM + LF（2026-11-30，版本号仍为 v3.4）

- `src` 下 25 个 `.cpp` / `.h` 统一为 UTF-8 带 BOM，文件内容零变更（每个文件只多 3 字节 BOM，`git diff` 各 1 行）
- 顺带归一换行：`dm_ptr.cpp` 原是 CRLF（索引里却是 LF），一并改 LF，`src` 下不再有 CRLF 源文件
- 新增根目录 `.editorconfig` 锁定规则：源码 `utf-8-bom` + `lf`，`.bat` / `.cmd` 仅 `crlf`
- `build.bat` 的 `/utf-8` 保留不动：BOM 与编译开关并存无冲突，执行字符集仍为 UTF-8，运行时窄字符串字节不变
- 对照实验：改动前后 `SR_DMM.exe` 776,192 B、`SR_DMM.dll` 189,952 B 完全一致；`verify.bat` PASS

## 维护线 — 版本控制 + 首块拆分（2026-11-30，版本号仍为 v3.4）

- 工程纳入 git：`.gitignore`（产物/日志/扫描结果不入库）、`.gitattributes`（`* -text`，禁用换行转换）
- 抽出共享内存桥 `src/dll/dm_bridge.h/.cpp`：`g_shm` / `g_readOnly` 改 extern，`BridgeInit` / `BridgeLog` / `BridgePoll` / `BridgePublish` / `TakeFlag` / `SetStage` / `OutDir` / `ExeDir` 独立成层
- 调用点名称一律不变，`dm_entry.cpp` 1628 → 1507 行，净 -121 行，行为零变更；`verify.bat` PASS
- 抽出导出与探测簇 `src/dll/dm_probe.h/.cpp`（`DumpBrms` / `DumpIl2cppMetadata` / `DoDumpFields` / `ProbeRuntimeObjects`），`dm_entry.cpp` 再降到 1386 行
- 抽出网络钩子层 `src/dll/dm_hook.h/.cpp`（IAT 级 ws2_32 拦截 + BRMS 动态解析观测 + 导入表探测），`dm_entry.cpp` 降到 1029 行
- `g_paused` / `g_mtEnabled` / `g_mtAlive` 与 `PauseGuard` 收进 `dm_bridge`，成为跨模块唯一真值
- 抽出功能表与自检层 `src/dll/dm_feature.h/.cpp`（451 行）：`FeatureDesc` / `g_fd` / `SelfCheckOffsets` / `ApplyFeatures` / `RestoreAllFeatures` / `AutoCalibrate` / `SelfTestFeatures` / `AutoWriteProbe` / `AutoSweepMatch` / `FieldWatch`；`dm_entry.cpp` 降到 574 行

## v3.4 — 维护性改造（2026-11-30）

- 新增 `src/core/dm_build.h`：版本串 + 构建时间，GUI 顶栏显示、DLL 日志首行 `D001` 打印
- 新增 `src/core/dm_text.h`：宽→UTF-8 合并为一份实现（原先 GUI / dm_diag 各抄一份）
- `README.md`、`ARCH.md` 按当前代码重写；旧版归档到 `docs/历史-*.md`
- 新增 `docs/MAINTENANCE.md`（改动流程 / 回归清单 / 故障字典 / 技术债）
- 新增 `tools/README.md`：标注 76 个脚本为一次性、勿重跑，列出已知失效项；脚本实体移入 `tools/legacy/`
- 新增 `verify.bat`：一键回归（编译 → 产物 → 版本串，`full` 追加偏移再生成），版本号从 `dm_build.h` 自动读取
- `dm_entry.cpp` 顶部加文件导航（10 个区块），新增代码按区块归位
- 根目录过期产物（4 个 `buildscan_*.txt`、`b.log`）归档到 `docs/archive/`

## v3.3 — 高效 / 稳定 / 安全（2026-11-30）

- 只读闸门下移到 `EncF` / `EncBoolField`，扫描/探针/自检一并受控
- `Rd/RdB` 全量 SEH；`g_shm` 映射失败直接退出；共享内存校验协议版本
- 启动时全量推送功能状态（修"勾了不生效"）
- 删除扫描候选中的生命字段；`nethook`、PE 擦头默认关闭
- 偏移定义统一到 `dm_shared.h`；`DM_DIAG` 从 `DM_WIPE_PE` 解耦

## v3.2 — dm_meta 接通（2026-11-30）

- `meta::Init` 改为懒初始化 `Ensure()`；密钥环复用 ptrmode；`ProbeRuntimeObjects` 接入「导出字段」

## v3.1 — 11 处修复（2026-11-30）

- 接入 `move::Init`、位移外推扣自增量、`BridgeInit` 失败置只读、扫描路径转义、`TakeFlag` 原子取走、`FindFieldsArray` 精确遍历、GUI stage 染色等
- 详见 `SR_DMM-修复记录-v3.1.md`

## v3.0 — 源码逐文件精读（2026-11-30）

- 产物 `SR_DMM-源码精读-v3.md`：功能表 4 项、`FieldInfo` 20 字节布局、`move::Init` 零调用等根因定位

## v2.0 — 偏移可复现性核验（2026-11-29）

- 用真 Il2CppDumper 6.7.46 重跑，35/35 PASS；`dump_14132.cs` 的 `FieldDef token` 误用问题确认
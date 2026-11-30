# 变更日志

只记"对维护有意义"的节点，不逐条列 bug。

## 打包 — pack.bat 一条命令出可分发包（2026-11-30，版本号仍为 v3.4）

- 新增 `pack.bat` + `tools\ps\pack.ps1`：`dist\SR_DMM-v3.4.zip`（549,816 B），内含 exe / dll / README / `docs\*.md` / `BUILD.txt`（版本 + commit + 构建时间，脏工作区标 `-dirty`）/ `SHA256SUMS.txt`
- 三道闸：产物缺失 → 退出码 2；exe 或 dll 二进制不含 `DMM_VERSION_STR` → 判定产物过期；README 未提及该版本串 → 判定版本漂移。负例实测 `-Version v9.9` 被拦
- `dist/` 进 `.gitignore`；MAINTENANCE 增 3.3 节「打包发布」含六步发版清单（改版本串 → 改 README → 必要时 bump `DMM_SHM_VER` → `verify.bat full` → `pack.bat` → `git tag`）
- 顺带：`pack.bat` 初次落盘是 LF，被 `[ENC]` 当场判 FAIL（`bare LF without CR, count=16`），改 CRLF 后 PASS——编码闸对新增文件同样生效

## 日志脱敏 + 功能字段编译期钉死（2026-11-30，版本号仍为 v3.4）

- 日志脱敏：`dm_diag.h` 新增 `inline void* MaskAddr(const void*)`（只留低 3 字节），`dm_diag.cpp` / `dm_cheat.cpp` / `dm_meta.cpp` / `dm_move.cpp` 共 11 处打地址的地方全部改走它——日志外发做支持时不再连带暴露被注入进程的完整 32 位地址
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
- 顺带修 `dm_scan.cpp`：一处乱码注释复原（"声明见 dm_scan.h"）、一条过期注释改为实情（不是"每 120ms 一轮"，是无节流每轮写）、`g_fd` 初始化加 `(float)` 显式转换消除 C4305 截断警告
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
- 调用点名称一律不变，`dm_cheat.cpp` 1628 → 1507 行，净 -121 行，行为零变更；`verify.bat` PASS
- 抽出导出与探测簇 `src/dll/dm_export.h/.cpp`（`DumpBrms` / `DumpIl2cppMetadata` / `DoDumpFields` / `ProbeRuntimeObjects`），`dm_cheat.cpp` 再降到 1386 行
- 抽出网络钩子层 `src/dll/dm_hook.h/.cpp`（IAT 级 ws2_32 拦截 + BRMS 动态解析观测 + 导入表探测），`dm_cheat.cpp` 降到 1029 行
- `g_paused` / `g_mtEnabled` / `g_mtAlive` 与 `PauseGuard` 收进 `dm_bridge`，成为跨模块唯一真值
- 抽出功能表与自检层 `src/dll/dm_scan.h/.cpp`（451 行）：`FeatureDesc` / `g_fd` / `SelfCheckOffsets` / `ApplyFeatures` / `RestoreAllFeatures` / `AutoCalibrate` / `SelfTestFeatures` / `AutoWriteProbe` / `AutoSweepMatch` / `FieldWatch`；`dm_cheat.cpp` 降到 574 行

## v3.4 — 维护性改造（2026-11-30）

- 新增 `src/core/dm_build.h`：版本串 + 构建时间，GUI 顶栏显示、DLL 日志首行 `D001` 打印
- 新增 `src/core/dm_text.h`：宽→UTF-8 合并为一份实现（原先 GUI / dm_diag 各抄一份）
- `README.md`、`ARCH.md` 按当前代码重写；旧版归档到 `docs/历史-*.md`
- 新增 `docs/MAINTENANCE.md`（改动流程 / 回归清单 / 故障字典 / 技术债）
- 新增 `tools/README.md`：标注 76 个脚本为一次性、勿重跑，列出已知失效项；脚本实体移入 `tools/legacy/`
- 新增 `verify.bat`：一键回归（编译 → 产物 → 版本串，`full` 追加偏移再生成），版本号从 `dm_build.h` 自动读取
- `dm_cheat.cpp` 顶部加文件导航（10 个区块），新增代码按区块归位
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
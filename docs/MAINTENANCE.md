# SR_DMM 维护手册

面向"下一次改这个工程的人"（很可能是三个月后的你自己）。先看第一节，再按第二节找对应场景，第五节是已知技术债。

---

## 一、三条铁律

| # | 铁律 | 违反的后果 |
|---|---|---|
| 1 | 所有写入必须经过 `ptrmode::EncF` / `EncBoolField`（它们带 `g_ro` 闸门） | 只读模式失效，布局不匹配时照样写内存 → 静默错写 |
| 2 | 所有偏移只在 `dm_shared.h` 定义 | 三处数字漂移，`static_assert` 也拦不住手改的另一份 |
| 3 | 改结构或功能语义必须 `DMM_SHM_VER++` | 旧 DLL 被当成兼容版本继续跑，按错布局解读 |

## 二、常见改动怎么做

### 2.1 加一个功能（写字段型）

1. `src/shared/dm_shared.h` 的 `DMM_FEATURES(X)` 加一行：
   `X(F_XXX, "分组", "名称", "单位", "说明", 槽位宏, 字段宏, 类型, 下限, 上限, 默认, 执行方式0)`
2. `DMM_SHM_VER++`（功能数量进了指纹，但语义变化仍需 bump，避免旧 DLL 误读）
3. `build.bat` → GUI 自动多出控件，DLL 自动按表读写，**不需要写 switch**
4. 若字段偏移是新的：在 `dm_shared.h` 加 `DMM_XXX` 宏 → `dm_ptr.cpp` 引用 → `regen.bat` 确认对账

### 2.2 加一个功能（位置驱动型）

照 2.1，`执行方式` 填 `1`，然后在 `dm_motion.cpp` 里实现；`ApplyFeatures` 会自动走 `move::Tick` 分支，不写任何配置字段。

### 2.3 游戏更新、偏移漂移

1. 用 `Il2CppDumper 6.7.46` 对新包重新 dump（**注意：它会忽略第三个输出参数，直接写进 exe 目录**）；
2. `regen.bat`：生成 `dm_offsets_generated.h` → `verify_offsets.py` 全 PASS → 重编；
3. 编译不过 = `dm_shared.h` 的手写值与 dump 不一致，按报错逐个改；
4. 实机跑「只读自检」，看顶栏三个灯与 `D26x` 段。

### 2.4 改共享内存协议

1. 改 `DmmShared` / `DmmCmd`；
2. `DMM_SHM_VER++`（`DmmLayoutHash` 会跟着变）；
3. **GUI 与 DLL 必须同一次编译**；不一致时 DLL 进 stage 9 只读，GUI 重建共享内存并记日志。

### 2.5 排查"改了没生效"

按顺序看：`stage` 是否 5 → `keysOk` 是否 1 → `inst` 是否非 0 → 是否有 `被改回` 计数（`D260`）→ 是否在 stage 9 只读。

## 三、构建与回归

```bat
verify.bat                :: 日常改动必跑，看到 [VERIFY] PASS 才算完
verify.bat full           :: 动过偏移 / 游戏更新后跑，会连带 regen.bat
```

`verify.bat` 会自动从 `src/core/dm_build.h` 读版本串，不需要手改脚本；它的退出码：
`0` 通过 / `1` 编译或产物缺失 / `2` 产物被占用（说明还有实例在跑，先关掉）。

回归清单（每次改动至少跑前四项，能跑满就跑满）：

| # | 项 | 通过标准 |
|---|---|---|
| 0 | 自动回归 | `verify.bat full` 六步全绿：构建 / 产物 / 版本串 / 编码 / 偏移再生成 / 离线单测 |
| 1 | 编译 | `[OK] build\SR_DMM.exe` + `[OK] build\SR_DMM.dll`，无 error |
| 2 | 启动 | 顶栏显示 `SR_DMM v3.4`，悬停可见构建时间 |
| 3 | 注入 | 三灯全绿；`SR_DMM.log` 首行有 `D001 SR_DMM v3.4 built ...` |
| 4 | 只读自检 | 日志出现自检段落，无 `ERR`，游戏不卡 |
| 5 | 功能 | 勾选后数值变化；关掉后回到原值 |
| 6 | 换局 | 连续两局，日志出现两次 `MOVE 已接入`，无 CRASH |
| 7 | 退出 | 关 GUI 后 DLL 收手（`quit`），游戏不受影响 |

### 3.1 编码与换行（改动前先看这条）

| 文件 | 编码 | 换行 | 说明 |
|---|---|---|---|
| `src/**/*.cpp`、`*.h` | UTF-8 **带 BOM** | LF | MSVC 见 BOM 即按 UTF-8 解析；`build.bat` 的 `/utf-8` 与之并存无冲突 |
| `*.bat`、`*.cmd` | 纯 ASCII，**无 BOM** | CRLF | cmd.exe 遇 BOM 会把首行当命令，报 `'……' is not recognized` |
| `*.md`、`*.tsv` | UTF-8 无 BOM | LF | 文档与偏移表，BOM 会污染解析和 diff |

规则落在根目录 `.editorconfig`。批量改编码要「只换字节、不重写内容」：先 `ReadAllBytes`，再按需前插 BOM / 去 CR，最后 `WriteAllBytes`；**不要用 `Set-Content` / `Out-File`**，它们会顺手改换行、吞末尾空行，并在 5.1 下把无 BOM 文件按 ANSI 读成乱码。

`src\core\dm_offsets_generated.h` 由 `gen_offsets.py` 生成，它写的是**无 BOM** 的 UTF-8，直接入库会让每次 `verify.bat full` 都把整个文件刷成 diff（280 行全红）。因此 `tools\ps\ensure-bom.ps1` 负责把 `src` 下所有 `.cpp/.h` 归一为 BOM + LF（幂等，只报它改过的文件），`regen.bat` 生成后调用一次、`verify.bat` 第 4 步检查前再调用一次。实测：重生成后该文件与入库版本**逐字节一致**，`git status` 保持干净，这同时证明了偏移生成的可复现性。

### 3.2 PowerShell：统一用 7

- 本机已装 PowerShell 7（MSIX，7.7.0），入口命令是 `pwsh`；`powershell.exe`（5.1）只当兜底，不再作为默认选择。
- `build.bat` / `regen.bat` / `verify.bat` 都是纯 cmd，不依赖 PowerShell；只有 `tools\ps\` 下的脚本用 PS7。
- 新写脚本：放 `tools\ps\`，首行 `#requires -Version 7.0`，UTF-8 无 BOM + LF；调用约定 `pwsh -NoProfile -NoLogo -ExecutionPolicy Bypass -File ...`。
- 现成脚本 `tools\ps\encoding-check.ps1`：按 `.editorconfig` 校验源码 BOM+LF、bat 无 BOM+CRLF、md/tsv/ps1 无 BOM，违规退出码 1。`verify.bat` 第 4 步自动调用；找不到 `pwsh` 时只打 `WARN` 不判失败，保证换机器也能跑。
- 现成脚本 `tools\ps\ensure-bom.ps1`：给 `src` 下缺 BOM 的源文件补 BOM、顺带去掉 CR（幂等）。因为脚本化批量改文件极易漏 BOM（本轮就真实翻车过 4 个文件），凡是改了源码就先跑它，再跑 `encoding-check.ps1`。

### 3.3 打包发布

`pack.bat`（薄壳，逻辑在 `tools\ps\pack.ps1`）产出 `dist\SR_DMM-vX.Y.zip`，`dist/` 已进 `.gitignore`，不入库。

zip 内含：`SR_DMM.exe`、`SR_DMM.dll`、`README.md`、`docs\*.md`、`BUILD.txt`（版本 / commit / 构建时间，工作区脏时 commit 后缀 `-dirty`）、`SHA256SUMS.txt`（上述文件的 SHA256）。

它有三道闸：产物不存在 → 退出码 2 并提示先 `build.bat`；exe/dll 二进制里不含 `DMM_VERSION_STR` → 说明产物是旧的，拒绝打包；README 里没提到该版本串 → 视为版本漂移，拒绝打包。负例验证过：`-Version v9.9` 直接 `FAIL: SR_DMM.exe does not contain v9.9`。

发版清单（顺序别乱）：① 改 `src\core\dm_build.h` 的 `DMM_VERSION_STR` ② 改 `README.md` 首行"当前版本" ③ 若动了偏移/默认值/功能表，bump `DMM_SHM_VER` ④ `verify.bat full` 全绿 ⑤ `pack.bat` ⑥ `git tag vX.Y`。

### 3.4 离线单测（test.bat）

`test.bat` 用 `tools\env.bat` 提供的工具链，把 `tests\test_main.cpp` 与 `dm_mem.cpp` / `dm_ptr_state.cpp` / `dm_diag.cpp` 编成一个控制台程序并运行，**不需要游戏、不注入、不碰真实进程内存**。

能在离线跑的原因：`EncF/DecF` 用的是 `VirtualQuery` + 解引用，栈缓冲同样可读写，所以拿本地数组冒充"游戏对象"就能验证算法自洽。当前覆盖：UTF-16↔UTF-8 往返、EncFloat 往返（含负数/次正规/大值/索引越界）、EncBool 兜底 key、地址脱敏、非法地址必须安全返回、偏移默认值与覆盖位图、布局哈希基线。

两条规矩：

1. 加了纯逻辑函数就补一条断言，别再靠"改完编过就算"。
2. `DmmLayoutHash()` 基线是**故意的锁**：改了偏移、功能表或协议版本，这里必然变红。那时先确认是有意改动，再把 `EXPECT_LAYOUT_HASH` 更新成新值；不要为了变绿去改断言。

### 3.5 路径与工具链（`tools\env.bat`）

机器相关的三个路径只写在 `tools\env.bat`：`DMM_VCVARS`（vcvars32.bat）、`DMM_IMGUI`（ImGui 源码树）、`DMM_DUMP`（dump.cs 所在目录）。三者都能用同名环境变量覆盖，所以换机器既可以改这一处，也可以只在外面 `set` 一下，不动仓库。

`build.bat` / `test.bat` / `regen.bat` 的第一件事都是 `call "%~dp0tools\env.bat"`，失败即 `exit /b 1`。env.bat 做三件事：调 vcvars32 → 补 INCLUDE（`WindowsSDK_IncludePath` 被 vcvars 留空时按 `WindowsSdkDir` 重建，缺 `um` 目录则前置）→ `where cl` 确认编译器真在 PATH 上。任一步失败打 `[ENV] ERROR` 并指出是哪个变量，不再出现"编到一半 cl 找不到 windows.h"。

新增脚本不要再抄 vcvars 那几行，一律 `call tools\env.bat`，然后各自检查自己需要的目录（build 查 ImGui、regen 查 dump.cs）。

**批处理里的 `^&` 陷阱**：`( echo ... ^& exit /b 1 )` 并不会退出——`^` 把 `&` 转义成普通字符，echo 把 `& exit /b 1` 当文本打出来，然后继续往下跑。本轮就在这里踩到：`verify.bat` 第 6 步原来是这种写法，单测失败只打一行 FAIL，脚本继续走到 `[VERIFY] PASS` 并返回 0，等于假绿。正确写法不加 `^`：`( echo ... & exit /b 1 )`。已用"临时把 test.bat 改成必失败"的负例复验，现在退出码为 1。

### 3.6 负例回归（negtest.bat）

守门脚本最危险的失败模式不是"漏检"，而是"永远绿"——它跟正常工作长得一模一样。所以每道闸都配一对用例：控制组必须绿，故意弄坏的那份必须红；控制组红了说明夹具坏了，弄坏的那份还是绿说明闸死了，两种都报 FAIL，但措辞不同。

| 用例 | 怎么弄坏 | 必须的结局 | 耗时 |
|---|---|---|---|
| 1 布局哈希锁 | 临时副本里把 `F_SUPER_JUMP` 默认值 9 改成 10（仍在 3..15，编译期约束不拦） | 单测红，且必须红在 `h == EXPECT_LAYOUT_HASH`（实测 hash `0x425BC1CF` ≠ 基线 `0x2CC4F6D7`） | ~14 s |
| 2 编码闸 | 合成一个极小 repo：一个干净文件（BOM + LF）、一个无 BOM 的 `.cpp`、一个只有 LF 的 `.bat` | 先 PASS；加入违规文件后按文件名报 `bad.cpp: missing UTF-8 BOM`、`bad.bat: bare LF` 并退 1 | ~3 s |
| 3 产物被占用 | 独占打开 `build\SR_DMM.exe` 再跑 `verify.bat` | verify 退 2 并提示 `SR_DMM_ui.exe`；解锁后重编，产物复原 | ~40 s |

用例 1、2 都在 `%TEMP%` 下的副本里做，**不碰工作区**；用例 3 会真的重编两次，所以只在 `full` 里跑。`DMM_SKIP_NEG` 是给用例 3 的防递归开关：它要跑 verify，而 verify 第 6 步又会跑 negtest。

搭建时这套负例先抓到一个真 bug：`encoding-check.ps1` 在 `Set-StrictMode -Version Latest` 下对 `Get-FilesByExt` 的返回值取 `.Count`，只有一个匹配文件时它是标量不是数组，取不到属性直接抛错、退 1。真实仓库 `src` 有 30 个文件所以永远是数组，这个洞一直藏着；换成"只有一个 .cpp 的极小仓库"必崩。已用 `@()` 强制成数组。这就是负例的用法：**把输入缩到最小，边界才露出来。**

## 四、故障字典

| 码 | 位置 | 含义 / 处置 |
|---|---|---|
| `D001` | 注入件启动 | 版本与构建时间，先确认跑的是新编的 DLL |
| `D005` | 注入件启动 | 共享内存映射失败 → Worker 已直接退出，检查会话/权限 |
| `D002/D003` | 诊断 | 模块列表（只列前 24 个），判断 DLL 是否真的在进程里 |
| `D099` | 等待 | GameAssembly 未加载，最多等 90 秒后无限重试 |
| `D179` | 堆扫描 | 50~60 秒属正常（全堆遍历），只在没有静态 Inst 时发生 |
| `D250` | BRMS | LoadLibrary/GetProcAddress 钩子数量，0 表示没挂上 |
| `D260` | 写入统计 | `功能N 写入 X 次，被改回 Y 次`；Y 高说明该字段每帧重算 |
| `D265` | 命令 | 每 5 秒打印 GUI 下发的开关/数值，核对"界面与 DLL 是否一致" |
| `D271` | 主线程 | 钩子心跳；长时间不增长说明 PeekMessage 钩子失效，写入已退化到后台线程 |
| `D274/D275` | 探针 | 进入对局的自动写入探针结果（`写入有效` / `被覆盖`） |
| `D276` | 扫描 | 候选字段分类：`可持续` / `半衰` / `被重算` |
| `D277` | 监视 | 16 个固定槽位字段的变化流水 |
| `D3xx` | 密钥 | KeyFactory 定位与密钥环解析（`D305` 会打印 keys[0..3] 与 maxIdx） |
| `M0xx` | meta | 按名查字段：`M012` 密钥环复用、`M013` 放弃初始化 |
| `stage 9` | GUI | 布局/版本不匹配，已进只读；重编两侧或重新注入 |

## 五、已知技术债（建议按此顺序处理）

| 优先级 | 项 | 说明 |
|---|---|---|
| 1 | `dm_entry.cpp` 574 行（已达标） | 已抽出桥接（`dm_bridge`）、导出探针（`dm_probe`）、网络钩子（`dm_hook`）、功能表与自检（`dm_feature`）。剩下只有设置线程、主线程调度、`Worker` 与 `DllMain`，暂不再拆 |
| 2 | `dm_move` 跨线程 | `Init` 在 Worker、`Tick` 在主线程，换局窗口需加锁 |
| 3 | 自动扫描默认开 | 目前"有功能开着就让路"，长期应改为默认 0、手动触发 |
| 4 | GUI 侧指纹不阻断 | 现在只记日志，应禁灰功能页 |
| 5 | `ScanByKeyword` 无缓存 | 每 4 字节比对类名，分钟级阻塞 |
| 6 | ~~`tools/` 76 个一次性脚本~~ 已删除（2026-11-30） | 与旧分析稿、过期扫描产物一并清理，只能从 git 历史找回（`git revert` 本次提交即可） |
| 7 | ~~`DMM_FEATURES` 未进指纹~~ 已完成（2026-11-30） | `DmmFeatureFingerprint()` 并入 `DmmLayoutHash`：功能表逐项字段 + 17 个偏移常量，改偏移/改默认值不 bump 版本也会被判不一致 |
| 8 | `--auto` 自测会 `TerminateProcess` | 误触会杀掉游戏，建议加二次确认 |
| 9 | ~~`dm_ptr.cpp` 833 行、五职责、90 处裸偏移~~ 已完成（2026-11-30） | 拆成 `dm_ptr_state` / `dm_mem` / `dm_discover` / `dm_field` / `dm_dump` 五个编译单元；偏移统一取 `dm::off`（101 处替换），可读窗口统一取 `dm::sz`；`SetOffsets` 记覆盖位图 |
| 10 | 校准覆盖值与 dump 默认值的差异不外显 | 只有 `D210` 日志和 `OffsetOverrideMask()` 位图能看到；若后续要让 GUI 感知，需先想清楚指纹怎么算（现在 `DmmLayoutHash` 只含默认值） |

## 六、禁止清单

- 不写服务端权威字段（生命 / 金币 / 结算），不进功能表、不进扫描候选；
- 不伪造登录凭据、不改客户端登录流程；
- 不在默认路径上开写入（新增诊断必须是"手动触发"或"只在无功能开启时跑"）；
- 不新增第二条写内存路径；
- 不把偏移硬编码散落到 `.cpp` 里：字段偏移只能取 `dm::off::*`，可读窗口只能取 `dm::sz::*`，可覆盖偏移只能经 `SetOffsets()` 改；
- 不在 `dm_ptr_*` 之外直接碰 `VirtualQuery` / 裸解引用，读写一律走 `dm_mem.cpp`。
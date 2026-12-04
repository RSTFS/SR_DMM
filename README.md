# SR_DMM

dmmdzz（4399 逃跑吧少年）的 32 位 IL2CPP 外部工具：ImGui 界面 + 注入 DLL，通过共享内存通信。
当前版本 **v3.4**（版本串在 `src/core/dm_build.h`，界面顶栏与日志首行都会打印）。

> 这一篇是唯一的技术文档：怎么跑、怎么改、改哪里会炸。变更历史见 `docs/CHANGELOG.md`。
> 早期设计稿与一次性脚本已清理，需要回溯查 git 历史。

---

## 一、能做什么

| 功能 | 机制 | 说明 |
|---|---|---|
| 移动速度 100~250% | 位置驱动（放大实际位移增量） | 不写任何配置字段，见 `dm_motion.cpp` |
| 跳跃初速 3~15 | 写 `MovementProperties + 0x28` | EncFloat |
| 跳跃间隔 0.1~2s | 写 `MovementProperties + 0x38` | EncFloat |
| 加速倍率 100~400% | 写 `MovementProperties + 0x18` | EncFloat，字段语义待实机确认 |

只读一侧：状态显示（生命 / 速度 / 雾距）、字段表导出、il2cpp 方法清单、BRMS 导入探测、偏移对账。只读自检不写任何内存。

## 二、怎么跑

1. 管理员运行 `build\SR_DMM.exe`；
2. 「状态」页点 **启动并注入**（`CreateProcessW` 挂起启动 + `LoadLibraryA` 远程线程，握手上限 1.5 秒）；
3. 游戏进大厅后顶栏三个灯变绿：注入已连接 / 密钥就绪 / 玩家对象；
4. 「功能」页勾选即写、拖动即改，ini 自动保存（800ms 去抖）。

## 三、结构

### 3.1 分层

```
GUI 进程   SR_DMM.exe          src/gui/SR_DMM.cpp：界面、ini、进程查找、注入
              │
              │  共享内存 Local\SR_DMM_SHM（DmmShared，协议 v13）
              │  cmd：开关 / 数值 / 一次性请求 + seq
              │  state：stage / keysOk / 玩家数值 / 日志环
              │
游戏进程   SR_DMM.dll
  dm_entry      注入主流程：DllMain / Worker / 设置线程 / 主线程钩子
  dm_feature    功能表、ApplyFeatures、自检、校准、扫描探针
  dm_hook       IAT 级 ws2_32 钩子 + BRMS 解析观测
  dm_probe      导出探针：BRMS 映像 / il2cpp 元数据 / 字段表 / 运行时对象
  dm_motion     位置驱动（读 Transform，放大位移增量）
  dm_ptr_state  运行期状态 + 偏移覆盖的唯一写入口（SetOffsets）
  dm_mem        内存原语 / SEH 包装 / EncFloat·EncBool 编解码
  dm_discover   类槽位、static_fields、实例发现（PE 扫描 + RVA/名单兜底）
  dm_field      字段访问器（三件套解析 + 单字段读写）
  dm_dump       只读诊断导出（类字段表 / 类链 / 堆扫描）
  dm_il2cpp     il2cpp 导出解析
  dm_fieldmap   按字段名查偏移
  dm_diag       日志 / 崩溃捕获 / 栈回溯
```

两侧只通过共享内存耦合：DLL 不 include GUI 的任何东西，GUI 也不直接碰游戏内存。
依赖只能单向向下：上层可以 include 下层，下层绝不 include 上层。`dm_bridge` 是最底层，`g_shm / g_readOnly / g_paused / g_mtEnabled / g_mtAlive / PauseGuard` 都在这里。

### 3.2 单一数据源

| 内容 | 唯一定义处 | 谁引用 |
|---|---|---|
| 功能表 `DMM_FEATURES(X)` | `src/shared/dm_shared.h` | DLL 展开成描述表，GUI 展开成控件表 |
| 槽位偏移 `PC_OFF_*`、`SF_OFF` | 同上 | `dm_ptr_state.cpp`（默认值取自 `dm::off`）、`dm_enc.h` |
| 子字段 `DMM_MOV_*` / `DMM_BAT_*` / `DMM_VIEW_FOG` | 同上 | `dm_ptr_state.cpp`、`dm_enc.h`、功能表 |
| 协议版本 `DMM_SHM_VER` | 同上 | 两侧指纹 `DmmLayoutHash()` |
| 生成偏移 `dmgen::OFF_*` | `dm_offsets_generated.h`（dump.cs 生成，勿手改） | `dm_enc.h` 的 `static_assert` 对账 |

加一个功能只需要在 `DMM_FEATURES` 加一行，GUI 和 DLL 自动出现，不需要两侧各写一份 switch。

### 3.3 线程模型

| 线程 | 职责 | 注意 |
|---|---|---|
| GUI 主线程 | ImGui 绘制、ini 落盘、注入 | 不碰游戏内存 |
| DLL Worker | 解析链、阶段机、命令轮询、自检 / 扫描 / 导出 | 长耗时操作都在这，不要搬进 DrawUI |
| 游戏主线程（借用） | `Hook_PeekMessageW` → `MainThreadWork` → `ApplyFeatures` | 与游戏同线程，避免同帧被覆盖 |
| `dm_motion` | `Init` 在 Worker、`Tick` 在主线程 | 换局瞬间是唯一竞态窗口（待加锁） |

线程之间不用锁：共享状态是 `volatile long` + `InterlockedExchange`，写入靠 `PauseGuard`（RAII）临时让出。`g_mtAlive` 是主线程钩子心跳，10 秒没心跳就退化为后台写入并告警。

### 3.4 阶段机

| `stage` | 含义 | GUI |
|---|---|---|
| 1 | 等 GameAssembly 加载（最多 90s，之后无限重试） | 灰 |
| 2 | 模块异常 | 红 |
| 3 | 密钥 / 指针未就绪 | 灰 |
| 5 | 就绪 | 绿 |
| 9 | 布局 / 协议版本不匹配（已降级只读） | 红 |

### 3.5 写入链路

1. GUI 勾选 → 写 `shm->cmd.on[f]` / `val[f]`，`seq+1`；
2. `BridgePoll()` 电平触发读回全部开关（不是只看 seq 变化，否则消费一次后功能会被当成关闭）；
3. `ApplyFeatures(cmd)` 按功能表逐项；
4. `ComputeValue()` 百分比换算 → 限幅（不去抖，去抖会让被重算的字段永远不写）；
5. `WriteFeature()` 双检查 `g_readOnly` / `ptrmode::ReadOnly()` → `SetFieldOn()`；
6. `EncF()` 解密 + 写入，`Rd/RdB` 全程 SEH。

写完立刻读回，偏差超 5% 记 `被改回` 计数（`D260`），Worker 每 5 秒推给 GUI：这是排查"勾了不生效"的第一现场。

### 3.6 只读闸门

```
BridgeInit() 失败（布局 / 版本不符）
      ↓
g_readOnly = 1 + ptrmode::SetReadOnly(true)
      ↓
WriteFeature → SetFieldOn → EncF / EncBoolField ──[g_ro]──→ 写内存
```

扫描、探针、自检都走 `EncF`，因此同样被拦。启动时自检这两道闸是否真的落下（`D010`），正常启动却处于只读会报 `D011`。

## 四、构建

```bat
build.bat        :: 只编译
test.bat         :: 离线单测（不需要游戏）
verify.bat       :: 回归：构建 → 单测              （日常必跑）
verify.bat full  :: 再加 偏移再生成 → 核对 → 重编  （游戏更新后跑）
regen.bat        :: 只做偏移再生成 + 重编
pack.bat         :: 打包：产物 + 文档 + SHA256 → dist\SR_DMM-vX.Y.zip
```

依赖路径只存在于 `tools\env.bat` 一处，换机器改它（或用同名环境变量覆盖，不改仓库）：

| 项 | 默认值 | 覆盖变量 |
|---|---|---|
| MSVC | `D:\EF\VisualStudio\VC\Auxiliary\Build\vcvars32.bat` | `DMM_VCVARS` |
| ImGui | `D:\RS_TFS\AA\imgui-1.93.1` | `DMM_IMGUI` |
| dump 目录 | `D:\RS_TFS\AA\Dump\dmmdzz_dump` | `DMM_DUMP` |

`build.bat` / `test.bat` / `regen.bat` 都先 `call tools\env.bat`：它调 vcvars32、补 INCLUDE（本机 vcvars 有时留空 `WindowsSDK_IncludePath`，`cl` 就找不到 `windows.h`）、确认 `cl` 在 PATH 上；路径不对立刻 `[ENV] ERROR` 退出。

编译参数：`/LD /MT /O2 /EHsc /W3 /WX /utf-8 /D_WIN32_WINNT=0x0601`，32 位。
产物被占用时会落到 `build\SR_DMM_ui.exe` / `build\SR_DMM_next.dll`，说明还有实例在跑，先关掉再编；`verify.bat` 见到这两个文件会直接退 2。

## 五、改代码怎么做

### 5.1 加功能（写字段型）

1. `src/shared/dm_shared.h` 的 `DMM_FEATURES(X)` 加一行：
   `X(F_XXX, "分组", "名称", "单位", "说明", 槽位宏, 字段宏, 类型, 下限, 上限, 默认, 执行方式0)`
2. `DMM_SHM_VER++`（功能数量已进指纹，语义变化仍需 bump）；
3. `build.bat` → GUI 自动多出控件，DLL 自动按表读写；
4. 若是新字段：`dm_shared.h` 加 `DMM_XXX` 宏 → 引用处取 `dm::off::*` → `regen.bat` 确认对账。

### 5.2 加功能（位置驱动型）

照 5.1，`执行方式` 填 `1`，在 `dm_motion.cpp` 实现；`ApplyFeatures` 自动走 `move::Tick` 分支，不写任何配置字段。

### 5.3 游戏更新、偏移漂移

1. 用 `Il2CppDumper 6.7.46` 对新包重新 dump（**它会忽略第三个输出参数，直接写进 exe 目录**）；
2. `verify.bat full`：生成 `dm_offsets_generated.h` → `verify_offsets.py` 全 PASS → 重编 → 单测；
3. 编译不过 = `dm_shared.h` 的手写值与 dump 不一致，按 `static_assert` 报错逐个改；
4. 实机跑只读自检，看顶栏三灯与 `D26x` 段。

### 5.4 改共享内存协议

1. 改 `DmmShared` / `DmmCmd`；
2. `DMM_SHM_VER++`（`DmmLayoutHash` 会跟着变）；
3. GUI 与 DLL 必须同一次编译；不一致时 DLL 进 stage 9 只读，GUI 重建共享内存并记日志。

### 5.5 编码与工具链规矩

| 文件 | 编码 | 换行 |
|---|---|---|
| `src/**/*.cpp`、`*.h` | UTF-8 带 BOM | LF |
| `*.bat`、`*.cmd` | 无 BOM | CRLF |
| `*.md`、`*.tsv`、`*.ps1` | 无 BOM | LF |

规则落在 `.editorconfig`；`tools\encoding_check.py` 按它校验并在 `verify.bat` 里跑。批量改文件要「只换字节、不重写内容」，别用会改换行、吞末尾空行的写法。

`src\core\dm_offsets_generated.h` 由 `gen_offsets.py` 生成且无 BOM，`tools\encoding_check.py --fix` 负责归一（`regen.bat` 与 `verify.bat` 各调一次，幂等），否则每次 `full` 都会刷出满屏假 diff。

两个容易踩的坑：

- **批处理里 `^&`**：`( echo ... ^& exit /b 1 )` 不会退出——`^` 把 `&` 转义成普通字符，echo 把 `& exit /b 1` 当文本打出来继续跑。要写成 `&`。
- **`/Fo:"dir\"`**：收尾反斜杠会被 CRT 当成转义引号，把后面的源文件全吞掉，报"缺少源文件名"。要么不加引号，要么先 `cd` 进目录用相对路径。

### 5.6 单测与负例

`test.bat` 把 `tests\test_main.cpp` 与几个纯逻辑编译单元编成控制台程序，**不需要游戏、不注入**（栈缓冲冒充游戏对象，`EncF/DecF` 的 `VirtualQuery` 路径照样走通）。覆盖 UTF-16↔UTF-8 往返、EncFloat 往返、EncBool、地址脱敏、非法地址、偏移默认值与覆盖位图、布局哈希基线。

两条规矩：加了纯逻辑函数就补一条断言；`DmmLayoutHash()` 基线是**故意的锁**，改了偏移 / 功能表 / 协议会变红，先确认是有意改动再更新 `EXPECT_LAYOUT_HASH`。

### 5.7 回归清单

| # | 项 | 通过标准 |
|---|---|---|
| 0 | 自动回归 | `verify.bat full` 全绿 |
| 1 | 启动 | 顶栏 `SR_DMM v3.4`，悬停可见构建时间 |
| 2 | 注入 | 三灯全绿；日志首行 `D001 SR_DMM v3.4 built ...` |
| 3 | 只读自检 | 有自检段落、无 `ERR`、游戏不卡 |
| 4 | 功能 | 勾选后数值变化，关掉回到原值 |
| 5 | 换局 | 连续两局出现两次 `MOVE 已接入`，无 CRASH |
| 6 | 退出 | 关 GUI 后 DLL 收手，游戏不受影响 |

## 六、铁律与禁止清单

| # | 铁律 | 违反的后果 |
|---|---|---|
| 1 | 所有写入必须经 `EncF` / `EncBoolField` | 只读模式失效，布局不匹配时照样写 → 静默错写 |
| 2 | 所有偏移只在 `dm_shared.h` / `dm::off::*` 定义 | 三处数字漂移，`static_assert` 拦不住手改的那份 |
| 3 | 改结构或功能语义必须 `DMM_SHM_VER++` | 旧 DLL 被当成兼容版本，按错布局解读 |

禁止：

- 不写服务端权威字段（生命 / 金币 / 结算），不进功能表、不进扫描候选；
- 不伪造登录凭据、不改客户端登录流程；
- 不新增第二条写内存路径；
- 不在 `dm_ptr_*` 之外直接 `VirtualQuery` 或裸解引用，读写一律走 `dm_mem.cpp`；
- 不在默认路径上开写入（新增诊断只能手动触发，或只在无功能开启时跑）；
- 不加隐蔽手段（线程隐藏、擦 PE 头、摘模块链、IAT 卸载）：既有实现保持原样，不再扩。

## 七、出问题看哪里

| 现象 | 先看 |
|---|---|
| 界面起来但注入失败 | `build\SR_DMM.log`（GUI 与 DLL 写同一文件，路径经共享内存传给 DLL） |
| 注入成功但功能无效 | 顶栏"密钥就绪"灯；`stage` 是否 5 → `keysOk` → `inst` 非 0 → `D260` 被改回计数 |
| 游戏闪退 | `SR_DMM.log` 的 `===== CRASH =====` 段（EIP/ESP + 最近 64 行） |
| 数值改了没反应 | `D260`（写入/被改回）、`D276`（扫描结论） |
| 卡顿 | `D271`（主线程钩子心跳）、`D179`（堆扫描耗时，50~60s 属正常） |

日志编号：`D0xx` 启动与通道，`D1xx` 偏移与导出，`D2xx` 钩子与探测，`D3xx` 密钥环，`M0xx` 按名查字段。看日志先找第一个 `ERR`，再倒查前一条 `D1xx`。

## 八、已知边界与技术债

| 边界 | 说明 |
|---|---|
| 只改客户端 | 服务端权威字段不碰，写了也是假的 |
| 偏移会过期 | 游戏更新后靠 `verify.bat full` + 扫描回退；扫描失败吃上次缓存 |
| 自动扫描有开销 | 每 4 字节比对类名，分钟级阻塞，所以"有功能开着就让路" |

待处理（按优先级）：

1. `dm_motion` 跨线程：`Init` 在 Worker、`Tick` 在主线程，换局窗口需加锁；
2. GUI 侧指纹不阻断：现在只记日志，应禁灰功能页；
3. 自动扫描默认开：长期应改为默认关、手动触发；
4. 写入策略：现在无节流每帧写，应改成"读回比对 + 仅漂移时写 + 周期兜底"，并把实际写入 Hz 显示出来；
5. `F_SPEED_UP`（`0x18`）语义待实机确认：先读基线、冲刺前后对比再定；
6. GUI 单文件：`SR_DMM.cpp` 近千行，按 `ui_draw` / `ui_config` / `inject` / `main` 拆，拆完必须实机点一遍；
7. ini 无 schema：字段改名或增删后旧配置只能按位置猜，应加 `schema=1` 做迁移；
8. `--auto` 自测会 `TerminateProcess`，误触杀游戏，需二次确认；
9. 校准覆盖值与 dump 默认值的差异只有 `D210` 日志和 `OffsetOverrideMask()` 能看到（`DmmLayoutHash` 只含默认值）。

## 九、范围与定位

本项目是面向**自有/授权环境**的游戏调试台：包含内存读写、IL2CPP 反射、钩子、授权与完整性校验等工程能力，并在此基础上提供界面化的开关页面。

当前实现范围以 `docs/FEATURES_PROGRESS.md` 为准；未实现项在界面中会标注原因（例如需要服务端同步）。

使用约束：

- 仅在自有账号、自建服务端或已获授权的测试环境中使用；
- 使用者需自行确认当地法律与游戏用户协议的要求；
- 项目不提供任何规避检测、注入第三方进程或规避授权的实现方案。

## 开发环境

- VS Code：直接用 `code SR_DMM` 打开，`.vscode/` 已配好 IntelliSense（C++20 / MSVC x86）与任务（build / test / deploy）
- 上传 GitHub 与忽略规则：见 [docs/DEV_VSCODE.md](docs/DEV_VSCODE.md)

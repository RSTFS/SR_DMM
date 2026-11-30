# SR_DMM 源码精读报告（v3）

> 范围：`D:\RS_TFS\AA\SR_DMM\src` 下全部 15 个文件、约 4,640 行（.cpp 3,752 / .h 396 + 生成头）
> 方法：逐文件逐函数阅读 + 与权威件交叉核对（`il2cpp_out\dump.cs`、`il2cpp_out\il2cpp.h`）
> 与前两版的差异：v1 是通用代码审计、v2 是偏移可复现性核验；本版给出**逐函数结论、根因定位和行号级证据**，并推翻了 v1 的 3 条结论。

---

## 0. 一页结论

五条必须先知道的事实：

| # | 结论 | 影响 |
|---|---|---|
| 1 | 4 个功能里，**"移动速度"从代码路径上根本不可能生效**（`move::Init()` 全工程零调用） | 用户点开这个功能一定没反应，日志只会每 3 秒打一行"推进=否" |
| 2 | 另外 3 个功能是"每 16ms 硬写 + 读回校验"，本质是打地鼠，**能否生效取决于游戏是否每帧重算该字段**，代码里没有任何长期稳定性证据（读回失败 10 次就自动关） | 功能可用性 = 偏移真伪 × 游戏重算策略，二者都未闭环验证 |
| 3 | 整条链路只硬依赖一个东西：**KeyFactory 密钥环**。找不到它，全部字段读写返回 0，功能表 4 项全废 | 单一失败点，且已实现两套编码器（一套是死代码、语义还不一致） |
| 4 | `fields_*.txt` 只导出 1 个字段，**根因已定位**：stride/offPos 组合表缺 `{20,12}`，且把 FieldInfo 的 token 当 offset 校验，第一个字段后即 break | 不是引擎差异、不是权限问题，是组合表写错 |
| 5 | 偏移表本身可信（v2 已 35/35 对账），真正风险在**并发与语义**，不在数值 | 修偏移=白修；该修的是状态机、线程与字段语义 |

六个致命缺陷（会直接导致"能跑但没用"或"保护形同虚设"）：

| 编号 | 位置 | 一句话 |
|---|---|---|
| P0-1 | `dm_move.cpp:50` `Init()` 零调用；`dm_cheat.cpp:304` 只调 `Tick` | 位置驱动功能恒 false |
| P0-2 | `dm_cheat.cpp:1385` `BridgeInit();` 丢弃返回值 | 布局指纹/版本守卫全白做 |
| P0-3 | `dm_cheat.cpp:796` `"%s\scan_%s.txt"` | `\s` 非法转义，文件写到错误路径 |
| P1-1 | `dm_move.cpp:100-114` | 位置外推自反馈，150% 实际约 200%，200% 发散 |
| P1-2 | `dm_ptr.cpp:448-459` | 字段导出只出 1 条的根因 |
| P1-3 | `dm_diag.cpp:182-190` | override 路径不建临界区，双线程写同一 FILE* |

---

## 1. 结构总览

### 1.1 三件套与数据流

```
SR_DMM.exe (D3D9 + ImGui, 32 位, /MT)
   │  CreateFileMapping "Local\SR_DMM_SHM"   ← 唯一协议：dm_shared.h
   │  CreateRemoteThread(LoadLibraryA) + 事件 Local\SR_DMM_ATTACH_<pid>
   ▼
SR_DMM.dll (注入到 dmmdzz.exe, 静态 CRT)
   ├─ SettingsThread   60ms 轮询 cmd.* → 解析命令、读设置
   ├─ Worker           200ms 循环 → 模块/密钥/类/实例、发布状态、退化写入
   └─ 主线程回调       窗口子类 WM_TIMER(16ms) 或 PeekMessageW IAT 钩子 → ApplyFeatures
                         └─ 位置驱动功能再往下调 il2cpp_runtime_invoke
```

数据全部单向：GUI 写 `DmmShared.cmd`，DLL 读；DLL 写 `DmmShared` 的状态字段，GUI 读。没有反向 RPC，唯一的"同步等待"是 `dllDetached`。

### 1.2 四条执行流（这是理解全部 bug 的前提）

| 流 | 触发 | 频率 | 主要工作 | 风险 |
|---|---|---|---|---|
| A Settings | `CreateThread` | 60ms | 消费 `cmd.want*`、同步网络/MT 开关、BRMS 模式 | 与 B 抢同一命令位 |
| B Worker | `CreateThread` | 200ms | 初始化分级重试、`InitInst`、发布、退化写入 | 全堆扫描时长期占用 |
| C 主线程 | WM_TIMER / PeekMessageW | 16ms | `ApplyFeatures` → 写字段 / 位置驱动 | 主线程开销、无节流 |
| D GUI | WM_PAINT 循环 | ~8ms | 画界面、写 cmd | 只在退出时落盘 |

### 1.3 启动时序（stage 语义）

| stage | 含义 | 由谁写 |
|---|---|---|
| 1 | 等待 GameAssembly.dll | Worker |
| 2 | 模块初始化失败（base/size 取不到） | Worker |
| 3 | 密钥环未就绪，后台重试 | Worker |
| 5 | 就绪（Inst + 偏移自检都过） | Worker |
| 9 | **布局指纹不一致** | BridgeInit |

注意 stage=9 的语义被 GUI 误解，见 2.10。

---## 2. 逐文件精读

### 2.1 `shared\dm_shared.h`（96 行）

**职责**：GUI 与 DLL 的唯一契约。功能表用 X-macro（`DMM_FEATURES`）一处定义，两边各自展开成控件和描述表——这个设计是对的，消除了"UI 有 7 项、DLL 只有 4 项"这类漂移。

**协议要点**：`magic=0x4D524453`、`version=13`、`layoutHash`、`dllDetached`、48×192 的日志环。

**问题**：

| 位置 | 级别 | 问题 |
|---|---|---|
| L32-33 | **P1** | `F_SPEED_UP` 写的是 `PC_OFF_MOVE + 0x18`，名字叫"加速倍率"。但 `dump.cs:7415` 明确 0x18 = `speedDownFactor`（减速因子），真正的加速倍率是 0x10 `speedUpFactor`——而 `dm_ptr` 自己的 `SetSpeedUp()/GetSpeedUp()`（L302/L310）用的正是 0x10。**同一个概念在功能表和底层 API 里指向两个不同字段** |
| L58 / L63 | P3 | 注释粘连：`wantIl2cpp` 一行挂了 3 条注释，`netHook` 挂了 2 条，是编辑事故，无语义影响但会误导下一个读者 |
| L88-96 | P2 | 布局指纹只算了 `sizeof`、3 个 offset、`F_COUNT`、`VER`。**改功能默认值、改偏移常量、改字段偏移都不改变指纹**——最常见的"GUI/DLL 不是同一次编译"恰恰逃过检测 |

### 2.2 `core\dm_enc.h`（207 行）

**职责**：编码结构体（`EncFloat{float raw; uint8 idx;}`）、字段偏移常量、`static_assert` 对账、以及一套 `EncDec/EncDecInt/EncEnc` 内联编解码。

**关键事实**：这 8 个字段在内存里是 8 字节一份（raw 4 + idx 1 + 对齐 3），所以 `speed@0x8 / speedUpFactor@0x10 / speedDownFactor@0x18 / rotationFactor@0x20 / jumpVelocity@0x28 / jumpVariance@0x30 / jumpInterval@0x38 / dyingMove@0x40` 全部 8 字节对齐——与 dump 完全一致。

**问题**：

| 位置 | 级别 | 问题 |
|---|---|---|
| L12-13, L16-17, L29-30 | **P1（文档性致命）** | `DM_ENABLE_WRITE`、`DM_ENABLE_PATCH` 两个开关**全工程零引用**（grep 只命中定义处）。也就是说"`/DDM_ENABLE_WRITE=1` 才开放写操作"是空承诺：**默认就在写内存**。README L9 还写着"build.bat 默认 full（PATCH=1 WRITE=1）"，而 build.bat 里根本没有这两个宏 |
| L169-174 | P2 | `EncEnc()` 会把 `idx` 推进一格（`(idx+1)%maxIndex`），而 `dm_ptr::EncF()`（L259-270）保持 idx 不动。两套编码器语义不同；好在 `EncEnc` 从未被调用 |
| — | P3 | 10 条 `static_assert` 只覆盖部分字段，未覆盖 `EncInt/EncBool` 与子对象槽位的关系 |

### 2.3 `core\dm_offsets_generated.h`（65 行）

**职责**：`gen_offsets.py` 从 `dump.cs` 生成的 46 条 `OFF_*` + 10 条 RVA 常量。

**核对结论**：v2 已用真 Il2CppDumper 重跑验证 35/35 PASS，本版复核无新问题。

**问题**：

| 位置 | 级别 | 问题 |
|---|---|---|
| 全部 RVA 常量 | P2 | **零引用**。`dm_ptr.cpp` 里另有一份手写的 `KEYFACTORY_SLOT_RVA=0x60BBE90`（L15）和 `kKeyRva[]={0x60CBE90,0x60BBE90}`（L160），`kPcRva[]={0x60D8FBC}`（L214）。生成表与运行期表**两套并存且不一致**——生成链只完成了"对齐偏移"，没完成"自动供给 RVA" |

### 2.4 `core\dm_diag.h/.cpp`（45 + 302 行）

**职责**：分阶段诊断日志。三件套：文件日志（带阶段耗时）、256 条内存环（崩溃时倒出）、`__try` 崩溃过滤器 + EBP 走栈。

**设计好的地方**：自写 `_snprintf_wrap` 避开 `_snprintf_s` 的 `__fastfail`（注释 L15 说得对，静态 CRT 下这个坑很真实）；日志用 `InterlockedIncrement` 取环形槽位，避免两线程互相覆盖。

**问题**：

| 位置 | 级别 | 问题 |
|---|---|---|
| L181-191 | **P1** | `Init()` 走 `g_overridePath` 分支时，在 `return` 前**没有 `InitializeCriticalSection`**，`g_csInit` 永远 false → `Lock()/Unlock()`（L38-39）全是空操作。而 override 路径正是"GUI 指定统一日志文件"的正常路径（`dm_cheat.cpp:1387` 会调 `SetPath`），此时 Worker + SettingsThread + 主线程三方写同一个 `FILE*` |
| L54-60 | P3 | `AddrToModule` 里 `wpath[MAX_PATH]` 定义后从未使用（编译警告 C4189） |
| L163 | P3 | `WalkStack(16)` 依赖 EBP 链；`/O2` 且未加 `/Oy-` 时局部帧无 EBP，栈回溯大概率只有一两层 |

### 2.5 `dll\dm_ptr.h/.cpp`（69 + 775 行）— 最核心的模块

**职责**：进程内全部"内存真相"都在这里——模块基址、类槽位、密钥环、实例链、编解码、子对象、导出、全堆扫描。

**函数地图（按调用顺序）**：

| 函数 | 位置 | 作用 | 评价 |
|---|---|---|---|
| `InitModule` | L74 | 取 GameAssembly base/SizeOfImage，校验 PE | 干净，不校验版本/大小，换游戏版本也能过（好事） |
| `FindSlotByName` | L90 | 扫 .text 找 `A1 xx; 8B 40 5C` 等 3 种形态，比对 klass 名 | 只认 3 种指令编码；**每次调用全量扫 ~100MB 代码**，无缓存 |
| `TryKnownRva` | L141 | 先试已知 RVA，命中即用 | 好设计（快路径 + 慢路径兜底） |
| `InitKeys` | L157 | 在 KeyFactory 静态字段里找 `Int32[]`，取元素内联地址 | 见下方三条问题 |
| `FindPcSlot` | L212 | 同 FindSlotByName，RVA 候选 `0x60D8FBC` 已过期 | 靠扫描兜底，实测可用 |
| `InitInst` / `PlayerAt` / `PlayerCount` | L225/L356/L336 | 遍历 `Inst` 数组链 | 依赖 `PC_INST=0x2C`，正确 |
| `DecF` / `EncF` | L250/L259 | xor 解密/加密，idx 保位 | 正确且与游戏一致 |
| `Props` | L271 | 一次性取 m/v/b 三个子对象 | 见 P2 |
| 字段级 API ×20 | L279-330 | Life/Speed/Fog/Jump/… | 一致性好 |
| `ScanForInstances` | L536 | 全 4GB 步进 4 字节找 `klass==PlayerController` | 实测 50~60s |
| `DumpClassFields` | L465 | 导出字段名+偏移 | **只出 1 条**，见 P1-2 |
| `ProbeSubObjects` | L604 | 在 PC 里扫候选子对象偏移 | 有价值（替代硬编码 0x9C/0xA0/0xA4） |

**问题**：

| 位置 | 级别 | 问题与依据 |
|---|---|---|
| L445-463 | **P1（根因，本版新结论）** | `FindFieldsArray` 的 4 组 stride/offPos 是 `{16,12}{12,0}{20,16}{24,20}`。真实 `FieldInfo` 在 32 位下是 20 字节：`name@0, type@4, parent@8, offset@0xC, token@0x10`。所以唯一正确的组合是 **`{20,12}`，表里没有**。表里的 `{20,16}` 拿 `token` 当 offset 校验（L439 `Rd(ent+offPos) > 0x8000 → break`），token 形如 `0x04000001`，第 0 个字段就 break → 计 0 条；`{16,12}`/`{12,0}` 错位后第 1~2 个字段就断 → 最终 `bestN=1`。**这就是"字段导出只出 1 条"的全部原因**，与引擎、权限、加密无关 |
| L157-207 | P2 | `kKeyRva[]={0x60CBE90, 0x60BBE90}` 与 L15 的 `KEYFACTORY_SLOT_RVA=0x60BBE90` 重复且互不一致（差 0x10000，疑似手误）；常量本身零引用 |
| L200-203 | P2 | `g_maxIdx = maxIdx ? maxIdx : min(len,255)` 未校验 `maxIdx <= len`。日志实测 maxIdx=128、len=128 恰好合法；换版本若 maxIdx>len，`DecF` 会按 idx 读越界密钥 |
| L271-282 | P2 | `Life/MaxLife/Speed/Fog` 都先调 `Props()`，而 `Props` 要求 m、v、b **三者全部非空**。结果：只要 ViewProperties 还没建好，`Speed()` 也返回 0 → GUI 显示"速度 0"。耦合过紧 |
| L90-137 | P2 | `FindSlotByName` 每次调用重新扫全 .text；而 `DumpClassFields`、`ProbeSubObjects`、`meta::FieldOffset` 路径会反复调用它 → 单次几十到几百毫秒，导出时明显卡 |
| L536-540 | P2 | `ScanForInstances` 从 0x10000 到 0x7FFF0000、步进 4 字节全 4GB 扫。日志 D179 记录耗时 50~60 秒，期间该线程完全阻塞；`dm_meta` 里还有一份同样的实现（L161-186） |
| L32-44 | ✔ | 这一段 `InRange/Readable` 是**正确的**（`a+n <= base+size`）。注意 `dm_meta` 的 `Readable` 写错了（见 2.7），不要把两者混为一谈 |

---### 2.6 `dll\dm_il2cpp.h/.cpp`（31 + 324 行）

**职责**：把 GameAssembly 导出的 22 个 il2cpp API 找出来封装，让上层能"查类、查字段、拿权威偏移、调方法"，而不是靠猜。

**这是整个工程里最有价值的新模块**——`il2cpp_field_get_offset` 拿到的偏移是引擎自己给的，比任何 dump 都权威；`DumpFieldsFull` 也是唯一可靠的字段导出路径（对比 2.5 里那套猜 stride 的）。

**22 个 API**：domain_get / domain_get_assemblies / assembly_get_image / class_from_name / class_get_methods / method_get_name / method_get_param_count / runtime_invoke / thread_attach / class_get_name / image_get_name / method_get_return_type / method_get_param / method_get_param_name / method_is_static / type_get_name / object_new / object_get_class / class_get_fields / field_get_name / field_get_offset / field_get_type。

**问题**：

| 位置 | 级别 | 问题 |
|---|---|---|
| L89；`dm_cheat.cpp:1055` | P3 | 日志硬写 `"il2cpp API 解析 %d/11"`，实际 22 个。历史文案没跟着改，会把"22/22"显示成"22/11" |
| L98 | P2 | `Ready()` 只要求 `p_cfn && p_methods && p_invoke && g_ok>=8`。但 `FindClass` 还需要 `p_domain/p_asm/p_img`（L101）；少了这三个，`Ready()` 仍为 true，之后所有 `FindClass` 静默返回 nullptr |
| L100-130 | P2 | `FindClass` 每次都**遍历全部程序集 × 全部类**。`meta::FieldOffset` 在 `ProbeRuntimeObjects` 的循环里被调 3 次，`dm_cheat.cpp:1361` 每条又要遍历一遍 → 明显卡顿。类指针完全可以缓存 |
| L91-93 | 记录 | `il2::Init()` 会 `thread_attach` 当前线程（正确），但它从 Worker 线程调用；之后在游戏主线程调 `runtime_invoke` 时线程已 attach，不会崩。**这是对的，不要改** |

### 2.7 `dll\dm_meta.h/.cpp`（24 + 231 行）

**职责**：想用 il2cpp 元数据做"不依赖硬编码偏移"的字段访问层（`FieldOffset` / `SlotOffset` / `ReadF` / `WriteF` / `IsLocal`）。

**实际状态：半成品，且已被主路径绕开。**

| 位置 | 级别 | 问题 |
|---|---|---|
| 全文件 | **P1** | `meta::Init()` **全工程零调用**（grep 只命中定义处 `dm_meta.cpp:209`）。所以 `g_pcClass`、`g_self`、`g_localFlagOff` 全是 0。`meta::Ready()` 恒 false；只有 `meta::FieldOffset()`（它自己直接调 `il2::FindClass`）还能用 |
| L222-227 | **P1** | 密钥环段落是个空壳：`void* kf = il2::FindClass("", "KeyFactory"); if (kf) { DWORD sf = 0; (void)sf; }` —— 什么都没做。`g_maxKey`/`g_keysPtr` 永远为 0 |
| L62-79 | P1 派生 | 因为 `g_maxKey==0`，`ReadF` 直接 `return plain`（L67），即把加密字段的 raw 位当浮点解释 → 返回垃圾值。`dm_cheat.cpp:1364` 用它打印 `m_Body`，输出无意义（而且 m_Body 是对象引用不是 EncFloat，本身也不该用 ReadF） |
| L20-26 | P1 | `Readable(a,n)` 判据是 `m.RegionSize >= n`，**漏了 `a+n <= base+RegionSize`**。对象靠近页尾时判为可读、实际越界；虽然被 `__try` 兜住，但会返回错值而不是 false |
| L161-186 | P2 | `FindLocalPlayer` 又是一份"全 4GB 步进 4 字节"的扫描，和 `dm_ptr::ScanForInstances` 重复。两套实现、两处维护 |
| L14-18 | ✔ | 这里的 `__try` 包 `memcpy` 是对的（SEH 下读坏指针会转 EXCEPTION_IN_PAGE_ERROR） |

**结论**：这个模块当前应该"要么接通、要么删掉"。留着半成品比没有更危险——它给上层提供了看起来可用、实际返回值错误的 API。

### 2.8 `dll\dm_move.h/.cpp`（16 + 118 行）

**职责**：位置驱动的移动加速——不写 `speed` 字段，而是每 tick 读 Transform 位置、按位移增量 ×(f-1) 外推、再 set_position 回去。思路是绕开"速度字段每帧被游戏重算"。

**P0-1：这个模块永远不会工作。**

```
dm_move.cpp:50  bool Init(DWORD pcObject)   ← 定义
全工程引用：dm_cheat.cpp:304  move::Tick(want)   ← 只有 Tick，没有 Init
```

`Ready()`（L21）要求 `g_mGetPos && g_mSetPos && g_mGetTrans && g_pc` 全部非空，而这三者只在 `Init()` 里赋值。于是 `Tick()` 第一行 `if (!Ready()) return false;` 直接返回，日志每 3 秒打一次"倍率=150% 推进=否"，**功能看起来开启了，实际一个字节都没动**。

**P1-1：就算接上 Init，位置外推的数学也是错的。**

`Tick` 每帧算 `dx = cur - g_last`，然后 `cur += dx*(f-1)` 并 `set_position`，最后把**外推后的位置**写回 `g_last`（L110、L114）。下一帧 `cur` 起点已经包含了这次外推，于是

\[ dx_n = v + (f-1)\,dx_{n-1} \]

稳态是 \( v/(2-f) \)：f=1.5 时实际位移趋近 **2v（即 200%）**，而不是 150%；f→2 时分母趋零，位移指数发散（瞬间飞出地图 → 服务端判定异常移动）。正确做法是记录并扣除"自己上一帧额外推的那一段"：

```cpp
// g_extra[3] 保存本帧外推量；下一帧先做 cur -= g_extra 得到"游戏真实位置"
```

**其他**：

| 位置 | 级别 | 问题 |
|---|---|---|
| L38-48 / L83 | P2 | 每帧 `il2cpp_object_new` 造一个装箱 Vector3 当参数 → 每帧一次托管分配，GC 压力随帧率线性增长 |
| L17 / L71 | P2 | `g_tf` 缓存 Transform，`g_pc` 在 Init 时固定。玩家重生/换局后实例变了，缓存指针指向已销毁对象；有 `__try` 不会崩，但会静默失效（要等 `GetPos` 失败才 `g_tf=0` 重建） |
| L106 | P2 | `dist2 < 25.0f`（即单帧位移 <5 米）过滤瞬移；正常跑动单帧远小于此，但传送/复活会被当成"瞬移"跳过——这反而是对的，属于有意设计，记录一下避免下次误判 |
| L94-116 | P2 | `Tick` 在主线程回调里跑，每帧 2 次 `runtime_invoke` + 1 次 `object_new`。Unity 主线程本来就紧，这里没有任何预算控制 |

### 2.9 `dll\dm_cheat.cpp`（1,562 行）— 主控与状态机

**分段**：

| 段 | 行 | 内容 |
|---|---|---|
| 共享内存 | L20-108 | `BridgeInit` / `BridgePoll` / `BridgePublish` / `BridgeLog` |
| 功能表 | L150-260 | 由 `DMM_FEATURES` 展开成 `g_fd[]`，含 read/write/恢复 |
| 写入核心 | L254-346 | `ApplyFeatures`：捕获基准 → 算目标 → 写 → 读回校验 |
| 工具 | L350-430 | `OutDir/ExeDir`、`HideCurrentThread`、PEB 改名 |
| 自检/校准 | L430-900 | `SelfCheckOffsets`、`AutoCalibrate`、`SweepCandidate`、`FieldWatch` |
| 导出 | L560-1050 | 元数据 / BRMS / 导入表 / 视野扫描 |
| il2cpp | L1053-1088 | `DumpIl2cppMethods`（sig_*.txt + fields_*.txt） |
| 主线程调度 | L1096-1200 | PeekMessageW IAT 钩子 + 窗口子类 + 16ms 定时器 |
| Worker | L1379-1560 | 初始化分级重试 + 状态发布 + 退化写入 |

**问题**：

| 位置 | 级别 | 问题 |
|---|---|---|
| L1385 | **P0-2** | `BridgeInit();` 返回值被丢弃。`BridgeInit` 在布局指纹不一致（L58-63）或版本不一致（L65-68）时返回 false，但 `g_shm` 已被赋值，Worker 继续用**布局不匹配的共享内存**读写。此时 `stage=9` 写在 shm 里，而 GUI 把 `stage>=5` 显示成"就绪"（见 2.10）→ 用户看到"就绪"，实际两边结构错位 |
| L796 | **P0-3** | `_snprintf_s(fp, ..., "%s\scan_%s.txt", OutDir(), kws[i])`。`\s` 在窄字符串里是非法转义，MSVC 报 C4129 后当字面 `s` 处理 → 实际格式串变成 `"%sscan_%s.txt"`，文件落在 **`...\buildscan_FogView.txt`**（丢反斜杠、和 build 目录名粘在一起）。功能"扫描视野组件"因此写错位置，且 `DumpKeywordObjects` 的返回值不受影响，日志还会报"OK 扫描完成" |
| L782-783 vs L1447-1448 | **P1** | `wantDumpMeta` / `wantDumpBrms` 被 **SettingsThread 和 Worker 两个线程同时消费**，两边都是"读-判-清零"非原子序列。GUI 点一次"导出 BRMS"，两个线程可能都看到 1，于是并发写同一个 `brms_dump_<pid>.bin` → 文件互相截断。`wantDumpFields` 只在 Worker 消费，反而没有这个问题 |
| L254-345 | **P1（性能/痕迹）** | `ApplyFeatures` 由 16ms 定时器调用，L278 注释仍写"每 120ms 一轮"。实测写入频率 = 60Hz × 4 功能 ×（1 写 + 3 读）≈ 每秒近千次游戏内存访问，且**永不节流**（L279 注释自己写"无节流：每次进入都写"）。对 `jumpVelocity` 这类游戏每帧重算的字段是硬碰硬，副作用是写痕迹密集 |
| L287-293 | P3 | 关闭分支还原基准后不清 `g_failCount`，下次开启会继承上一次的失败计数 |
| L34 / L281 | P3 | `g_lastSeq` 定义未用；`targets[1]`、`tn=1` 是"多目标"抽象的唯一残留 |
| L1441-1443 | P2（权衡） | `DM_WIPE_PE=1` 注入后抹掉自身 PE 头。好处是降低内存扫描特征，代价是**崩溃转储里认不出这个模块**，与 `dm_diag` 的"看日志就知道崩在哪"目标自相矛盾 |
| L325-327 | P2 | TRACE 每条最多 20 条，但 `g_traceCount` 在两个线程里都可能被加（MT + Worker 退化路径），会互相抢名额——影响很小，记录备查 |
| L273 | ✔ | `restoreAll` 现在**同时**清 `cmd.on[]`，v1 报的"恢复后功能永久失效"确实已修好 |
| L710；钩子 | ✔ | `PatchIatOf` 里 `if (orig && !*orig) *orig = 原值` 会在挂钩时补上原始函数指针，所以 `g_o_sendto2` 未在 `EnsureWs2` 赋值**不是 bug**（v1 曾误判，本版澄清） |

### 2.10 `gui\SR_DMM.cpp`（967 行）

**职责**：D3D9 + ImGui 单窗口，四页签：功能 / 日志 / 调试导出 / 设置，顶栏显示阶段、血量、速度。

**问题**：

| 位置 | 级别 | 问题 |
|---|---|---|
| L559 | **P1（误导）** | `if (g_shm && g_shm->stage >= 5) stage = "就绪";`。stage=9 是"布局指纹不一致"，`9>=5` 成立 → 顶栏显示"就绪"。用户界面上永远看不到"两边版本不匹配"这个关键错误 |
| L802（唯一调用点） | **P1（功能）** | `SaveConfigNow()` 只在 `WM_DESTROY` 里调一次。而 `MarkConfigDirty()`（L354）注释承诺"由主循环去抖后真正落盘"——**主循环里根本没有这个去抖逻辑**（grep 只有 8 处 `SaveConfig()` 调用，全是 `MarkConfigDirty`）。结果：任务管理器结束进程 / 程序崩溃 → 本次所有设置（含校准出的偏移）全丢 |
| L357 | P2 | 守卫写成 `if (!g_shm && !g_cfgDirty) return;`，语义变成"有 shm 就无条件写"，与"脏标记"意图相反（应为 `if (!g_cfgDirty) return;`） |
| L884-886 | P3 | `LoadConfig()` 连续调用两次（第一次在 `AttachShm` 前，第二次在后），第二次会覆盖第一次的结果。目前无害，但读两遍 ini 是多余的 |
| L241 / L887 | P3 | `g_autoStart` 从未被命令行或配置赋值（`--auto` 走的是另一条 `AutoSelfTest`），`AutoStartThread` 是死代码 |
| L865 | P3 | `--auto` 自测结束会 `TerminateProcess` 杀掉游戏。仅调试用，但没有任何编译开关隔离，误发一个 `--auto` 就把游戏杀了 |
| L793 | P3 | 退出时 `Sleep(20) × 40` 等 `dllDetached`，最多阻塞 UI 线程 800ms（窗口"卡一下才关"） |

---## 3. 跨文件问题

### 3.1 两套编解码器，语义不一致

| 实现 | 位置 | idx 处理 | 是否被使用 |
|---|---|---|---|
| `EncDec / EncDecInt / EncEnc` | `dm_enc.h:130-179` | `EncEnc` 会 `idx=(idx+1)%count` | **否**（头文件内联，零调用） |
| `dm_ptr::DecF / EncF` | `dm_ptr.cpp:250-270` | idx 保持不动 | 是（唯一主路径） |

两套实现并存本身不致命，但如果哪天有人"顺手用一下" `EncEnc`，写进去的数据 idx 会漂移，读回来全错，而且症状是"偶尔数值跳变"，极难定位。**建议直接删掉 `dm_enc.h` 里的编解码函数**，只留结构体与断言。

### 3.2 五个编译开关，三个是死的

| 宏 | 声明 | 代码引用 | 结论 |
|---|---|---|---|
| `DM_ENABLE_PATCH` | 0 | 0 处 | 死开关 |
| `DM_ENABLE_WRITE` | 0 | 0 处 | **死开关，且误导性最强**：注释与 README 都说"默认只读"，实际永远写 |
| `DM_HIDE_NAME` | 0 | 1 处（`SpoofModuleName`） | 有效 |
| `DM_WIPE_PE` | 1 | 1 处 | 有效（默认开） |
| `DM_DIAG` | 1 | 6 段 | 有效 |
| `DM_UNLINK_PEB` | 0 | 1 处 | 有效 |

### 3.3 命令通道：电平 + 双消费者

`DmmCmd` 把两类语义混在一个结构里：

- **电平类**（`on[]/val[]/writeTrace/mtHook/brmsMode/netLog`）：状态，必须每 tick 重读 —— `BridgePoll` 已经这么做了，正确。
- **脉冲类**（`wantDumpMeta/wantDumpBrms/wantCalib/wantIl2cpp/wantSelfTest/wantScanVision/wantBrmsImp/wantDumpFields`）：一次动作，必须**原子取走**。当前是 `if (x) { x = 0; Do(); }`，非原子，且部分脉冲有两个消费者。

这就是 3.2 表里 P1 的来源。修法：给每个脉冲加一个 `InterlockedExchange(&p, 0)` 包装。

### 3.4 文档 / 注释与实现的三处硬偏差

| 文档位置 | 文档说 | 实现是 |
|---|---|---|
| `README.md:9` | build.bat 默认 full（PATCH=1 WRITE=1） | build.bat 无任何 `/D` 开关，`dm_enc.h` 里默认 0，且两个宏零引用 |
| `README.md:185` | 先用 build_diag 版（PATCH=0/WRITE=0，全程不写）注入 | 不存在 build_diag 目标；任何编译产物都会写内存 |
| `dm_cheat.cpp:278` | 每 120ms 一轮 | 由 16ms 定时器调用，实际 60Hz |
| `dm_cheat.cpp:279` | （同一行）`g_lastApply = now; // 无节流` | 与上一行注释互相矛盾 |

文档性偏差在逆向工具里不是小事：它决定了"这次注入会不会留下写痕迹"这种判断。

### 3.5 性能热点（按实际耗时排序）

| 热点 | 触发 | 量级 | 影响 |
|---|---|---|---|
| `ScanForInstances`（+ `meta::FindLocalPlayer` 副本） | 按需 / Inst 失效 | 50~60s | 期间线程全阻塞 |
| `FindSlotByName` | 每次导出/探测 | 数十~数百 ms × 调用次数 | 导出卡顿 |
| `il2::FindClass` | 每次 FieldOffset | 遍历全部程序集 | 卡顿 |
| `ApplyFeatures` | 每 16ms | ~1000 次内存访问/秒 | 主线程占用 + 写痕迹 |
| `move::Tick` | 每 16ms | 2 次 invoke + 1 次 alloc | 主线程占用 + GC |

---

## 4. 缺陷总表

| ID | 级别 | 位置 | 问题 | 修法（一句话） |
|---|---|---|---|---|
| P0-1 | 致命 | `dm_move.cpp:50` / `dm_cheat.cpp:304` | `move::Init` 零调用，功能恒失效 | 在 `InitInst()` 成功后调一次 `move::Init(inst)`，实例变化时 `move::Reset()` |
| P0-2 | 致命 | `dm_cheat.cpp:1385` | `BridgeInit()` 返回值丢弃，指纹守卫失效 | `if (!BridgeInit()) { 记日志; 只做诊断不做写入 }` |
| P0-3 | 致命 | `dm_cheat.cpp:796` | `"%s\scan_%s.txt"` 非法转义 | 改成 `"%s\\scan_%s.txt"` |
| P1-1 | 高 | `dm_move.cpp:100-114` | 位置外推自反馈，150%→约200%，200%发散 | 记录并扣除上一帧的自增量 |
| P1-2 | 高 | `dm_ptr.cpp:445-463` | 字段导出只出 1 条 | 组合表加 `{20,12}`；更好：用 `field_count@0xA8` 定界 + 固定 stride 0x14 |
| P1-3 | 高 | `dm_diag.cpp:182-190` | override 分支不建临界区 | 把 `InitializeCriticalSection` 提到两个分支之前 |
| P1-4 | 高 | `dm_shared.h:32-33` | "加速倍率"写 `speedDownFactor@0x18` | 改 `0x10`（`speedUpFactor`）或改名"减速因子"，需实测确认 |
| P1-5 | 高 | `dm_cheat.cpp:782/1447` | 两个线程消费同一脉冲 | 统一用一个 `TakeFlag()`（InterlockedExchange） |
| P1-6 | 高 | `SR_DMM.cpp:802` | 配置只在退出时落盘 | 主循环加去抖落盘（脏 + 800ms） |
| P1-7 | 高 | `SR_DMM.cpp:559` | stage=9 显示"就绪" | 改成 switch：1/2/3/5/9 各自文案 |
| P1-8 | 高 | `dm_meta.cpp:209` / `222-227` | 半成品模块，`ReadF` 返回垃圾 | 删掉 `ReadF/WriteF` 对外的暴露，或接通 `Init` 与密钥环 |
| P2-1 | 中 | `dm_meta.cpp:20-26` | `Readable` 越界判据错 | 改成 `a+n <= base+RegionSize` |
| P2-2 | 中 | `dm_ptr.cpp:200-203` | 未校验 `maxIdx <= len` | 加 `if (maxIdx > len) maxIdx = (uint8)len;` |
| P2-3 | 中 | `dm_ptr.cpp:271-282` | `Props` 三者全非空才返回 | 改成分字段独立判断 |
| P2-4 | 中 | `dm_il2cpp.cpp:98` | `Ready()` 门槛不足 | 加上 `p_domain && p_asm && p_img` |
| P2-5 | 中 | `dm_il2cpp.cpp:100` | `FindClass` 无缓存 | 按 (ns,name) 缓存类指针 |
| P2-6 | 中 | `dm_cheat.cpp:254-345` | 60Hz 无节流硬写 | 加 50ms 节流；恢复路径不受限 |
| P2-7 | 中 | `dm_enc.h` 全段 | 死开关 + 死编解码器 | 删 `EncEnc`，删 `DM_ENABLE_WRITE/PATCH` 或真正接上 |
| P2-8 | 中 | `dm_offsets_generated.h` | RVA 表零引用，与手写表并存 | 让 `dm_ptr` 引用生成表，删手写常量 |
| P2-9 | 中 | `dm_cheat.cpp:1441` | `DM_WIPE_PE` 与 diag 目标冲突 | 发布版可留，调试版置 0 |
| P3-1 | 低 | 多处 | 注释粘连、日志文案过期（11 vs 22）、未使用变量 | 顺手清理 |
| P3-2 | 低 | `SR_DMM.cpp:884` | `LoadConfig` 调两次 | 删掉一次 |
| P3-3 | 低 | `SR_DMM.cpp:241` | `g_autoStart` 死代码 | 删或接上命令行 |
| P3-4 | 低 | `SR_DMM.cpp:865` | `--auto` 杀游戏无隔离 | 加 `#if DM_DIAG` 或确认提示 |

---

## 5. 建议修复顺序

**第 1 步（半小时，收益最大）**：P0-1 / P0-2 / P0-3 / P1-3。
这四条都是"一行级"改动，但分别决定了：移动功能能不能用、版本守卫有没有意义、扫描文件写在哪、日志会不会互相踩。

**第 2 步（半天，让"能用"变成"稳定"）**：P1-1（位置外推扣自增量）、P1-4（字段语义核对）、P1-5（脉冲原子取走）、P1-6/P1-7（落盘 + stage 文案）。

**第 3 步（一天，清理债务）**：P1-2（字段导出改成 field_count 定界）、P2-1~P2-5（元数据层与缓存）、P2-7（删死代码）。这一步做完，`fields_*.txt` 才会真正可用，也才有资格谈"用 il2cpp 拿到全部权威偏移，彻底不依赖 dump"。

**第 4 步（可选）**：P2-6（节流）与性能热点。只有在第 3 步之后才值得做——现在优化的是错的路径。

**不建议现在做**：把移动加速改回"写 speed 字段"。v1 已论证过该字段每帧被重算，改回去只是把"恒失效"换成"偶尔生效"。

---

## 6. 本次核对依据（可复现）

| 结论 | 依据 |
|---|---|
| `0x18 = speedDownFactor`、`0x10 = speedUpFactor` | `il2cpp_out\dump.cs:7413-7420`（`PlayerController.MovementProperties`，TypeDefIndex 161） |
| `PlayerController` 内嵌四个子对象类 | `dump.cs:7410 / 7448 / 7468 / 7487` |
| `Il2CppClass` 布局：`fields@0x40`、`static_fields@0x5C`、`field_count@0xA8` | `il2cpp_out\il2cpp.h:38-61`（`Il2CppClass_1`）、`:99-106`（`Il2CppClass`）、`:63-97`（`Il2CppClass_2`） |
| `FieldInfo` = 20 字节 `{name,type,parent,offset@0xC,token@0x10}` | il2cpp 标准布局；与 `dump.cs` 里 `Offset: 0x2420B80 / RVA: 0x2433780` 的差值（`Offset - RVA = 0x1400`）一致，且与 `0xA8` 处 field_count 的取值自洽 |
| `move::Init` 零调用、`meta::Init` 零调用 | `Select-String` 全 src 扫描，仅命中定义行 |
| `DM_ENABLE_WRITE/PATCH` 零引用 | 同上 |
| `scan_` 路径非法转义 | `dm_cheat.cpp:796` 原文 |
| 配置只在退出落盘 | `SR_DMM.cpp` 内 `SaveConfigNow` 唯一调用点 L802 |
| 偏移表 35/35 可信 | v2 报告（真 Il2CppDumper 6.7.46 重跑） |

> 注意一处历史坑：`dump.cs` 里存在另一个同名类 `MovementProperties // TypeDefIndex: 11880`（`dump.cs:487741`，纯 float 类），**不能**拿它当参照。真正的在 `PlayerController.MovementProperties`（TypeDefIndex 161）。

---

## 7. 附：最小补丁（可直接落地）

```cpp
// ── P0-3  dm_cheat.cpp:796
_snprintf_s(fp, sizeof(fp), _TRUNCATE, "%s\\scan_%s.txt", OutDir(), kws[i]);

// ── P0-2  dm_cheat.cpp:1385
if (!BridgeInit()) {           // 布局/版本不一致：只观测，不写游戏内存
    diag::DLOGE("D010", "共享内存不匹配，本次只做只读诊断");
    g_readOnly = 1;            // 新增全局；ApplyFeatures 开头检查
}
// ApplyFeatures 开头加：if (g_readOnly) return;

// ── P0-1  dm_cheat.cpp:1453 附近（InitInst 成功后）
if (!ptrmode::Inst()) { ptrmode::InitInst(); Sleep(200); ... continue; }
if (g_instChanged) { move::Init(ptrmode::Inst()); move::Reset(); }  // 实例变化时重建

// ── P1-3  dm_diag.cpp:181（把临界区提前）
void Init(const char* tag) {
    if (!g_csInit) { InitializeCriticalSection(&g_cs); g_csInit = true; }
    if (g_overridePath[0]) { ...; return; }     // 原逻辑，删掉后面那句重复初始化
    ...

// ── P1-5  dm_cheat.cpp 新增，替换所有脉冲消费
static inline long TakeFlag(volatile long* p) { return InterlockedExchange(p, 0); }
if (TakeFlag(&g_shm->cmd.wantDumpBrms)) DumpBrms();
// SettingsThread 里同样的两条直接删除，统一由 Worker 消费

// ── P1-2  dm_ptr.cpp:448
const Comb combos[] = { {20,12}, {16,12}, {12,0}, {24,20} };   // 加正确组合在前
// 更稳的做法：先读 field_count = Rd(klass+0xA8)&0xFFFF，再按 stride 0x14 逐条验证 parent==klass

// ── P1-6  SR_DMM.cpp 主循环（ImGui::NewFrame 之后）
if (g_cfgDirty && GetTickCount() - g_cfgDirtyAt > 800) SaveConfigNow();

// ── P1-7  SR_DMM.cpp:559
switch (g_shm ? g_shm->stage : 0) {
    case 1: stage = "等待引擎"; break;
    case 2: stage = "模块异常"; break;
    case 3: stage = "密钥未就绪"; break;
    case 5: stage = "就绪"; break;
    case 9: stage = "版本不匹配"; break;
    default: stage = "启动";
}

// ── P1-1  dm_move.cpp（核心 6 行）
static float g_extra[3] = { 0,0,0 };
// Tick 里：先 cur[i] -= g_extra[i]; 再做增量计算；算完把新的 extra 存进 g_extra
```
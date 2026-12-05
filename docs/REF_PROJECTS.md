# 可借鉴的开源项目与采纳记录

> 整理日期：2026-12-04。每一项都标注「借鉴点 → 本项目落点」。

## 一、已采纳

| 项目 | 借鉴点 | 本项目落点 |
|---|---|---|
| **TsudaKageyu/minhook** | 成熟 x86 detour | `third_party/minhook`，由 `hook_engine` 后端 1 使用 |
| **cursey/SafetyHook** | C++23 detour、mid-function hook | 已 vendor；后端 2 预留（缺 Zydis 4.1，未启用） |
| **PixelMochiii/HardwareBPsHook** | Dr0-Dr3 + **挂起线程后改上下文** | `src/dll/dm_hwbp.cpp`（实验页 B 方案） |
| **sneakyevil/IL2CPP_Resolver** | `SystemTypeCache` 类缓存；`GameObject::Find`+`GetComponent` | `dm_il2cpp` 的 `g_clsCache` 与 `FindGameObject/GetComponentByName` |
| **KNSoft.SlimDetours** | 打补丁的**原子性**（挂起其它线程） | `dm_patch::SuspendAllOthers` |
| **vfsfitvnm/frida-il2cpp-bridge** | 按类名+方法名 invoke | `il2::InvokeByName` |

## 二、参考未采纳

| 项目 | 内容 | 未采纳原因 |
|---|---|---|
| **zzzmate/IL2CPP-DirectX-ImGui-Base** | IL2CPP + DX11 + ImGui 基座 | 我们是 D3D9 + 32 位，架构方向不同；只借鉴了「hook 与 resolver 分层」 |
| **LavaGang/MelonLoader**、**BepInEx** | Unity Mod 加载器 | 需要 il2cpp 运行期初始化钩子，与我们注入式 GUI 形态不符；借鉴其初始化时机判断 |
| **KNSoft.SlimDetours**（完整库） | 完整 Detours 兼容层 | 体积大；只借鉴原子补丁思路 |
| **gmh5225/awesome-game-security** | 安全/逆向资料索引 | 作为长期查阅索引，不直接引代码 |

## 三、awesome-game-security 的分类速查

该仓库按主题分类，对我们有用的几类：

- **Hooking**：MinHook / SafetyHook / SlimDetours / Detours / funchook / PolyHook
- **IL2CPP / Unity**：Il2CppDumper、frida-il2cpp-bridge、IL2CPP_Resolver、MelonLoader
- **Anti-Cheat / 反调试**：各类检测与对抗资料（阅读用于**理解检测面**，不做对抗实现）
- **Windows internals**：PE 解析、PEB、内核对象、ETW
- **Game hacking 基础**：内存读写、指针扫描、特征码

使用方式：遇到具体问题先按主题检索，再决定是否 vendor 单个组件。

## 四、结论：我们的技术栈定位

```
数据层（主力）  字段读写 → 已验证有效（移动/跳跃/商店冷却/射速探测）
调用层（次选）  InvokeByName 调游戏方法
Hook 层（兜底） hook_engine：MinHook(默认) / SafetyHook(待 Zydis) / RawDetour
补丁层（受限）  代码段 MEM_MAPPED + EXECUTE_READ，内核拒绝改页 → 暂不可行
```

## 六、改代码的四条可行路线（2026-12-04 调研）

> 背景：il2cpp 代码段实测为 `MEM_MAPPED + PAGE_EXECUTE_READ + SEC_NO_CHANGE`，
> 任何改字节的手段都被内核拒绝（`0xC0000045`）。因此改「指针」而非改「字节」。

| 路线 | 参考项目 | 关键点 | 本项目落点 |
|---|---|---|---|
| 1 MethodInfo 指针 | [pal-deng/MonoHook](https://github.com/pal-deng/MonoHook) | 改 `MethodInfo` 内的函数指针；proxy 调原函数 | `il2::HookMethodAnyPointer` |
| 2 vtable 槽 | [GlumityToolSuite2](https://deepwiki.com/Glumboi/GlumityToolSuite2/4.2-il2cppresolver-library)、[MDB](https://zaclin-git.github.io/MDB/api/hookmanager/) | 复制对象 vtable → 改 slot → 换指针 | `il2::HookVirtualSlot` |
| 3 硬件断点 | [HardwareBPsHook](https://github.com/PixelMochiii/HardwareBPsHook)、[veh-debugger](https://github.com/knewstimek/veh-debugger) | DR0-3 + VEH；新线程需 `ReArm` | `dm_hwbp` |
| 4 Delegate | [MDB HookManager](https://zaclin-git.github.io/MDB/api/hookmanager/) | `delegate+0x0C = method_ptr` | 未实现 |

### 重要区分

```
methodPointer          非虚调用（SubCoin / AddUsingTime）
virtualMethodPointer   虚调用（NotifyQTEResult / IsCanShowInMiniMap）
```

虚方法必须走 vtable（路线 2），只改 methodPointer 无效。

### 自动化工具

[LukeFZ/Il2CppInspectorRedux](https://github.com/LukeFZ/Il2CppInspectorRedux) 支持 metadata v31，
可自动生成字段偏移、方法 RVA 与 **vtable 布局**，替代当前手写偏移表。

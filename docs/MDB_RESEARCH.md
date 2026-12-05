# MDB 研究笔记（Managed Class Injection）

> 来源：github.com/Zaclin-GIT/MDB · zaclin-git.github.io/MDB
> 定位：世界首个「不需要 metadata.dat」的 IL2CPP modding 框架，用 C# 语法写 mod。
> 整理日期：2026-12-04

## 一、它由三层组成

```
MDB_Bridge.dll（C++ 原生，伪装成 version.dll）
  ├─ MinHook        钩子管理
  ├─ CLR Hosting    .NET Framework 4.7.2
  ├─ IL2CPP Bridge  直接调 il2cpp 导出函数
  ├─ Dear ImGui     DX11 / DX12
  └─ Version Proxy  转发 17 个 version.dll 导出

GameSDK.ModHost.dll（.NET，运行时生成）
  ├─ ModManager     mod 加载
  ├─ HookManager    特性驱动打补丁
  ├─ ClassInjector  伪造 MDBRunner
  ├─ Il2CppBridge   P/Invoke 封装
  └─ Deobfuscation  混淆名映射
```

## 二、核心技术点（按对我们的价值排序）

### 1. 托管类注入（Class Injection）

目的：IL2CPP 游戏没有托管运行时，无法 emit 类型；但 `Update/FixedUpdate/LateUpdate`
只在挂在激活 GameObject 上的 MonoBehaviour 子类上触发。所以要**手工伪造一整套 IL2CPP 元数据结构**：

```
伪造 Il2CppClass   （伪造成 MDB.Internal.MDBRunner : MonoBehaviour）
伪造 Il2CppImage / Il2CppAssembly
5 个 Il2CppMethodInfo（.ctor / Finalize / Update / FixedUpdate / LateUpdate）
伪造 vtable、类型层级、bitflags
→ GameObject + AddComponent 完成实例化
```

**关键细节：负 token 策略**（IL2CPP v29+ 必需）

```
// 不要伪造 TypeDefinition 指针 —— 内部会读 [image->codeGenModule + 0x14]
// 堆上伪造的 TypeDefinition 会让指针运算崩
long token = -2;                                  // Interlocked.Decrement 原子递减
Marshal.WriteIntPtr(newClass, 0x20, tokenAsPtr);  // byval_arg.data
Marshal.WriteIntPtr(newClass, 0x30, tokenAsPtr);  // this_arg.data
```

另一条经验：**不要 hook GetTypeInfo**。MDB 通过 XrefScanner 多级追链找
`GetTypeInfoFromTypeDefinitionIndex`，且必须选**叶子函数**（0 条出边）——
选错成非叶子节点会整体崩溃。

### 2. version.dll 代理注入

不注入进程（不用 CreateRemoteThread），而是**替换游戏目录的 version.dll**，
转发 17 个原导出，游戏加载时自然把我们的 DLL 载入。
优点：启动即生效、无注入时序问题、更隐蔽。

### 3. HookManager：特性驱动的声明式补丁

```csharp
[Hook("PlayerController.SubCoin")]
static void OnSubCoin(...) { }
```
比我们手写 `Install(rva,...)` 更可维护。

### 4. Deobfuscation 名称映射

把混淆类名映射回语义名。我们的 dump 里有 2,902 个混淆类名（如
`yuhsYuLIuBYIoBqILAQbgopibJWiAmivWmSvhmAe`），这类映射很有价值。

## 三、与我们项目的对照

| MDB 能力 | 我们现状 | 是否需要 |
|---|---|---|
| 类注入拿 Update 回调 | 已有主线程泵（D070 heartbeat mt/mainTid） | 暂不需要 |
| 负 token 策略 | 未实现 | 只在做类注入时需要 |
| version.dll 代理注入 | CreateRemoteThread + LoadLibrary | **可考虑**，解决时序/稳定性 |
| 声明式 HookManager | hook_engine 手写调用 | **值得借鉴** |
| Deobfuscation 映射 | 无 | 有价值，成本中等 |
| MinHook | 已 vendor（后端 1） | 已有 |

**重要澄清**：MDB 用 MinHook 打代码段是**可行的**，因为它的目标游戏没有
`SEC_NO_CHANGE`。我们这边 `GameAssembly` 代码段被锁死是**该游戏的特性**，
与 hook 库无关——不要把两者混为一谈。

## 四、结论与优先级

```
P1  声明式 hook 表：把现有 4 个 hook 收进一张表，统一安装/计数/卸载（低成本，立刻可做）
P2  Deobfuscation 映射：为常用类建 obfuscated -> 语义名 对照（提升可维护性）
P3  version.dll 代理注入：改动大（打包形态变化），但在解决注入时序上最彻底
P4  类注入 + 负 token：只有在需要 MonoBehaviour 帧回调时才做
```

## 五、风险

- CLR hosting 会引入 .NET 运行时，体积与检测面都上升；x86 还需要 x86 CLR
- version.dll 代理会改变发布形态（3 文件 → 目录替换），需谨慎
- 类注入涉及伪造元数据，一旦字段偏移写错就直接崩溃，必须逐字段验证
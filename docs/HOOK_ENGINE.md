# Hook 引擎（hook_engine）

## 为什么要有这一层

业务代码只调 `hookeng::Install(rva, hookFn, &tramp)`，不直接依赖任何 hook 库。
换后端只改 `src/dll/hook_engine.h` 里的 `DMM_HOOK_BACKEND`：

| 值 | 后端 | 依赖 | 状态 |
|---|---|---|---|
| 1 | MinHook | `third_party/minhook`（源码编译） | **默认，可用** |
| 2 | SafetyHook | safetyhook + **Zydis 4.1** | 未启用（缺 Zydis） |
| 3 | RawDetour | 无（`dm_patch::InstallDetourRaw`） | 可用 |

## 启用 SafetyHook 的步骤

1. 获取 Zydis 4.1.0：`git clone https://github.com/zyantific/zydis`，编译出 `Zydis.lib`
2. 编译 safetyhook 源码：`src/{allocator,easy,inline_hook,utility,os.windows}.cpp`；
   `mid_hook` 需要 MASM 汇编（`mid_hook.x86_32.asm`）
3. `build.bat` 增加这些源与 `Zydis.lib`
4. 把 `DMM_HOOK_BACKEND` 改为 2，并实现 `hook_engine.cpp` 里 `#elif DMM_HOOK_BACKEND == 2` 分支：
   ```cpp
   auto hook = safetyhook::InlineHook::create(target, hookFn);
   *tramp = hook.trampoline().address();
   ```

## 已知限制

- SafetyHook 需要 C++23：本工程已用 `/std:c++latest`。
- 若目标内存是 `MEM_MAPPED + PAGE_EXECUTE_READ`，任何基于写代码的 hook 都会失败
  （`0xC0000045`），此时只能走 `dm_hwbp`（硬件断点）或纯数据路径。

## 当前状态（2026-12-04 21:35 更新）

**后端已切到 SafetyHook（DMM_HOOK_BACKEND=2）并编译成功。**

已 vendor 并编译进 SR_DMM.dll：

| 组件 | 版本 | 来源 |
|---|---|---|
| Zycore | 1.5.2 | `D:\CC\zycore-c-1.5.2` → `zydis/dependencies/zycore` |
| Zydis | 4.1.1 | `D:\CC\zydis-4.1.1`（仅解码器，无需 Formatter/Encoder） |
| SafetyHook | master | `third_party/safetyhook` |

编译目录：`build/o_zyc`（Zycore）、`build/o_zyd`（Zydis）、`build/o_sh`（SafetyHook）。
三者必须分开输出，否则 `Allocator.obj`、`String.obj` 同名互相覆盖（踩过）。

DLL 体积由 318 KB 增至 768 KB（含 Zydis 指令表）。

### 切回 MinHook

改 `src/dll/hook_engine.h` 的 `DMM_HOOK_BACKEND` 为 1，重新构建即可。

### 说明

Zydis 只需 `Decoder.c / DecoderData.c / Register.c / Utils.c / Zydis.c / SharedData.c /
MetaInfo.c / Mnemonic.c / Segment.c / String.c`，**不需要 Formatter/Encoder**，
所以没编 `Formatter*.c` 与 `Encoder*.c`，体积和编译时间都省了一半。

## 六、声明式 hook 表（dm_hooktab，借鉴 MDB HookManager）

所有指针层 hook 集中到一张表，避免散落导致 id 冲突 / 重复安装 / 计数丢失。

```cpp
static hooktab::Def g_hooks[] = {
    { "UsableObject", "NotifyQTEResult", 3, stub, &tramp, &hits, "qte",     &slot },
    { "UsableObject", "AddUsingTime",    1, stub, &tramp, &hits, "usetime", nullptr },
    { "PlayerController", "SubCoin",     3, stub, &tramp, &hits, "subcoin", nullptr },
    { "UIInGameMiniMapItemBaseCtr", "IsCanShowInMiniMap", 1, stub, &tramp, &hits, "minivis", nullptr },
};
hooktab::Ensure(g_hooks, n, "qte", cmd.on[112]);
hooktab::LogCounters(g_hooks, n);      // 每 5 秒 D055 汇总
```

| 能力 | 说明 |
|---|---|
| `Ensure(defs,n,tag,on)` | 按 tag 幂等安装，失败只报一次 |
| `Disable(defs,n)` | 全部恢复（把指针写回 trampoline） |
| `LogCounters` | `D055 hook 命中 qte=12 usetime=1234 ...` |
| `slotOut` | 记录被替换的指针地址，供守护（`QtePtrWatch`）复查 |

命中计数是判断"无效"的第一依据：**0 = 游戏没调用该函数；N = 调用了但结果没变**。

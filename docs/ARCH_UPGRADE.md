# 架构升级评估（2026-12-04）

## 一、硬事实：目标进程是 32 位

| 文件 | PE Machine | 结论 |
|---|---|---|
| `dmmdzz.exe` | 0x14C | **x86** |
| `UnityPlayer.dll` | 0x14C | **x86** |

**任何注入到该进程的 DLL 必须是 x86。**
→ 「升级到 x64」在**注入器/内联 DLL** 上是不可行的：x64 DLL 无法加载进 x86 进程。

可行的 x64 使用范围（不影响注入）：
- 外部工具（dump 分析、偏移生成、日志分析）
- 独立的 64 位辅助进程（通过 IPC 与 32 位 DLL 通信）

## 二、DX11 值不值得做

关键事实：**当前 GUI 是独立窗口 + 自建 D3D9 设备**，不依赖游戏渲染器。
所以把绘制后端换成 DX11，只是"换个画布"，收益仅是观感/性能。

DX11 真正有价值的场景是 **游戏内 overlay（in-game overlay）**：

```
hook IDXGISwapChain::Present（在游戏进程内，x86）
  → 用游戏自己的 device/swapchain 渲染 ImGui
  → 无需 Alt-Tab，界面直接叠在游戏画面上
```

前提是游戏用 D3D11 渲染。Unity 现代 Windows 播放器默认 D3D11，
但**需运行期确认**——已在 DLL 启动时加检测：

```
D001 渲染器: d3d11=? dxgi=? d3d9=? d3d12=? vulkan=?
```

### 结论与建议

| 方案 | 结论 |
|---|---|
| 升 x64 | ❌ 不可行（目标进程 x86） |
| 换 DX11 画布（独立窗口） | ⚪ 可做但收益低 |
| **游戏内 D3D11 Present overlay（x86）** | ✅ 推荐，前提 D001 显示 d3d11=1 |
| 保持 D3D9 独立窗口 | ✅ 现状，稳定 |

## 三、NeverC / NeverD 评估

| 项目 | 是什么 | 对我们的可用性 |
|---|---|---|
| **NeverSight/NeverC** | AI 友好的 **C23 编译器**（LLVM），目标 **x86_64 / AArch64** | ❌ **不能用于本项目**：它只产出 64 位目标，我们要 x86 |
| **NeverSight/NeverD** | 二进制分析与反编译引擎（LLVM），支持 **i386** | ⚠️ 可作**静态分析工具**替代现有反汇编流程（WIP 阶段，暂不替换） |

补充：NeverC 的 `xorstr` / `strhash` 内置运行时思路值得借鉴（字符串混淆），但需自行实现 x86 版本。

## 四、Zydis / SafetyHook 现状

- Zydis 4.1.1 源码在 `D:\CC\zydis-4.1.1`，但 **`dependencies/zycore` 是空目录**（submodule 未拉取）
- Zydis 编译需要 **zycore-c 1.5.2**（`https://github.com/zyantific/zycore-c/archive/refs/tags/v1.5.2.tar.gz`）
- 因此 SafetyHook 后端（DMM_HOOK_BACKEND=2）暂不可用；`hook_engine` 已留好切换位

补齐后启用步骤见 [HOOK_ENGINE.md](HOOK_ENGINE.md)。

## 五、建议的升级路线（按性价比）

1. **补 zycore → 启用 SafetyHook 后端**（一次投入，hook 稳定性提升）
2. **D001 确认渲染器** → 若 d3d11=1，做游戏内 Present overlay（体验提升最大）
3. **NeverD 作为离线分析工具**（不进入运行时，安全）
4. x64 仅用于外部工具链

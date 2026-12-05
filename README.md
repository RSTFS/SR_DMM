# SR_DMM

> 32 位 Windows 上的 IL2CPP 游戏注入工具（GUI + DLL）。
> 本文只描述**当前代码实际做的事**；历史研究见 `docs/analysis/`。

## 1. 组成

```
SR_DMM.exe   GUI（Win32 + D3D9 + Dear ImGui）
SR_DMM.dll   注入体（写字段 / 调方法 / 指针 hook / 诊断）
license.lic  许可证（Ed25519 签名，可选指纹绑定）
SR_DMM.manifest  版本化元数据（缺失或版本不匹配时 DLL 只读）
```

GUI 与 DLL 通过**共享内存**通信：

```
Local\SR_DMM_SHM     DmmShared，DMM_SHM_VER = 19，magic = 0x4D524453
Local\SR_DMM_ATTACH_<pid>   注入握手事件（GUI 等待，DLL 置位）
```

## 2. 构建

```bat
build.bat        # 编译 + 签名（需 %USERPROFILE%\.srdmm\sign_key.txt）
test.bat         # 57 项离线断言，不需要游戏
verify.bat       # build + test
```

构建期门禁（任一失败即中断）：

```
[HOOK-RVA]  hook 目标不得命中共享桩
[WIRING]    GUI↔DLL 开关同步完整性
[OFFSETS]   与 dump.cs 对账 15 项（无 dump 则 SKIP）
[CRC]       签名后立即重新验签
```

工具链路径集中在 `tools/env.bat`（`DMM_VCVARS` / `DMM_IMGUI` / `DMM_DUMP` 可覆盖）。

## 3. 使用

```
1. GUI 选择游戏 exe → 初始化（挂起注入）
2. 进对局后功能才会写入（未进对局只读）
3. 功能页勾选；滑块右键可就地输入数值
```

写入策略：

```
仅偏离时写（默认）  每帧只读，被改回才补写 → 低信号
每帧强写            效果最强、信号最大
```

## 4. 功能（当前实现）

### 字段写入（已验证有效）

| 功能 | 目标 |
|---|---|
| 移动速度 | `MovementProperties.speed` 0x9C+0x08 |
| 跳跃初速 | `jumpVelocity` +0x28 |
| 跳跃间隔 | `jumpInterval` +0x38 |
| 加速倍率 | `speedUpFactor` +0x10 |
| 倒地速度 | `dyingMove` +0x40 |
| 商店冷却 | `ingameStoreColdDownSpeedUp` 0xA4+0x30 |
| 复活速度 | `rebornSpeed` 0xA4+0x2C |

### 指针层 hook（改写 MethodInfo 中的函数指针）

| 开关 | 方法 | 日志 |
|---|---|---|
| 完美出锁 | `UsableObject.NotifyQTEResult` | D053b/c/d |
| 交互 ×1.25 | `UsableObject.AddUsingTime` | D046b |
| 购物无消耗 | `PlayerController.SubCoin` | D049c |
| 小地图可见 | `IsCanShowInMiniMap` | D045m |

统一由 `src/dll/dm_hooktab.cpp` 的声明式表管理，命中计数见 `D055`。

### 数据 / 调用类

| 开关 | 实现 |
|---|---|
| 地图透视 | FogViewObject 静态表 + 直呼 `ShowMiniMapItemByConfig` |
| 屏蔽出锁 | `QTEProperties.triggerRate = 0` |
| 交互最短时间 | `m_TimeComsuption = m_MinUsingTimeLimit` |
| 武器射速 | 自动探测 `LevelProperties.m_AttackInterval` |

## 5. 已知边界

| 项 | 结论 |
|---|---|
| 改 `GameAssembly.dll` 代码段字节 | **不可能**：`MEM_MAPPED + SEC_NO_CHANGE`，连 `NtProtectVirtualMemory` 都返回 `0xC0000045` |
| 其它模块（UnityPlayer/d3d/dxgi/ws2_32） | 是 `MEM_IMAGE`，可改可 hook |
| 服务端权威字段 | 客户端改后结算不变，标记为「仅本地表现」 |

详见 [docs/DEAD_ENDS.md](docs/DEAD_ENDS.md)。

## 6. 日志

DLL 日志与 GUI 同目录（`SR_DMM.log`），追加写入，不截断。

关键行：

```
D000 构建时间 / hook 后端 / C++ 标准
D002 待命状态（未点开关时不装钩子、不读内存）
D020 il2cpp 导出数        D031f 类槽位按值命中
D055 hook 命中计数        D060 功能写入统计
D073 值域钳制            D091 GUI 断开清理
D092 未处理异常（模块+偏移）  D094 崩溃计数
```

完整对照见 [docs/LOG_CODES.md](docs/LOG_CODES.md)。

## 7. 文档

| 文件 | 内容 |
|---|---|
| [docs/FEATURE_VERIFY.md](docs/FEATURE_VERIFY.md) | 功能状态清单 |
| [docs/DEAD_ENDS.md](docs/DEAD_ENDS.md) | 已证伪方向与止损纪律 |
| [docs/HOOK_ENGINE.md](docs/HOOK_ENGINE.md) | hook 后端与声明式表 |
| [docs/REF_PROJECTS.md](docs/REF_PROJECTS.md) | 参考项目与采纳记录 |
| [docs/ARCH_UPGRADE.md](docs/ARCH_UPGRADE.md) | x64 / DX11 评估 |
| [docs/MDB_RESEARCH.md](docs/MDB_RESEARCH.md) | 托管类注入研究 |
| [docs/DEV_VSCODE.md](docs/DEV_VSCODE.md) | VS Code 与上传流程 |
| [docs/REVIEW_2026-12-05.md](docs/REVIEW_2026-12-05.md) | 全量审查与修复状态 |
| `docs/analysis/` | dump 分析（历史，含已证伪结论标注） |

## 8. 许可

本项目为专有软件，条款见 [LICENSE.md](LICENSE.md)；第三方组件许可见 [third_party/NOTICE.md](third_party/NOTICE.md)。
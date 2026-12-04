# 模块职责地图（2026-12）

> 目的：在未拆分大文件前，先明确"谁负责什么"，避免职责再次混入同一文件。

## 运行时（src/dll）

| 文件 | 职责 | 不应包含 |
|---|---|---|
| `dm_host.cpp` | 线程生命周期、主线程派发骨架、动作派发入口、退出钩子、反调试守卫调用 | 具体功能字段偏移、UI 文案 |
| `dm_feature.cpp` | 功能实现：开关解析、字段写入、对象枚举、自检写入 | 线程创建、钩子安装 |
| `dm_bridge.cpp` | 共享内存读写（BridgePoll / BridgePublish / 日志回传） | 业务判断 |
| `dm_mem.cpp` | 内存读写唯一出口（Read/Writable/Wr32/WrB/EncF/DecF） | 业务语义 |
| `dm_il2cpp.cpp` | IL2CPP 反射封装（类/方法/字段/调用） | 功能策略 |
| `dm_hook.cpp` | IAT 钩子安装与还原 | 业务逻辑 |
| `dm_discover.cpp` | 类槽位与实例发现 | 写入 |

## 核心（src/core）

| 文件 | 职责 |
|---|---|
| `dm_license.cpp` | 许可证解析、验签、到期、指纹、回拨检测 |
| `dm_crc.cpp` | 产物签名与代码段哈希校验 |
| `dm_guard.cpp` | 反调试、运行期自校验、开发令牌 |
| `dm_hwid.cpp` | 复合设备指纹 |
| `dm_ed25519.cpp` | Ed25519 实现封装 |
| `dm_diag.cpp` | 日志 |

## 共享（src/shared）

| 文件 | 职责 |
|---|---|
| `dm_shared.h` | 命令结构、容量契约（`DMM_MAX_ID`）、协议版本、布局哈希 |
| `dm_ui.h` | UI 描述表：开关/动作/页面/等级要求 |

## 后续拆分计划（未执行）

1. `dm_host.cpp` → `runtime_threads.cpp`（线程+钩子）、`action_dispatch.cpp`（动作）、`exit_hooks.cpp`（退出清理）
2. `dm_feature.cpp` → `features_vision.cpp`、`features_props.cpp`、`features_movement.cpp`
3. `SR_DMM.cpp` → `ui_status.cpp`、`ui_features.cpp`、`ui_config.cpp`

拆分前必须先建立：功能表 → 实现函数的显式注册表，避免靠改名重复接线。

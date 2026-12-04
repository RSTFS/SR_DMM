# 离线验证（LocalServer）

> 依据：`analysis/服务端分析.md`——客户端内置完整服务端逻辑，靠 `eAppMode` 切换。

## 事实

| 组件 | 作用 |
|---|---|
| `LocalServer.N.LocalServerMgr` | 本地服务端管理器，收 `DmmNet.CmdJoinRoom` |
| `LMNADataMgr.IsLocalServerMode` | 本地模式开关 |
| `eAppMode { Client, Server, Editing }` | 形态切换 |
| `eLogicCorePriority` 含 `ServerRoomCore` | 服务端房间核有独立优先级 |

## 用法（待验证）

1. 用训练营/自定义房间进入，观察日志是否出现 `LocalServerMgr` 初始化；
2. 若存在本地模式，则功能可在**无网络**条件下验证，避免污染真实账号；
3. 验证顺序：先跑 1~2 项（移动速度、开锁速度），看 `D060c 读回不符` 是否消失。

## 待确认

- 本地模式下 `AHashVerifyMgr` 是否仍上报（离线应当不上报）；
- 本地模式的阈值表是否与线上一致（可能不同，测出的"生效"不代表线上生效）。

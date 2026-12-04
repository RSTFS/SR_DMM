# SR_DMM 架构（最终）

## 运行结构

```
SR_DMM.exe (GUI)
  ├─ 注入器：CreateProcess(SUSPENDED) + CreateRemoteThread(LoadLibraryA)
  ├─ 共享内存：命令(on/val/actionId)/状态(self*/stage)/扫描(scanText)/自检(selfTest*)
  └─ 页面：状态 / 功能 / 实用功能 / 实用功能2 / 控制台 / 设置

SR_DMM.dll
  ├─ dm_host：DllMain / Worker / SettingsThread / 主线程钩子 / 退出钩子
  ├─ dm_feature：功能表(0..3) + 实用功能开关(100+) + 控制台动作(1000+)/调试(2000+)
  ├─ dm_discover / dm_mem / dm_ptr_state / dm_field：实例发现与读写
  ├─ dm_il2cpp：类/方法/字段/静态字段/FindObject(s)OfType/类扫描
  └─ dm_bridge：共享内存协议 + 日志环
```

## 关键数据

| 项 | 值 |
|---|---|
| PC 子对象 | Movement 0x9C / View 0xA0 / Battle 0xA4 / Talent 0xA8 |
| EncFloat | raw@+0 ^ keys[idx@+4]，8 字节步长 |
| 弹药 | 服务端 LMNEvent_RPCSetMagazine，客户端仅事件驱动 |
| QTE | UsableObject.QTEProperties triggerRate@0x8 / failedPenaltyTime@0x10 / failedDamage@0x18 |
| 任务 | PbkiRZ...（MonoBehaviour）：List@0x28，task{ID@0x8, pro@0x10, max@0x14}，UpdateProgress(id,pro) |
| 背包 | WgGLFGQ...（PC+0x1B4）：OnMagazineChanged 事件，无弹匣字段 |

## 状态约定

`ImplementedLevel(id)`：0 未实现（BlockedReason 给原因）/ 1 已接入待验证 / 2 已验证
`BlockedReason(id)`：需渲染层 / 需服务端同步 / 需物理层 / 无可用字段

## 日志码

见 docs/LOG_CODES.md；功能相关新增：D035 商店 / D036 射速 / D037 冷却 / D038 投掷 /
D039 QTE / D040a 开锁惩罚 / D041a 商店按钮 / D042 爬墙 / D043 透视 / D044a 任务 /
D045b 小地图 / D046 地图高亮 / D060v 写入自检 / D082 调试写 / D083 调试读。
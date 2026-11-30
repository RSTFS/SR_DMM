# SR_DMM 架构

## 分层

```
gui/          ImGui(D3D9) 界面：状态 / 功能 / 日志         SR_DMM.cpp
   |  共享内存（命令位 + 状态 + 事件）
shared/       单一数据源：功能表 / 偏移 / 协议            dm_shared.h
   |
dll/          薄内核：日志 · 阶段机 · 热键 · 导出          dm_cheat.cpp
   |
dll/          解析：模块 → 密钥环 → 类槽位 → 玩家对象     dm_ptr.cpp
```

## 单一数据源（关键约束）

功能只在 `dm_shared.h` 的 `DMM_FEATURES(X)` 里定义一次：

```c
#define DMM_FEATURES(X) \
    X(F_MOVE_FAST, "人物", "移动加速", "%", PC_OFF_MOVE, 0x08, 1, 100, 200, 150) \
    ...
```

字段含义：`id, 分组, 名称, 单位, 对象槽位, 字段偏移, 类型(0绝对值/1百分比), 下限, 上限, 默认值`

- DLL 侧展开成描述表（读写、限幅、默认值全部由表驱动）
- GUI 侧展开成控件表（自动分组、自动生成滑块范围）

新增功能 = 加一行；删除功能 = 删一行。任何一侧都不需要手写 switch。

## 偏移唯一来源

`PC_OFF_INST / PC_OFF_MOVE / PC_OFF_VIEW / PC_OFF_BATTLE / PC_OFF_TALENT / SF_OFF`
只在 `dm_shared.h` 定义，`dm_ptr.cpp` 通过常量引用。

## 配置持久化

`SR_DMM.ini`（与 exe 同目录）：

```ini
[features]
F0=1:150.0
F1=0:9.0
```

启动读取、勾选/拖动即写回。用 Win32 `GetPrivateProfileString/WritePrivateProfileString`，不引第三方库。

## 风控约束（写死在代码里）

- 写入 400ms 节流、变化 <0.5% 跳过、±2% 抖动、值域夹取
- 服务端权威字段（生命/金币/结算）不登记进表，从根上不可写
- 所有内存访问先 `Readable()`（VirtualQuery）判页可读，再 `__try` 兜底
- PEB 摘链默认关闭（模块列表不一致反而是特征）

## 失败处理

任何解析层失败都不退出线程，转定时重试并上报 `stage`：
`1 等待模块 → 2 解析模块 → 3 密钥环 → 4 玩家类 → 5 就绪`
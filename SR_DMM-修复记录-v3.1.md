# SR_DMM 修复记录 v3.1

依据：`SR_DMM-源码精读-v3.md` 第 4/5 节。本轮按"第 1 步 + 必要的连带修复"落地，已重编通过。

## 一、改了什么

| ID | 文件:位置 | 改动 | 为什么必须现在改 |
|---|---|---|---|
| P0-1 | `dm_cheat.cpp` Worker 循环（Inst 就绪后） | 实例变化时调用 `move::Init()` + `move::Reset()`；失败每 3s 重试、最多记 2 条日志 | 原代码从不调用 `Init`，`Ready()` 恒 false，"移动速度"功能 100% 无效 |
| P1-1 | `dm_move.cpp` `Tick()` / 新增 `g_extra[3]` | 每帧先扣掉上一帧自己外推的量再算位移；`g_last` 只存游戏真实位置 | 不扣会形成 `dx_n = v + (f-1)dx_{n-1}` 正反馈，150% 实际约 200%，200% 发散。**P0-1 接上后这条会真的生效，属连带必修** |
| P0-2 | `dm_cheat.cpp:1387` 附近 | `if (!BridgeInit()) { g_readOnly=1; 记 ERR }`；`ApplyFeatures` 与 `SettingsThread` 在只读模式下拒绝一切写操作 | 原来丢弃返回值，布局指纹/版本守卫白做 |
| P0-3 | `dm_cheat.cpp:796` | `"%s\scan_%s.txt"` → `"%s\\scan_%s.txt"` | `\s` 非法转义，文件落到 `buildscan_*.txt` |
| P1-3 | `dm_diag.cpp` `Init()` | 临界区初始化提到 override 分支之前；两条分支共用 | override 路径下 `Lock/Unlock` 空转，三线程写同一 `FILE*` |
| P1-5 | `dm_cheat.cpp` 新增 `TakeFlag()` | `wantDumpMeta/wantDumpBrms/wantDumpFields` 改为 `InterlockedExchange` 取走；SettingsThread 不再消费这两个 | 两线程可能同时执行同一导出，并发写同一文件导致截断 |
| P1-2 | `dm_ptr.cpp` `FindFieldsArray()` | 首选 `fields@0x40` + `field_count@0xA8` + 固定 stride `0x14`、offset `0x0C` 精确遍历，与引擎自报字段数一致才采用；兜底组合表补上正确的 `{20,12}` | 原组合表里没有 `{20,12}`，还把 token 当 offset 校验，导致字段导出只有 1 条 |
| P2-2 | `dm_ptr.cpp` `InitKeys()` | `maxIdx` 截断到数组长度，为 0 则放弃 | 防 `DecF` 按 idx 越界读密钥表 |
| P1-7 | `SR_DMM.cpp` 顶栏 | stage 改 switch：1 等待引擎 / 2 模块异常(红) / 3 密钥未就绪 / 5 就绪 / 9 版本不匹配(红) | 原 `>=5` 把 stage=9（指纹不一致）显示成"就绪" |
| P1-6 | `SR_DMM.cpp` 主循环 | 脏标记 800ms 去抖落盘；`SaveConfigNow` 守卫改为只看脏标记，退出时强制写一次 | 原实现只在 `WM_DESTROY` 落盘，强杀/崩溃丢全部设置 |
| P3-2 | `SR_DMM.cpp` `wWinMain` | 删掉重复的第二次 `LoadConfig()` | 读两遍 ini，无意义 |

## 二、构建结果

```
cl (VS, x86, /MT /O2 /utf-8)  →  build\SR_DMM.exe  776,192 B
                                 build\SR_DMM.dll  186,368 B
[OK] [OK]   无新增告警（原有 C4996/C4305 保持）
```

二进制校验：新日志串 `MOVE 已接入`、`布局/版本不匹配` 已存在于 DLL；坏格式串 `%sscan_` 已不存在。

## 三、进游戏要验的五条

| # | 操作 | 预期 |
|---|---|---|
| 1 | 开"移动速度"150% | 日志出现 `MOVE 已接入 Transform 位置驱动`；每 3s 的 `MOVE 倍率=150% 推进=是`；实际速度约 1.5 倍（**不再是 2 倍**），拉到 200% 不会瞬间飞图 |
| 2 | 点"扫描视野组件" | `build\scan_FogView.txt` 等文件出现在 **build 目录下**，不再是 `buildscan_*.txt` |
| 3 | 换 GUI/DLL 版本 | 顶栏红字"版本不匹配"，且功能开关点了也不写内存（日志提示只读模式） |
| 4 | 改设置后直接任务管理器结束 SR_DMM.exe | 重新打开，设置仍在（800ms 内落盘） |
| 5 | 连点"导出 BRMS" | 只产生一份文件，不再互相截断 |

## 四、还没动的（下一轮）

| ID | 内容 | 备注 |
|---|---|---|
| P1-4 | `F_SPEED_UP` 写 `0x18`（`speedDownFactor`）而不是 `0x10`（`speedUpFactor`） | 需实测确认游戏里哪个字段真的影响冲刺速度，不确定前不动 |
| P1-8 | `dm_meta` 半成品（`Init` 零调用、密钥环空壳、`ReadF` 返回垃圾） | 建议二选一：接通，或删掉对外暴露 |
| P2-1/3/4/5 | `dm_meta::Readable` 判据、`Props` 解耦、`Ready()` 门槛、`FindClass` 缓存 | 收益是稳定性和导出速度 |
| P2-6 | `ApplyFeatures` 60Hz 无节流 | 先观察第 1 条验证结果再决定是否降到 20Hz |
| P3 | 注释粘连、日志 `11` 文案、`g_autoStart` 死代码、`--auto` 隔离 | 顺手清理 |
# tools/ 说明（重要）

这里 **`legacy/` 下的 76 个 `.py` 全部是一次性补丁脚本**：它们用字符串替换直接改 `src/` 下的源码，**不是构建步骤，也没有幂等保护**。

## 规则

1. **不要再运行它们**。源码已经包含这些脚本产生的结果；重跑会插入重复代码或静默什么都不做。
2. 只作为"这段代码当初为什么这么改"的历史记录保留。
3. 真想复用某个思路，请读脚本里的替换对，手工改到源码，而不是执行脚本。

## 已知失效的脚本

| 脚本 | 失效原因 |
|---|---|
| `movewired.py` | 替换目标 `ptrmode::ForceInst(...) / 已锁定本地玩家` 在现行代码中已不存在 |
| 早期 `p0fix/p2fix/p28/fix9/fix10/repair/closeif*/nothrottle*/hoist*/pause*/shm*/mt*/layout/stage/sweep/local/fields/fieldapi/staticinst/runtimeobj/il2cpp_wire/sig/sigfix/autotest/autostart*/detach/attach/probe*/watch*/diag/bom/priv/akebi/brmsimp/brmsres/lifefix/speedres/offver/semantics/selftest/roselftest/pills/level/press/wnd/mtalive/cmd*` | 多数目标片段已被后续改动覆盖，仅部分仍能命中 |
| `dm_keys.lua` | Cheat Engine 侧脚本，与本工程构建无关 |

## 与文档的关系

维护流程见 `../docs/MAINTENANCE.md`；这些脚本的产出效果已在 `ARCH.md` 与源码中体现，不需要再执行。
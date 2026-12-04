# IL 与反汇编可信度说明（2026-12）

> 结论先行：**反汇编（GameAssembly.dll）可信；重建 IL 只部分可用。**

## 1. 产物核验（2026-12-03 实测）

| 文件 | 结果 |
|---|---|
| `Dump\dmmdzz_dump\il2cpp_out\dump.cs` | SHA256 与 MANIFEST 一致 |
| `Dump\dmmdzz_dump\artifacts\global-metadata.dat` | 一致 |
| `Dump\artifacts\hybridclr_il\` | 7 个 DLL / 55 MB，可加载 |

## 2. 重建 IL 的可用性（实测局限）

| 观测 | 现象 |
|---|---|
| 反编译 `PlayerController` | 仅约 11 KB，且 **无 speed 相关引用**（说明方法体不完整） |
| 查找 `EncFloat / EncInt / EncBool` | 三个类型在重建 DLL 中**查不到**（TypeDef 由 dump.cs 反推重建，struct 行缺失） |
| 部分方法体 | 报 `Unknown opcode 0xAF` / `ldarg out-of-bounds` |

→ 重建 IL 只能作为**局部参考**，且必须逐个方法确认是否完整；报错方法一律不采信。

## 3. 反汇编验证（可信路径）

用 `dmmdzz_dump/tools/rvadis.py` 直接反汇编 GameAssembly.dll：

### EncFloat.Dec @ RVA 0x2F011C0

```asm
cmp dword ptr [esi], 0        ; raw == 0 ?
jne  ...
cmp byte ptr [esi + 4], 0     ; keyIndex == 0 ?
jne  ...
fldz                          ; return 0f
...
mov  eax, [0x160bbe90]        ; KeyFactory class
mov  eax, [eax + 0x5c]        ; static_fields
mov  eax, [eax + 0xc]         ; s_IntXorKey (int[])
movzx ecx, byte [esi + 4]     ; keyIndex
cmp  ecx, [eax + 0xc]         ; 越界检查
jae  ...
mov  eax, [eax + ecx*4 + 0x10]; key = keys[keyIndex]
xor  eax, edi                 ; bits = key ^ raw
mov  [ebp + 8], eax
fld  dword [ebp + 8]          ; 按 float 解释
```

### EncFloat.Enc @ RVA 0x2F00B70

```asm
mov  bl, [esi + 4]            ; idx
inc  bl                       ; idx + 1
mov  [esi + 4], bl            ; 写回（随后对 MaxKeyIndex 取模）
```

## 4. 与 SR_DMM 实现的比对

| 行为 | 游戏 | 本项目 (dm_mem.cpp) | 一致性 |
|---|---|---|---|
| 解码 | `bits = raw ^ keys[idx]` | 同 | ✅ 一致 |
| 空值 | `raw==0 && idx==0 → 0f` | 同 | ✅ 一致 |
| 越界 | 抛异常 | 拒绝写入 | ✅ 安全等价 |
| 编码 | `idx=(idx+1)%max; raw=bits^keys[idx]` | 保留原 idx，`raw=bits^keys[idx]` | ⚠️ 等价但不同：因为 Dec 只认存储的 idx，读回值相同 |

**结论**：加密层没有系统性偏差，26 项功能的读写链路是正确的。

## 5. 后续只用反汇编验证的清单

1. 移动逻辑每帧如何读 `MovementProperties.speed`（解释 D060c 回退）
2. `TalentProperties.*` 是否被读条逻辑引用
3. `AntiCheatingSetting` 在客户端是否参与本地判定

## 6. 重建器能否补齐 EncFloat / struct 行（2026-12-03 结论）

**不能。**

| 事实现象 | 证据 |
|---|---|
| `EncFloat` 在 dump.cs 中确实存在 | `public struct EncFloat : IComparable<EncFloat>… // TypeDefIndex: 37468`（行 1,851,723） |
| 但它属于 **Image 122 `__Generated`** | 该行上方 `// Image 122: __Generated - 38170` |
| CDPH 只解包了 7 个程序集 | AThread / NThread / CommonLib / UniformSDK / LThread / Assembly-CSharp / Assembly-CSharp-firstpass |
| `__Generated` 不在其中 | 它随 GameAssembly 走 AOT，没有 IL |

因此：

- **补 TypeDef/struct 行不可能产出 EncFloat** —— 该类型不在任何已解包容器里；
- 对这类类型，唯一可信来源是**反汇编**（已在第 3 节验证过 Dec/Enc）；
- `repair_typedef.py` 的修复范围仅限于那 7 个程序集内部，无法跨界。

## 7. 方法头问题的性质

重建 DLL 里出现 `Unknown opcode 0xAF` / `ldarg out-of-bounds`，说明部分 MethodDef 的
RVA/MaxStack/参数表与真实方法头不一致。修复它需要逐方法校验方法头字节，
收益仅限于"能反编译该方法"，而同一信息用反汇编能更直接拿到，因此**优先级低**。

## 8. 交互类"先快后被钳制"的机制（2026-12-04 用户实测）

**现象**：开门 / 补给箱 / 救援 —— 开启后开始读条确实变快，但很快进度速度被限制在一个区间，之后又变慢。

**判断**：不是"每帧重算覆盖"，而是**进度增量被钳制**：

```
progress += clamp(baseSpeed * speedUpFactor * dt, minStep, maxStep)
```

倍率写再大，单帧增量也被 maxStep 卡住 → 表现为"先快后慢、落回区间"。

**结论**：靠提高 `TalentProperties.*SpeedUp` 只能获得有限收益，无法突破钳制。

**真正的解法（两条）**：

1. **直接推进度**：找到交互对象上的 progress 字段（本次 dump 未定位到明确字段，
   `UsableObject` 的进度可能存放在 `InGameInteraction` 或 `UICooldownBar` 侧），
   每帧写成接近 1.0，绕过增量钳制。
2. **直接调用完成回调**：dump 里有现成入口
   ```csharp
   public class PoliceObject : ...
       protected override void OnUseComplete(int entityId) { }
   public class ThiefObject : ...
       protected override void OnUseComplete(int entityId) { }
   ```
   调用它等于"这次交互已完成"，走游戏自己的结算逻辑。

**风险**：方案 2 若服务端也校验交互时长，可能被判异常；建议先小范围测试。

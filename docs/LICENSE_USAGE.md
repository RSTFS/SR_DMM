# 本地凭证：使用与分发

## 当前能力

| 能力 | 状态 |
|---|---|
| 到期检查（含 3 天回拨检测） | ✅ 已生效 |
| 机器指纹（CPUID + C 盘卷序列号 → SHA-256 前 6 字节） | ✅ 已实现 |
| DPAPI 缓存（`license.cache`，换机器解不开） | ✅ 已生效 |
| 签名校验（`sig=`） | ⏳ 预留字段，未强制（P1 待做） |

## 一、许可证文件

`license.lic` 与 `SR_DMM.exe` 同目录，纯文本：

```
sub=客户A
exp=2027-06-01
feat=0x3
hw=A1B2C3D4E5F6
sig=
```

| 字段 | 含义 | 必填 |
|---|---|---|
| `sub` | 客户名（显示用） | 否 |
| `exp` | 到期日 `YYYY-MM-DD` | **是** |
| `feat` | 功能位（后续接功能表） | 否 |
| `hw` | 绑定的机器指纹 | 否（P1 后强制） |
| `sig` | 签名（P1 后由私钥生成） | 否 |

## 二、怎么生成

```bash
python tools\keygen.py --sub 客户A --days 30
# 或指定日期
python tools\keygen.py --sub 客户B --exp 2027-06-01 --feat 0x3
```

把生成的 `license.lic` 放到 `SR_DMM.exe` 同目录。

## 三、怎么验证生效

1. 启动 `SR_DMM.exe`；
2. 状态页「连接」分区应显示：`授权 ● 已授权`；
3. 日志出现：

```
license: 已授权 (ok) exp=2027-06-01
```

4. 同目录生成 `license.cache`（DPAPI 加密，普通记事本打不开）。

删除 `license.lic` 后仍能运行 —— 说明缓存生效（设计如此）；把 `license.cache` 拷到别的机器打不开 → 需重新验证许可证。

## 四、怎么分发

```
发布包.zip
  ├─ SR_DMM.exe
  ├─ SR_DMM.dll
  └─ license.lic        ← 每客户一份（不同 exp / sub）
```

步骤：

1. 每个客户单独生成 `license.lic`（不同 `sub`、不同 `exp`）；
2. 打包时**不要**带 `license.cache`（那是客户端自己生成的，带过去反而无效）；
3. 客户解压后直接运行 `SR_DMM.exe`。

## 五、后续（P1）

接签名后，流程变成：

```
keygen.py（持私钥）→ 生成 license.lic（含 sig）
客户端 → 用内置公钥验签 → 验到期 → 比指纹 → 写 DPAPI 缓存
```

公钥会拆段存放，改一个字节即验签失败。届时 `hw` 字段变为必填，一码一机。
## 2026-12 现状修正

- 客户端已强制验签：缺 pk=/sig= 直接判损坏。
- license.cache 不再提供续用，仅记录上次运行日用于回拨检测。
- 绑定模式只剩 specified / none，auto 已删除。
- 私钥位于 %USERPROFILE%/.srdmm/sign_key.txt，不在工程内。

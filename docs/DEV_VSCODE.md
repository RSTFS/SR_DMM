# 用 VS Code 开发 & 上传 GitHub

## 一、用 VS Code 打开

```
code D:\RS_TFS\AA\SR_DMM
```

推荐插件（打开时会提示安装）：`ms-vscode.cpptools`。

工程已带 `.vscode/`：

| 文件 | 作用 |
|---|---|
| `c_cpp_properties.json` | IntelliSense：C++20、MSVC x86、包含 `src/**`、`third_party/minhook/include`、ImGui 路径 |
| `tasks.json` | `Ctrl+Shift+B` 直接跑 `build.bat`；另有 test / deploy |
| `settings.json` | UTF-8、搜索排除 build 与第三方 |
| `extensions.json` | 推荐插件 |

### 常用任务（Ctrl+Shift+P → Run Task）

| 任务 | 实际命令 |
|---|---|
| **build**（默认） | `build.bat` |
| test | `test.bat`（57 条断言） |
| deploy D:\CC | 复制 exe/dll 到运行目录 |
| build + test + deploy | 依次执行 |

### 路径不在默认位置？

`tools/env.bat` 里三个变量可改，也可用环境变量覆盖：

```bat
set DMM_VCVARS=D:\path\VC\Auxiliary\Build\vcvars32.bat
set DMM_IMGUI=D:\path\imgui-1.93.1
set DMM_DUMP=D:\path\Dump\dmmdzz_dump
```

改完记得同步 `.vscode/c_cpp_properties.json` 里的 `includePath`。

## 二、上传到 GitHub

仓库已初始化（master，29 次提交），尚无远端。

### 1. 确认不会上传的东西

`.gitignore` 已排除：

- `build/`、`dist/`、`*.obj/*.pdb/*.lib/*.exp`
- `third_party/il2cppdumper/**/bin|obj|out`（构建产物与 dump 输出，447 MB）
- `*.log`、`il2cpp_meta_*.dat`、`scan_*.txt` 等运行产物
- **许可证与私钥**：`license.lic`、`sign_key.txt`（私钥只在 `%USERPROFILE%\.srdmm\`，从不入库）

入库前自查：

```bash
git status --porcelain | wc -l          # 待提交文件数
git add -A -n | grep -iE 'license\.lic|sign_key'   # 应为空
```

### 2. 建远端并推送

```bash
# 方式 A：GitHub CLI（推荐）
gh repo create SR_DMM --private --source . --push

# 方式 B：先在网页建空仓库，再
git remote add origin https://github.com/<你的用户名>/SR_DMM.git
git branch -M main
git push -u origin main
```

> 建议先建 **private** 仓库；确认没有敏感内容后再决定是否公开。

### 3. 推送前提交

```bash
git add -A
git commit -m "feat: C++20 + MinHook 源码集成 + 小地图四路线 + 交互 hook"
git push -u origin main
```

## 三、仓库结构速览

```
src/
  core/     CRC、许可证、硬件指纹、Ed25519、诊断
  dll/      注入体：字段读写、特征表、hook、补丁、il2cpp 封装
  gui/      ImGui 界面（D3D9）
  shared/   协议与特征表（GUI 与 DLL 共享）
third_party/  minhook（源码编译）、safetyhook/il2cppdumper/frida（参考）
docs/         设计与验证文档
tools/        env.bat / sign.exe / 构建辅助
```

## 四、注意事项

- `build.bat` 会调用 `tools/sign.exe` 用**本机私钥**签名；没私钥的机器构建会失败（这是设计如此）
- 不要把 `%USERPROFILE%\.srdmm\sign_key.txt` 复制进仓库
- `docs/dump分析报告.md` 与 `Dump/` 目录属于分析资料，未纳入本仓库

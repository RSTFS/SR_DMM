# third_party 说明

本目录存放第三方依赖，均在构建/分析时按需使用。

| 目录 | 来源 | 用途 | 当前状态 |
|---|---|---|---|
| `minhook` | TsudaKageyu/minhook (master) | x86 inline detour | **已接入构建**：`build.bat` 直接编译 `src/*.c`，供 `dm_patch::InstallDetour` 使用 |
| `minhook134` | minhook 1.3.4 发布包 | 同上（旧版备份） | 未使用 |
| `safetyhook` | cursey/safetyhook | C++23 hook 库（支持 mid-function hook） | 解包备用，**未编译**：需要 /std:c++latest，与当前 C++17 工程不兼容 |
| `il2cppdumper` | Perfare/Il2CppDumper | 从 GameAssembly + global-metadata 生成 dump.cs / DummyDll | 解包备用（现有 dump 已由它产出） |
| `frida-il2cpp-bridge` | vfsfitvnm | 运行期调用 il2cpp 方法的 JS 层 | 解包参考，不参与 C++ 构建 |

## MinHook 接入细节

```
third_party/minhook/include/MinHook.h   ← 唯一头文件
third_party/minhook/src/{buffer,hook,trampoline}.c + src/hde/hde{32,64}.c
```

`build.bat` 里以 `/W0 /MT /O2` 编译，链接进 `SR_DMM.dll`；
`dm_patch.cpp` 使用 `MH_Initialize / MH_CreateHook / MH_EnableHook`。

## 为什么不用 safetyhook

- 需要 C++23（`std::expected`、concepts 等），工程当前 `/std:c++17`
- 我们的 hook 目标都是函数入口，MinHook 足够
- 若将来需要 mid-function hook 再单独引入并升级标准

# third_party 许可与归属

| 目录 | 项目 | 许可 | 用途 |
|---|---|---|---|
| `minhook` | TsudaKageyu/minhook | MIT | x86 inline detour（源码编译进 SR_DMM.dll） |
| `minhook134` | minhook 1.3.4 发布包 | MIT | 旧版本备份，未参与构建 |
| `safetyhook` | cursey/safetyhook | MIT | 参考，未编译（需要 C++23） |
| `il2cppdumper` | Perfare/Il2CppDumper | MIT | 从 GameAssembly + global-metadata 生成 dump.cs |
| `frida-il2cpp-bridge` | vfsfitvnm/frida-il2cpp-bridge | MIT | 参考其方法调用思路，不参与 C++ 构建 |

## 约定

- 上游源码整包 vendored，未做功能性修改；本地改动仅限构建接线。
- 升级第三方时同步更新本文件与各目录内的 LICENSE 原件。
- 本项目自有代码为专有许可（见根目录 `LICENSE.md`），与第三方许可互不影响。

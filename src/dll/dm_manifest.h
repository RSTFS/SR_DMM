#pragma once
// dm_manifest.h —— 版本化元数据（审查建议 M4）
//
// 解决问题：游戏更新后旧偏移被用到新版本，轻则功能失效，重则写崩。
//
// 做法：每个游戏构建对应一份 Manifest文件，记录游戏标识与字段/方法偏移。
// 运行时比对标识：
//   不匹配 → 只读（不写、不 hook），并报 D081
//   文件缺失 → 只读
//   字段缺失 → 仅禁用依赖它的功能
#include <stdint.h>

namespace manifest {

enum State {
    M_NONE = 0,        // 未找到文件
    M_OK = 1,          // 解析成功且标识匹配
    M_MISMATCH = 2,    // 标识不匹配（游戏已更新）
    M_PARSE_ERROR = 3  // 格式错误
};

// GameAssembly 标识：从 PE 头取，廉价且足以区分构建
struct Identity {
    uint32_t sizeOfImage;
    uint32_t timeDateStamp;
    uint32_t checksum;
};

// 加载与解析；返回解析状态（不含标识比对）
State Load(const char* path);
// 与实际 GameAssembly 标识比对，并更新内部状态
State Check(const Identity& id);

State Current();
const char* StateName(State s);
const char* GameVersion();
const char* GeneratedAt();

// 字段/方法查表；ok 为 false 表示本版本未提供
uint32_t FieldOffset(const char* key, bool* ok);
uint32_t MethodRva(const char* key, bool* ok);
int      FieldCount();
int      MethodCount();

} // namespace manifest

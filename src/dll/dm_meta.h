#pragma once
#include <windows.h>

// 元数据驱动的对象访问层：槽位(子对象)与字段(偏移)全部从 il2cpp 现查，
// 不再写死任何偏移。任何一步失败都返回 0，调用方据此降级。
namespace meta {

bool  Init(bool deep = false);    // 初始化 il2cpp 与目标类（deep=true 才做堆扫描找实例）
bool  Ready();

DWORD Self();                      // 本地玩家 PlayerController 实例
bool  ValidSelf();

// 按"字段类型==类名"找到子对象槽位偏移（如 PlayerController 里类型为 MovementProperties 的字段）
DWORD SlotOffset(const char* typeName);

// 在指定槽位的对象里，按字段名/类型找偏移
DWORD FieldOffset(const char* className, const char* nameSubstr, const char* typeName);

float ReadF(DWORD obj, DWORD off);          // 自动识别明文/加密浮点
bool  WriteF(DWORD obj, DWORD off, float v);

int   DumpFields(const char* className, const char* outPath);   // 导出 名称/类型/偏移
}

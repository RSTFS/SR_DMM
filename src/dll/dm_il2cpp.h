#pragma once
#include <windows.h>

namespace il2 {
// 解析 GameAssembly 导出；返回可用数量（满分 8）
int  Init();
bool Ready();

// 按 (命名空间, 类名) 在全部程序集里找类；ns 可为 nullptr
void* FindClass(const char* ns, const char* name);
// 在类里按方法名 + 参数个数找方法；argc<0 表示不校验参数个数
void* FindMethod(void* klass, const char* name, int argc);
// 调用方法（instance 为 nullptr 表示静态方法）；返回返回值指针，异常返回 nullptr
void* ObjectNew(void* klass);
// 按类名取已存在的组件实例（主线程）
void* FindObjectOfType(const char* className);
void* FindObjectsOfType(const char* className);   // 全部实例数组
int   ScanClassesByKeyword(const char* kw, char* out, int cap);
int   DumpInstanceFields(void* klass, char* out, int cap);
bool  StaticGet(void* field, void* out);   // 读静态字段
void* ObjectClass(void* obj);
void* Invoke(void* method, void* instance, void** params, char* err, int errCap);
void* InvokeByName(const char* cls, const char* method, int argc, void** params, void* instance);

// 诊断：列出某类的全部方法名（最多 max 个）
int  ListMethods(void* klass, char* out, int cap, int max);
// 导出完整签名（静态? 返回类型 方法名(参数类型 参数名...)）到文件
int  DumpMethodsFull(void* klass, const char* outPath);
// 用 il2cpp_field_get_offset 直接拿到每个字段的真实偏移（不需要猜、不需要实例）
int  DumpFieldsFull(void* klass, const char* outPath);
bool NextField(void* klass, void** iter, void** outField);
const char* FieldName(void* field);
const char* FieldTypeName(void* field);
size_t      FieldOffsetRaw(void* field);
// 统计「N 个 float 参数 + void 返回」的候选（SetXxx 类）
int  FindFloatSetters(void* klass, char* out, int cap);
const char* ClassName(void* klass);
}

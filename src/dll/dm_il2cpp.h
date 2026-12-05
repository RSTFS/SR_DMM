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
void* FindObjectsOfTypeAll(const char* className);  // 含未激活对象
void* FindGameObject(const char* name);                  // GameObject.Find（第三条枚举路径）
void* GetComponentByName(void* go, const char* className);
// 构造托管对象（审查 R-13：IL2CPP 要求 String/Type 是托管对象，不是 C 指针）
void* NewManagedString(const char* utf8);   // il2cpp_string_new
void* ManagedTypeOf(void* klass);           // il2cpp_class_get_type
// 直接拿 MethodInfo 并把 methodPointer 换成我们的函数
// 不碰代码段，只改 il2cpp 元数据（可写堆）
void* HookMethodPointer(const char* cls, const char* method, int argc, void* newFn, void** orig);
// 诊断：列出 MethodInfo 前几个指针与页属性
void  DumpMethodInfo(const char* cls, const char* method, int argc);
// 扫 MethodInfo 前 0x20 字节，把指向代码段的指针换成 newFn（兼容 methodPointer / virtualMethodPointer）
void* HookMethodAnyPointer(const char* cls, const char* method, int argc, void* newFn, void** orig);
int   CountHookSlots();     // 已替换的指针总数
int   RestoreHookSlots();   // 全量还原（按登记簿）
// 对象级 vtable 替换：把 obj 的虚表复制一份，改第 slot 项
bool  HookVirtualSlot(void* obj, int slot, void* newFn, void** orig);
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

// dm_il2cpp.cpp - il2cpp 运行时 API 封装（用于"调方法"而非"写字段"）
#include "dm_il2cpp.h"
#include "dm_patch.h"
#include "dm_journal.h"
#include "../core/dm_diag.h"
#include <stdio.h>
#include <string.h>

namespace il2 {

static int g_hitLog = 0;   // 命中类日志上限，避免每帧刷屏

typedef void* (*fn_domain_get)();
typedef const void* (*fn_get_assemblies)(const void* domain, size_t* count);
typedef void* (*fn_assembly_get_image)(const void* assembly);
typedef void* (*fn_class_from_name)(const void* image, const char* ns, const char* name);
typedef void* (*fn_class_get_methods)(void* klass, void** iter);
typedef const char* (*fn_method_get_name)(const void* method);
typedef int (*fn_method_get_param_count)(const void* method);
typedef void* (*fn_runtime_invoke)(const void* method, void* obj, void** params, void** exc);
typedef void* (*fn_thread_attach)(void* domain);
typedef const char* (*fn_class_get_name)(void* klass);
typedef const char* (*fn_image_get_name)(void* image);
typedef const void* (*fn_method_return_type)(const void* method);
typedef const void* (*fn_method_get_param)(const void* method, int index);
typedef const char* (*fn_param_get_name)(const void* method, int index);
typedef int         (*fn_method_is_static)(const void* method);
typedef char*       (*fn_type_get_name)(const void* type);
typedef void*       (*fn_object_new)(void* klass);
typedef void*       (*fn_object_class)(void* obj);
typedef void*       (*fn_class_get_fields)(void* klass, void** iter);
typedef const char* (*fn_field_get_name)(void* field);
typedef size_t      (*fn_field_get_offset)(void* field);
typedef const void* (*fn_field_get_type)(void* field);

static fn_domain_get            p_domain = nullptr;
static fn_get_assemblies        p_asm = nullptr;
static fn_assembly_get_image    p_img = nullptr;
typedef size_t (*fn_img_class_count)(const void* image);
typedef void*  (*fn_img_get_class)(const void* image, size_t index);
static fn_img_class_count p_imgcnt = nullptr;
static fn_img_get_class   p_imgcls = nullptr;
static fn_class_from_name       p_cfn = nullptr;
static fn_class_get_methods     p_methods = nullptr;
static fn_method_get_name       p_mname = nullptr;
static fn_method_get_param_count p_argc = nullptr;
static fn_runtime_invoke        p_invoke = nullptr;
static fn_thread_attach         p_attach = nullptr;
static fn_class_get_name        p_cname = nullptr;
static fn_image_get_name        p_iname = nullptr;
static fn_method_return_type    p_rtype = nullptr;
static fn_method_get_param      p_mparam = nullptr;
static fn_param_get_name        p_pname = nullptr;
static fn_method_is_static      p_static = nullptr;
static fn_type_get_name         p_tname = nullptr;
static fn_object_new            p_new   = nullptr;
static fn_object_class          p_oclass = nullptr;
static fn_class_get_fields      p_fields = nullptr;
static fn_field_get_name        p_fname = nullptr;
static fn_field_get_offset      p_foff = nullptr;
static fn_field_get_type        p_ftype = nullptr;

static void EnsureAttached() {
    static DWORD s_lastTid = 0;
    DWORD tid = GetCurrentThreadId();
    if (tid == s_lastTid) return;
    if (!p_domain || !p_attach) return;
    __try {
        void* d = p_domain();
        if (d) { p_attach(d); s_lastTid = tid; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static int g_ok = 0;

int Init() {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return 0;
    struct { const char* name; void** slot; } tab[] = {
        { "il2cpp_domain_get",                    (void**)&p_domain  },
        { "il2cpp_domain_get_assemblies",         (void**)&p_asm     },
        { "il2cpp_assembly_get_image",            (void**)&p_img     },
        { "il2cpp_class_from_name",               (void**)&p_cfn     },
        { "il2cpp_class_get_methods",             (void**)&p_methods },
        { "il2cpp_method_get_name",               (void**)&p_mname   },
        { "il2cpp_method_get_param_count",        (void**)&p_argc    },
        { "il2cpp_runtime_invoke",                (void**)&p_invoke  },
        { "il2cpp_thread_attach",                 (void**)&p_attach  },
        { "il2cpp_class_get_name",                (void**)&p_cname   },
        { "il2cpp_image_get_name",                (void**)&p_iname   },
        { "il2cpp_method_get_return_type",        (void**)&p_rtype   },
        { "il2cpp_method_get_param",              (void**)&p_mparam  },
        { "il2cpp_method_get_param_name",         (void**)&p_pname   },
        { "il2cpp_method_is_static",              (void**)&p_static  },
        { "il2cpp_type_get_name",                 (void**)&p_tname   },
        { "il2cpp_object_new",                    (void**)&p_new     },
        { "il2cpp_object_get_class",              (void**)&p_oclass  },
        { "il2cpp_class_get_fields",               (void**)&p_fields  },
        { "il2cpp_field_get_name",                 (void**)&p_fname   },
        { "il2cpp_field_get_offset",               (void**)&p_foff    },
        { "il2cpp_field_get_type",                 (void**)&p_ftype   },
        { "il2cpp_image_get_class_count",          (void**)&p_imgcnt  },
        { "il2cpp_image_get_class",                (void**)&p_imgcls  },
    };
    g_ok = 0;
    for (int i = 0; i < (int)(sizeof(tab)/sizeof(tab[0])); ++i) {
        *tab[i].slot = (void*)GetProcAddress(ga, tab[i].name);
        if (*tab[i].slot) ++g_ok;
    }
    const int kApiTotal = (int)(sizeof(tab) / sizeof(tab[0]));
    diag::DLOGI("D021b", "il2cpp API 解析 %d/%d", g_ok, kApiTotal);
    // 从非托管线程调用前必须 attach，否则必崩
    if (p_domain && p_attach) {
        __try { void* d = p_domain(); if (d) p_attach(d); }
        __except (EXCEPTION_EXECUTE_HANDLER) { diag::DLOGE("D040t", "thread_attach 异常"); return 0; }
    }
    return g_ok;
}

bool Ready() { return p_cfn && p_methods && p_invoke && g_ok >= 8; }

static const char* kNsFallback[] = { "", "UnityEngine", "System", "System.Collections.Generic" };

static void* FindClassRaw(const char* ns, const char* name) {
    if (!p_domain || !p_asm || !p_img || !p_cfn) return nullptr;
    size_t n = 0;
    const void* asms = p_asm(p_domain(), &n);
    if (!asms) return nullptr;
    for (size_t i = 0; i < n; ++i) {
        const void* a = ((const void**)asms)[i];
        if (!a) continue;
        void* img = p_img(a);
        if (!img) continue;
        __try {
            void* k = p_cfn(img, ns, name);
            if (k) {
                if (p_iname && g_hitLog < 40) { ++g_hitLog; }   // D022c 已静音
                return k;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    // 命名空间不对时逐个回退再试（Transform 等 Unity 类常见此情况）
    for (int k = 0; k < (int)(sizeof(kNsFallback) / sizeof(kNsFallback[0])); ++k) {
        if (ns && strcmp(ns, kNsFallback[k]) == 0) continue;
        for (size_t i = 0; i < n; ++i) {
            void* img = p_img(((const void**)asms)[i]);
            if (!img) continue;
            __try {
                void* kk = p_cfn(img, kNsFallback[k], name);
                if (kk) { if (g_hitLog < 60) { ++g_hitLog; diag::DLOGI("D022d", "命中类 %s 于命名空间 [%s]", name, kNsFallback[k]); } return kk; }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
    }
    return nullptr;
}

void* FindMethod(void* klass, const char* name, int argc) {
    if (!klass || !p_methods || !p_mname) return nullptr;
    void* iter = nullptr;
    __try {
        for (;;) {
            void* m = p_methods(klass, &iter);
            if (!m) break;
            const char* mn = p_mname(m);
            if (!mn || strcmp(mn, name) != 0) continue;
            if (argc >= 0 && p_argc && p_argc(m) != argc) continue;
            return m;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return nullptr;
}

void* ObjectClass(void* obj) {
    if (!obj || !p_oclass) return nullptr;
    void* k = nullptr;
    __try { k = p_oclass(obj); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return k;
}

void* ObjectNew(void* klass) {
    if (!klass || !p_new) return nullptr;
    void* o = nullptr;
    __try { o = p_new(klass); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return o;
}

void* Invoke(void* method, void* instance, void** params, char* err, int errCap) {
    EnsureAttached();
    if (err && errCap) err[0] = 0;
    if (!method || !p_invoke) { if (err) _snprintf_s(err, errCap, _TRUNCATE, "方法或 invoke 为空"); return nullptr; }
    void* exc = nullptr;
    void* ret = nullptr;
    __try {
        ret = p_invoke(method, instance, params, &exc);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (err) _snprintf_s(err, errCap, _TRUNCATE, "调用异常 0x%08X", GetExceptionCode());
        return nullptr;
    }
    if (exc) { if (err) _snprintf_s(err, errCap, _TRUNCATE, "托管异常"); return nullptr; }
    return ret;
}

const char* ClassName(void* klass) {
    if (!klass || !p_cname) return "?";
    const char* s = nullptr;
    __try { s = p_cname(klass); } __except (EXCEPTION_EXECUTE_HANDLER) { return "?"; }
    return s ? s : "?";
}

int ListMethods(void* klass, char* out, int cap, int max) {
    if (!klass || !p_methods || !p_mname || !out) return 0;
    int n = 0, w = 0;
    void* iter = nullptr;
    __try {
        for (;;) {
            void* m = p_methods(klass, &iter);
            if (!m || n >= max) break;
            const char* mn = p_mname(m);
            if (!mn) continue;
            int argc = p_argc ? p_argc(m) : -1;
            w += _snprintf_s(out + w, cap - w, _TRUNCATE, "%s/%d  ", mn, argc);
            if (w >= cap - 64) break;
            ++n;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return n;
}


// 类型名（il2cpp_type_get_name 返回的字符串可能是内部缓冲区，立刻拷贝）
static void TypeName(const void* type, char* out, int cap) {
    out[0] = 0;
    if (!type || !p_tname) return;
    __try {
        char* s = p_tname(type);
        if (s) { strncpy_s(out, cap, s, _TRUNCATE); }
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
}

int DumpMethodsFull(void* klass, const char* outPath) {
    if (!klass || !p_methods || !p_mname) return 0;
    FILE* f = nullptr;
    if (fopen_s(&f, outPath, "w") != 0 || !f) return 0;
    fprintf(f, "# class=%s\n# 静态? | 返回类型 | 方法名(参数类型 参数名, ...)\n", ClassName(klass));

    int n = 0;
    void* iter = nullptr;
    __try {
        for (;;) {
            void* m = p_methods(klass, &iter);
            if (!m) break;
            const char* mn = p_mname(m);
            if (!mn) continue;
            int st = p_static ? p_static(m) : 0;
            int argc = p_argc ? p_argc(m) : 0;
            char rt[96]; TypeName(p_rtype ? p_rtype(m) : nullptr, rt, sizeof(rt));

            fprintf(f, "%s | %s | %s(", st ? "static" : "inst  ", rt[0] ? rt : "?", mn);
            for (int i = 0; i < argc; ++i) {
                char pt[96]; TypeName(p_mparam ? p_mparam(m, i) : nullptr, pt, sizeof(pt));
                const char* pn = p_pname ? p_pname(m, i) : nullptr;
                fprintf(f, "%s %s%s", pt[0] ? pt : "?", pn ? pn : "", (i + 1 < argc) ? ", " : "");
            }
            fprintf(f, ")\n");
            ++n;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    fclose(f);
    diag::DLOGI("D042", "%s 签名导出 %d 个 -> %s", ClassName(klass), n, outPath);
    return n;
}

// 找「全部参数都是 float、返回 void」的方法（SetLife / SetSpeed 这类）
int FindFloatSetters(void* klass, char* out, int cap) {
    if (!klass || !p_methods || !p_mname) return 0;
    int n = 0, w = 0;
    void* iter = nullptr;
    __try {
        for (;;) {
            void* m = p_methods(klass, &iter);
            if (!m) break;
            int argc = p_argc ? p_argc(m) : 0;
            if (argc < 1 || argc > 2) continue;
            char rt[64]; TypeName(p_rtype ? p_rtype(m) : nullptr, rt, sizeof(rt));
            if (strstr(rt, "Void") == nullptr) continue;
            bool allFloat = true;
            for (int i = 0; i < argc; ++i) {
                char pt[64]; TypeName(p_mparam ? p_mparam(m, i) : nullptr, pt, sizeof(pt));
                if (strstr(pt, "Single") == nullptr && strstr(pt, "float") == nullptr) { allFloat = false; break; }
            }
            if (!allFloat) continue;
            const char* mn = p_mname(m);
            w += _snprintf_s(out + w, cap - w, _TRUNCATE, "%s/%d  ", mn, argc);
            if (w >= cap - 64) break;
            ++n;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return n;
}


int DumpFieldsFull(void* klass, const char* outPath) {
    if (!klass || !p_fields) return 0;
    FILE* f = nullptr;
    if (fopen_s(&f, outPath, "w") != 0 || !f) return 0;
    fprintf(f, "# class=%s\n# 偏移 | 类型 | 字段名\n", ClassName(klass));

    int n = 0;
    void* iter = nullptr;
    __try {
        for (;;) {
            void* fld = p_fields(klass, &iter);
            if (!fld) break;
            const char* nm = p_fname ? p_fname(fld) : "?";
            size_t off = p_foff ? p_foff(fld) : 0;
            char tn[96] = { 0 };
            TypeName(p_ftype ? p_ftype(fld) : nullptr, tn, sizeof(tn));
            fprintf(f, "0x%03X | %-28s | %s\n", (unsigned)off, tn[0] ? tn : "?", nm ? nm : "?");
            ++n;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    fclose(f);
    diag::DLOGI("D043", "%s 字段导出 %d 个 -> %s", ClassName(klass), n, outPath);
    return n;
}


bool NextField(void* klass, void** iter, void** outField) {
    if (!klass || !p_fields || !iter || !outField) return false;
    void* f = nullptr;
    __try { f = p_fields(klass, iter); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    *outField = f;
    return f != nullptr;
}

const char* FieldName(void* field) {
    if (!field || !p_fname) return nullptr;
    const char* s = nullptr;
    __try { s = p_fname(field); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return s;
}

const char* FieldTypeName(void* field) {
    static char buf[96];
    buf[0] = 0;
    if (!field || !p_ftype || !p_tname) return buf;
    __try {
        const void* t = p_ftype(field);
        if (t) { char* s = p_tname(t); if (s) strncpy_s(buf, sizeof(buf), s, _TRUNCATE); }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return buf;
}

size_t FieldOffsetRaw(void* field) {
    if (!field || !p_foff) return 0;
    size_t o = 0;
    __try { o = p_foff(field); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return o;
}

} // namespace il2

// ---------------------------------------------------------------------------
// 按类名查找已存在的 MonoBehaviour 实例（UnityEngine.Object.FindObjectOfType）
// 用途：InGameStore / 相机 / 地图 这类"组件"，没有静态字段可读，只能向引擎要实例。
// 必须在游戏主线程调用。
// ---------------------------------------------------------------------------
namespace il2 {

// 取某类名的全部实例（UnityEngine.Object.FindObjectsOfType）
// 返回数组指针（Array: +0xC 长度, +0x10 元素起始）
// 确保当前线程已 attach 到 il2cpp（GC 悬挂线程时需要）
// 枚举"全部"对象（含未激活）：优先 UnityEngine.Resources.FindObjectsOfTypeAll(Type)，
// 失败再退回 Object.FindObjectsOfType。解决未激活对象枚举不到的问题。
// 类指针缓存（借鉴 IL2CPP_Resolver 的 SystemTypeCache）：避免重复解析与日志刷屏
struct ClsCacheE { char key[96]; void* k; };
static ClsCacheE g_clsCache[512];
static int g_clsCacheN = 0;

static void* ClassCacheGet(const char* ns, const char* name) {
    char key[96];
    _snprintf_s(key, sizeof(key), _TRUNCATE, "%s::%s", ns ? ns : "", name ? name : "");
    for (int i = 0; i < g_clsCacheN; ++i)
        if (strcmp(g_clsCache[i].key, key) == 0) return g_clsCache[i].k;
    return (void*)-1;   // 未命中
}
static void ClassCachePut(const char* ns, const char* name, void* k) {
    if (g_clsCacheN >= 512) return;
    _snprintf_s(g_clsCache[g_clsCacheN].key, sizeof(g_clsCache[g_clsCacheN].key), _TRUNCATE,
                "%s::%s", ns ? ns : "", name ? name : "");
    g_clsCache[g_clsCacheN].k = k;
    ++g_clsCacheN;
}
void ClassCacheClear() { g_clsCacheN = 0; }

void* FindClass(const char* ns, const char* name) {
    if (!name) return nullptr;
    void* c = ClassCacheGet(ns, name);
    if (c != (void*)-1) return c;
    void* k = FindClassRaw(ns, name);
    if (k) ClassCachePut(ns, name, k);
    return k;
}


// 按名字找 GameObject（借鉴 IL2CPP_Resolver）：对未激活对象也有效，
// 作为 FindObjectsOfType / Resources.FindObjectsOfTypeAll 之外的第三条枚举路径。
// ---- MethodInfo.methodPointer 替换（绕过代码段保护的正统做法）----
// il2cpp 的 MethodInfo 在运行期堆里分配（可写），把它的 methodPointer 指向我们的函数，
// 等价于"改代码"，但不触碰被 SEC_NO_CHANGE 锁死的代码页。
// 判断某地址是否落在 GameAssembly 模块内
static bool InGameAssembly(DWORD addr) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return false;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)ga;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)((BYTE*)ga + dos->e_lfanew);
    DWORD base = (DWORD)ga, end = base + nt->OptionalHeader.SizeOfImage;
    return addr >= base && addr < end;
}

// \u5ba1\u67e5 R-01\uff1a\u4e00\u4e2a MethodInfo \u53ef\u80fd\u6709\u591a\u4e2a\u6307\u5411\u4ee3\u7801\u6bb5\u7684\u6307\u9488\uff08methodPointer + virtualMethodPointer\uff09\u3002
// \u5fc5\u987b\u5168\u91cf\u767b\u8bb0\uff0c\u5426\u5219\u8fd8\u539f\u4e0d\u5b8c\u6574\u3002
struct HookSlotRec { DWORD slot; DWORD orig; };
static HookSlotRec g_slots[128];
static int g_slotN = 0;

int CountHookSlots() { return g_slotN; }

int RestoreHookSlots() {
    int ok = 0;
    for (int i = 0; i < g_slotN; ++i) {
        DWORD o1 = 0;
        if (!patch::ProtectMemEx((void*)g_slots[i].slot, 4, PAGE_READWRITE, &o1)) continue;
        __try { *(DWORD*)g_slots[i].slot = g_slots[i].orig; ++ok; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        FlushInstructionCache(GetCurrentProcess(), (void*)g_slots[i].slot, 4);
    }
    diag::DLOGI("D058", "hook \u69fd\u4f4d\u8fd8\u539f %d/%d", ok, g_slotN);
    g_slotN = 0;
    return ok;
}

void* HookMethodAnyPointer(const char* cls, const char* method, int argc, void* newFn, void** orig) {
    EnsureAttached();
    void* k = FindClass("", cls); if (!k) k = FindClass("UnityEngine", cls);
    if (!k) { diag::DLOGE("D053b", "\u627e\u4e0d\u5230\u7c7b %s", cls); return nullptr; }
    void* m = FindMethod(k, method, argc);
    if (!m) { diag::DLOGE("D053b", "\u627e\u4e0d\u5230\u65b9\u6cd5 %s.%s/%d", cls, method, argc); return nullptr; }

    DWORD oldProt = 0;
    if (!patch::ProtectMemEx(m, 0x20, PAGE_READWRITE, &oldProt)) {
        diag::DLOGE("D053b", "ProtectMem \u5931\u8d25 %s.%s", cls, method);
        return nullptr;
    }
    int replaced = 0;
    void* firstSlot = nullptr;
    for (int off = 0; off < 0x20; off += 4) {
        DWORD v = 0;
        __try { v = *(DWORD*)((BYTE*)m + off); } __except (EXCEPTION_EXECUTE_HANDLER) { break; }
        if (!InGameAssembly(v)) continue;
        if (v == (DWORD)newFn) continue;
        __try { *(DWORD*)((BYTE*)m + off) = (DWORD)newFn; } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (orig && !firstSlot) *orig = (void*)v;
        if (!firstSlot) firstSlot = (BYTE*)m + off;
        if (g_slotN < 128) { g_slots[g_slotN].slot = (DWORD)((BYTE*)m + off); g_slots[g_slotN].orig = v; ++g_slotN; }
        journal::Record(-1, journal::K_METHOD_SLOT, (DWORD)((BYTE*)m + off), v, (DWORD)newFn, cls);
        ++replaced;
        FlushInstructionCache(GetCurrentProcess(), (BYTE*)m + off, 4);
        diag::DLOGI("D053b", "tihuan %s.%s/%d offset+0x%X %08X -> %08X",
                    cls, method, argc, off, v, (unsigned)newFn);
    }
    if (replaced) {
        diag::DLOGI("D053b", "%s.%s replaced %d pointers", cls, method, replaced);
        return firstSlot;
    }
    diag::DLOGE("D053b", "%s.%s/%d 前 0x20 字节内\u672a\u627e\u5230\u4ee3\u7801\u6bb5\u6307\u9488", cls, method, argc);
    return nullptr;
}

// 对象级 vtable 替换：复制原 vtable 到可写页，改一项，再把对象的 vtable 指针指过去
bool HookVirtualSlot(void* obj, int slot, void* newFn, void** orig) {
    // 重要：il2cpp 对象的 obj[0] 是 Il2CppClass*（类指针），
    // 不是 Mono 那种"每对象 vtable 指针"。直接写 obj[0] 会破坏类指针→崩溃。
    // 因此本函数不再做"对象级 vtable 替换"，改为只读取并告知调用方。
    if (!obj) return false;
    DWORD klass = 0;
    __try { klass = *(DWORD*)obj; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    diag::DLOGE("D053b", "HookVirtualSlot \u5df2\u505c\u7528（il2cpp obj[0]\u662f\u7c7b\u6307\u9488\uff09obj=%08X klass=%08X",
                (unsigned)obj, (unsigned)klass);
    (void)slot; (void)newFn; (void)orig;
    return false;
}

void DumpMethodInfo(const char* cls, const char* method, int argc) {
    EnsureAttached();
    void* k = FindClass("", cls); if (!k) k = FindClass("UnityEngine", cls);
    if (!k) { diag::DLOGE("D053a", "\u627e\u4e0d\u5230\u7c7b %s", cls); return; }
    void* m = FindMethod(k, method, argc);
    if (!m) { diag::DLOGE("D053a", "\u627e\u4e0d\u5230\u65b9\u6cd5 %s.%s/%d", cls, method, argc); return; }
    MEMORY_BASIC_INFORMATION mbi; ZeroMemory(&mbi, sizeof(mbi));
    VirtualQuery(m, &mbi, sizeof(mbi));
    DWORD p0 = 0, p1 = 0, p2 = 0;
    __try { p0 = *(DWORD*)m; p1 = *(DWORD*)((BYTE*)m + 4); p2 = *(DWORD*)((BYTE*)m + 8); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    diag::DLOGI("D053a", "%s.%s/%d MethodInfo=%08X state=0x%X prot=0x%X type=0x%X [0]=%08X [4]=%08X [8]=%08X",
                cls, method, argc, (unsigned)m, (unsigned)mbi.State, (unsigned)mbi.Protect, (unsigned)mbi.Type, p0, p1, p2);
}

void* HookMethodPointer(const char* cls, const char* method, int argc, void* newFn, void** orig) {
    EnsureAttached();
    void* k = FindClass("", cls); if (!k) k = FindClass("UnityEngine", cls);
    if (!k) return nullptr;
    void* m = FindMethod(k, method, argc);
    if (!m) return nullptr;

    MEMORY_BASIC_INFORMATION mbi; ZeroMemory(&mbi, sizeof(mbi));
    VirtualQuery(m, &mbi, sizeof(mbi));
    if (mbi.Protect == PAGE_READONLY) {
        DWORD o1 = 0;
        if (!patch::ProtectMemEx(m, 8, PAGE_READWRITE, &o1)) {
            diag::DLOGE("D053a", "ProtectMem \u5931\u8d25 prot=0x%X", (unsigned)mbi.Protect);
            return nullptr;
        }
    }
    DWORD old = 0;
    __try { old = *(DWORD*)m; } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    __try { *(void**)m = newFn; } __except (EXCEPTION_EXECUTE_HANDLER) { diag::DLOGE("D053a", "\u5199 methodPointer AV"); return nullptr; }
    FlushInstructionCache(GetCurrentProcess(), m, 4);
    if (orig) *orig = (void*)old;
    diag::DLOGI("D053a", "\u5df2\u66ff\u6362 %s.%s methodPointer %08X -> %08X (prot=0x%X)",
                cls, method, old, (unsigned)newFn, (unsigned)mbi.Protect);
    return m;
}

// ---- \u6258\u7ba1\u5bf9\u8c61\u6784\u9020\uff08\u5ba1\u67e5 R-13\uff09----
// IL2CPP \u7684 GameObject.Find / GetComponent \u53c2\u6570\u662f\u6258\u7ba1 String / Type \u5bf9\u8c61\uff0c
// \u4e0d\u662f C \u5b57\u7b26\u4e32\u6307\u9488\u4e5f\u4e0d\u662f Il2CppClass* \u3002\u4f20\u9519\u4f1a\u8ba9\u67e5\u627e\u6052\u4e3a\u7a7a\u3002
typedef void* (__stdcall *fn_string_new)(const char*);
typedef void* (__stdcall *fn_class_get_type)(void*);
static fn_string_new   p_strNew  = nullptr;
static fn_class_get_type p_classType = nullptr;

static void InitManagedHelpers() {
    static bool done = false;
    if (done) return;
    done = true;
#if defined(_WIN32)
    // GameAssembly.dll \u672a\u5bfc\u51fa\uff0c\u6539\u4ece\u5df2\u77e5 il2cpp API \u8868\u53d6\u5730\u5740\uff1a
    // \u7528 il2cpp_domain_get \u540c\u6a21\u5757\u5185\u641c\u7d22\u7279\u5f81\u7801\u4ee3\u4ef7\u9ad8\uff0c\u8fd9\u91cc\u4f18\u5148\u7528\u52a8\u6001\u5bfc\u51fa\u540d\u3002
#endif
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (ga) {
        if (!p_strNew)   p_strNew   = (fn_string_new)GetProcAddress(ga, "il2cpp_string_new");
        if (!p_classType) p_classType = (fn_class_get_type)GetProcAddress(ga, "il2cpp_class_get_type");
    }
}

void* NewManagedString(const char* utf8) {
    InitManagedHelpers();
    if (!utf8) return nullptr;
    if (p_strNew) {
        __try { return p_strNew(utf8); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }
    return nullptr;
}

void* ManagedTypeOf(void* klass) {
    InitManagedHelpers();
    if (!klass) return nullptr;
    if (p_classType) {
        __try { return p_classType(klass); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }
    return nullptr;
}

void* FindGameObject(const char* name) {
    EnsureAttached();
    if (!Ready() && !Init()) return nullptr;
    void* goCls = FindClass("UnityEngine", "GameObject");
    if (!goCls) return nullptr;
    void* m = FindMethod(goCls, "Find", 1);
    if (!m) return nullptr;
    void* nm = NewManagedString(name);          // 必须是托管 String
    if (!nm) { diag::DLOGE("D057a", "il2cpp_string_new \u4e0d\u53ef\u7528\uff0cFind \u9000\u5316"); return nullptr; }
    void* params[1] = { nm };
    char err[64] = { 0 };
    return Invoke(m, nullptr, params, err, sizeof(err));
}

// 从 GameObject 上按类名取组件
void* GetComponentByName(void* go, const char* className) {
    if (!go || !className) return nullptr;
    EnsureAttached();
    void* cls = FindClass("", className);
    if (!cls) cls = FindClass("UnityEngine", className);
    if (!cls) return nullptr;
    void* k = ObjectClass(go);
    if (!k) return nullptr;
    void* m = FindMethod(k, "GetComponent", 1);
    if (!m) m = FindMethod(k, "GetComponentInChildren", 1);
    if (!m) return nullptr;
    void* ty = ManagedTypeOf(cls);              // 必须是 Type 对象
    if (!ty) ty = cls;
    void* params[1] = { ty };
    char err[64] = { 0 };
    return Invoke(m, go, params, err, sizeof(err));
}

void* FindObjectsOfTypeAll(const char* className) {
    EnsureAttached();
    if (!Ready() && !Init()) return nullptr;
    void* cls = FindClass("", className);
    if (!cls) cls = FindClass("UnityEngine", className);
    if (!cls) return nullptr;

    void* res = FindClass("UnityEngine", "Resources");
    if (res) {
        void* m = FindMethod(res, "FindObjectsOfTypeAll", 1);
        if (m) {
            void* params[1] = { cls };
            char err[64] = { 0 };
            void* r = Invoke(m, nullptr, params, err, sizeof(err));
            if (r) return r;
        }
    }
    return FindObjectsOfType(className);
}

void* FindObjectsOfType(const char* className) {
    EnsureAttached();
    if (!Ready() && !Init()) return nullptr;
    void* cls = FindClass("", className);
    if (!cls) return nullptr;
    void* objCls = FindClass("UnityEngine", "Object");
    if (!objCls) objCls = FindClass("", "Object");
    if (!objCls) return nullptr;
    void* m = FindMethod(objCls, "FindObjectsOfType", 1);
    if (!m) return nullptr;
    void* params[1] = { (void*)cls };
    char err[64] = { 0 };
    return Invoke(m, nullptr, params, err, sizeof(err));
}

// 读取静态字段的值（field_static_get_value）
bool StaticGet(void* field, void* out) {
    static void* fn = nullptr;
    if (!fn) {
        HMODULE ga = GetModuleHandleA("GameAssembly.dll");
        if (!ga) return false;
        fn = (void*)GetProcAddress(ga, "il2cpp_field_static_get_value");
        if (!fn) return false;
    }
    typedef void (*Fn)(void*, void*);
    __try { ((Fn)fn)(field, out); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void* FindObjectOfType(const char* className) {
    EnsureAttached();
    if (!Ready() && !Init()) return nullptr;
    void* cls = FindClass("", className);
    if (!cls) { diag::DLOGE("D033", "\u627e\u4e0d\u5230\u7c7b %s", className); return nullptr; }

    void* objCls = FindClass("UnityEngine", "Object");
    if (!objCls) objCls = FindClass("", "Object");
    if (!objCls) { diag::DLOGE("D033", "UnityEngine.Object \u672a\u627e\u5230"); return nullptr; }

    void* m = FindMethod(objCls, "FindObjectOfType", 1);
    if (!m) { diag::DLOGE("D033", "FindObjectOfType \u672a\u627e\u5230"); return nullptr; }

    void* params[1] = { (void*)cls };
    char err[64] = { 0 };
    void* r = Invoke(m, nullptr, params, err, sizeof(err));
    if (err[0]) diag::DLOGE("D033", "FindObjectOfType(%s) \u5f02\u5e38: %s", className, err);
    return r;
}


// 按关键字扫描全部类名并统计其实例数（用于定位混淆类）
// 输出格式（写入 out）："类名 实例数" 每行一条；返回命中数
void* FindObjectsOfTypeByClass(void* cls) {
    if (!Ready() && !Init()) return nullptr;
    void* objCls = FindClass("UnityEngine", "Object");
    if (!objCls) objCls = FindClass("", "Object");
    if (!objCls) return nullptr;
    void* m = FindMethod(objCls, "FindObjectsOfType", 1);
    if (!m) return nullptr;
    void* params[1] = { cls };
    char err[64] = { 0 };
    return Invoke(m, nullptr, params, err, sizeof(err));
}

void* FindObjectsOfTypeByClass(void* cls);

int ScanClassesByKeyword(const char* kw, char* out, int cap) {
    if (!Ready() && !Init()) return 0;
    if (!p_imgcnt || !p_imgcls) return 0;
    if (!p_domain || !p_asm) return 0;
    size_t n = 0;
    void* dom = nullptr;
    __try { dom = p_domain(); } __except (EXCEPTION_EXECUTE_HANDLER) { dom = nullptr; }
    if (!dom) return 0;
    const void** asms = (const void**)p_asm(dom, &n);
    int hits = 0, used = 0;
    for (size_t a = 0; a < n; ++a) {
        void* img = p_img(asms[a]);
        if (!img) continue;
        size_t cc = p_imgcnt(img);
        for (size_t c = 0; c < cc; ++c) {
            void* klass = p_imgcls(img, c);
            if (!klass) continue;
            const char* cname = ClassName(klass);
            if (!cname || !strstr(cname, kw)) continue;
            int cnt = 0;
            void* arr = FindObjectsOfTypeByClass(klass);
            if (arr) {
                __try { cnt = (int)*(DWORD*)((DWORD)arr + 0xC); } __except (EXCEPTION_EXECUTE_HANDLER) { cnt = -1; }
            }
            if (used + 80 < cap) {
                used += _snprintf_s(out + used, cap - used, _TRUNCATE, "%s = %d\n", cname, cnt);
                if (cnt > 0 && used + 800 < cap) used += DumpInstanceFields(klass, out + used, cap - used);
            }
            ++hits;
            if (hits >= 200) return hits;
        }
    }
    return hits;
}

// 把一个类的字段表写进 out（名称 @偏移 类型），返回写入字节数
int DumpInstanceFields(void* klass, char* out, int cap) {
    int used = 0;
    void* it = nullptr;
    void* f = nullptr;
    while (NextField(klass, &it, &f)) {
        const char* nm = FieldName(f);
        const char* tn = FieldTypeName(f);
        size_t off = FieldOffsetRaw(f);
        int n = _snprintf_s(out + used, cap - used, _TRUNCATE, "    %s @0x%X  %s\n",
                            nm ? nm : "?", (unsigned)off, tn ? tn : "?");
        if (n < 0) break;
        used += n;
        if (used > cap - 120) break;
    }
    return used;
}
// 通用方法调用：按类名+方法名直接调用（对应 frida-il2cpp-bridge 的 invoke 思路）
void* InvokeByName(const char* cls, const char* method, int argc, void** params, void* instance) {
    void* k = FindClass("", cls);
    if (!k) k = FindClass("UnityEngine", cls);
    if (!k) return nullptr;
    void* m = FindMethod(k, method, argc);
    if (!m) return nullptr;
    char err[64] = { 0 };
    return Invoke(m, instance, params, err, sizeof(err));
}
} // namespace il2
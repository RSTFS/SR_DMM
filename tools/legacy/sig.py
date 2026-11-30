import io

# ---- 1) dm_il2cpp.h: 新 API ----
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.h"
h = io.open(p1, encoding='utf-8').read()
if "DumpMethodsFull" not in h:
    h = h.replace("int  ListMethods(void* klass, char* out, int cap, int max);",
'''int  ListMethods(void* klass, char* out, int cap, int max);
// 导出完整签名（静态? 返回类型 方法名(参数类型 参数名...)）到文件
int  DumpMethodsFull(void* klass, const char* outPath);
// 统计「N 个 float 参数 + void 返回」的候选（SetXxx 类）
int  FindFloatSetters(void* klass, char* out, int cap);''')
    io.open(p1, 'w', encoding='utf-8').write(h)
    print("header extended")

# ---- 2) dm_il2cpp.cpp: 实现 ----
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.cpp"
d = io.open(p2, encoding='utf-8').read()

d = d.replace("typedef const char* (*fn_image_get_name)(void* image);",
'''typedef const char* (*fn_image_get_name)(void* image);
typedef const void* (*fn_method_return_type)(const void* method);
typedef const void* (*fn_method_get_param)(const void* method, int index);
typedef const char* (*fn_param_get_name)(const void* method, int index);
typedef int         (*fn_method_is_static)(const void* method);
typedef char*       (*fn_type_get_name)(const void* type);''')

d = d.replace("static fn_image_get_name        p_iname = nullptr;",
'''static fn_image_get_name        p_iname = nullptr;
static fn_method_return_type    p_rtype = nullptr;
static fn_method_get_param      p_mparam = nullptr;
static fn_param_get_name        p_pname = nullptr;
static fn_method_is_static      p_static = nullptr;
static fn_type_get_name         p_tname = nullptr;''')

d = d.replace('''        { "il2cpp_image_get_name",                (void**)&p_iname   },''',
'''        { "il2cpp_image_get_name",                (void**)&p_iname   },
        { "il2cpp_method_get_return_type",        (void**)&p_rtype   },
        { "il2cpp_method_get_param",              (void**)&p_mparam  },
        { "il2cpp_method_get_param_name",         (void**)&p_pname   },
        { "il2cpp_method_is_static",              (void**)&p_static  },
        { "il2cpp_type_get_name",                 (void**)&p_tname   },''')

# 实现 DumpMethodsFull / FindFloatSetters
d = d.replace("} // namespace il2", r'''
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
    diag::DLOGI("D303c", "%s 签名导出 %d 个 -> %s", ClassName(klass), n, outPath);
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

} // namespace il2''')
io.open(p2, 'w', encoding='utf-8').write(d)
print("il2cpp signatures implemented")

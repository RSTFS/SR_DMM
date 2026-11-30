import io

# 1) 头
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.h"
h = io.open(p1, encoding='utf-8').read()
if "DumpFieldsFull" not in h:
    h = h.replace("int  DumpMethodsFull(void* klass, const char* outPath);",
'''int  DumpMethodsFull(void* klass, const char* outPath);
// 用 il2cpp_field_get_offset 直接拿到每个字段的真实偏移（不需要猜、不需要实例）
int  DumpFieldsFull(void* klass, const char* outPath);''')
    io.open(p1, 'w', encoding='utf-8').write(h)
    print("header ok")

# 2) 实现
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.cpp"
d = io.open(p2, encoding='utf-8').read()
d = d.replace("typedef char*       (*fn_type_get_name)(const void* type);",
'''typedef char*       (*fn_type_get_name)(const void* type);
typedef void*       (*fn_class_get_fields)(void* klass, void** iter);
typedef const char* (*fn_field_get_name)(void* field);
typedef size_t      (*fn_field_get_offset)(void* field);
typedef const void* (*fn_field_get_type)(void* field);''')

d = d.replace("static fn_type_get_name         p_tname = nullptr;",
'''static fn_type_get_name         p_tname = nullptr;
static fn_class_get_fields      p_fields = nullptr;
static fn_field_get_name        p_fname = nullptr;
static fn_field_get_offset      p_foff = nullptr;
static fn_field_get_type        p_ftype = nullptr;''')

d = d.replace('''        { "il2cpp_type_get_name",                 (void**)&p_tname   },''',
'''        { "il2cpp_type_get_name",                 (void**)&p_tname   },
        { "il2cpp_class_get_fields",               (void**)&p_fields  },
        { "il2cpp_field_get_name",                 (void**)&p_fname   },
        { "il2cpp_field_get_offset",               (void**)&p_foff    },
        { "il2cpp_field_get_type",                 (void**)&p_ftype   },''')

d = d.replace("} // namespace il2", r'''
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
    diag::DLOGI("D303d", "%s 字段导出 %d 个 -> %s", ClassName(klass), n, outPath);
    return n;
}

} // namespace il2''')
io.open(p2, 'w', encoding='utf-8').write(d)
print("field dump implemented")

# 3) 挂到自检里（自动跑，无需点按钮）
p3 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p3, encoding='utf-8').read()
c = c.replace('''        int cnt = il2::DumpMethodsFull(k, path);''',
'''        int cnt = il2::DumpMethodsFull(k, path);
        {
            char fp2[MAX_PATH];
            _snprintf_s(fp2, sizeof(fp2), _TRUNCATE, "%s\\\\fields_%s.txt", OutDir(), classes[i][1]);
            int fc = il2::DumpFieldsFull(k, fp2);
            if (fc) BridgeLog("  %s: %d 个字段（含真实偏移）", classes[i][1], fc);
        }''')
io.open(p3, 'w', encoding='utf-8').write(c)
print("wired into selfcheck")

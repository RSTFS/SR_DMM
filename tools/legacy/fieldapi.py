import io

# 1) dm_il2cpp.h 增加字段访问
p1 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.h"
h = io.open(p1, encoding='utf-8').read()
if "NextField" not in h:
    h = h.replace("int  DumpFieldsFull(void* klass, const char* outPath);",
'''int  DumpFieldsFull(void* klass, const char* outPath);
bool NextField(void* klass, void** iter, void** outField);
const char* FieldName(void* field);
const char* FieldTypeName(void* field);
size_t      FieldOffsetRaw(void* field);''')
    io.open(p1, 'w', encoding='utf-8').write(h)
    print("header updated")

# 2) dm_il2cpp.cpp 实现
p2 = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_il2cpp.cpp"
d = io.open(p2, encoding='utf-8').read()
d = d.replace("} // namespace il2", r'''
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

} // namespace il2''')
io.open(p2, 'w', encoding='utf-8').write(d)
print("accessors added")

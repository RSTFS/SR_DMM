// dm_dump.cpp - 只读诊断导出：类字段表、实例类链、堆扫描、子对象探测、关键字扫描。
// 全部函数只读不写，输出到文本文件；崩溃风险由 SEH 包住。
#include "dm_ptr.h"
#include "dm_ptr_internal.h"
#include "dm_diag.h"
#include <stdio.h>
#include <string.h>

namespace ptrmode {

static bool ReadStr(DWORD ptr, char* out, int cap) {
    if (!Readable(ptr, 4)) return false;
    out[0] = 0;
    __try {
        for (int i = 0; i < cap - 1; ++i) {
            char c = ((const char*)ptr)[i];
            out[i] = c; out[i + 1] = 0;
            if (!c) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}

// 在类结构里定位 fields 数组：parent==klass 校验 + 按有效字段数选最优
static int CountFields(DWORD arr, DWORD klass, int stride, DWORD offPos) {
    int n = 0;
    for (int i = 0; i < 400; ++i) {
        DWORD ent = arr + i * stride;
        char nm[96];
        if (!ReadStr(Rd(ent), nm, 96) || !nm[0]) break;
        int len = (int)strlen(nm);
        if (len < 1 || len > 80) break;
        bool ok = true;
        for (int k = 0; k < len; ++k) {
            unsigned char ch = (unsigned char)nm[k];
            if (ch < 0x21 || ch > 0x7E) { ok = false; break; }
        }
        if (!ok) break;
        if (offPos && Rd(ent + offPos) > 0x8000) break;
        ++n;
    }
    return n;
}

static DWORD FindFieldsArray(DWORD klass, int* outCount, DWORD* outOff, int* outStride, DWORD* outOffPos) {
    // 权威布局（il2cpp_out\il2cpp.h）：Il2CppClass::fields @0x40、static_fields @0x5C、
    // Il2CppClass_2::field_count @0xA8(uint16)；FieldInfo = 0x14 字节 {name,type,parent,offset@0xC,token@0x10}
    const DWORD kFieldsOff = (DWORD)dm::off::CLASS_FIELDS, kCountOff = (DWORD)dm::off::CLASS_FIELD_COUNT, kStride = (DWORD)dm::off::FIELDINFO_STRIDE, kOffIn = (DWORD)dm::off::FIELDINFO_OFFSET;

    DWORD arr = Rd(klass + kFieldsOff);
    int fc = (int)(Rd(klass + kCountOff) & 0xFFFF);
    if (arr && Readable(arr, 32) && Rd(arr + 8) == klass && fc > 0 && fc <= 2000) {
        int n = CountFields(arr, klass, (int)kStride, kOffIn);
        if (n == fc) {                                       // 与引擎自报的字段数完全吻合才算命中
            *outCount = n; *outOff = kFieldsOff; *outStride = (int)kStride; *outOffPos = kOffIn;
            return arr;
        }
        diag::DLOGT("D172b", "字段数核对不符 klass=%08X fields=%08X field_count=%d 实数=%d", klass, arr, fc, n);
    }

    // 兜底：旧的多组合试探（注意 {20,16} 是把 token 当 offset，会立刻 break，仅作兼容保留）
    const DWORD cand[] = { 0x40, 0x44, 0x3C, 0x48, 0x50 };
    struct Comb { int stride; DWORD offPos; };
    const Comb combos[] = { {20, 12}, {16, 12}, {12, 0}, {20, 16}, {24, 20} };

    int bestN = 0; DWORD bestArr = 0, bestCand = 0; int bestStride = 20; DWORD bestOffPos = 12;
    for (int c = 0; c < 5; ++c) {
        DWORD a2 = Rd(klass + cand[c]);
        if (!Readable(a2, 32)) continue;
        if (Rd(a2 + 8) != klass) continue;                   // fields[0].parent
        for (int k = 0; k < (int)(sizeof(combos) / sizeof(combos[0])); ++k) {
            int n = CountFields(a2, klass, combos[k].stride, combos[k].offPos);
            if (n > bestN) { bestN = n; bestArr = a2; bestCand = cand[c];
                             bestStride = combos[k].stride; bestOffPos = combos[k].offPos; }
        }
    }
    *outCount = bestN; *outOff = bestCand; *outStride = bestStride; *outOffPos = bestOffPos;
    return bestArr;
}

bool DumpClassFields(const char* className, const char* outPath) {
    DWORD slot = 0;
    if (!FindSlotByName(className, &slot)) { diag::DLOGE("D170", "找不到类 %s", className); return false; }
    DWORD klass = Rd(slot);
    int cnt = 0; DWORD off = 0, offPos = 12; int stride = 16;
    DWORD fields = FindFieldsArray(klass, &cnt, &off, &stride, &offPos);
    if (!fields || cnt <= 0) { diag::DLOGE("D171", "类 %s fields 未定位", className); return false; }
    diag::DLOGI("D173", "%s fields@+0x%X 共 %d 个 (stride=%d)", className, off, cnt, stride);

    FILE* f = nullptr;
    if (fopen_s(&f, outPath, "w") != 0 || !f) return false;
    fprintf(f, "# %s klass=%08X fields=%08X at+0x%X count=%d stride=%d\n",
            className, klass, fields, off, cnt, stride);
    for (int i = 0; i < cnt; ++i) {
        DWORD ent = fields + i * stride;
        char nm[96]; ReadStr(Rd(ent), nm, 96);
        DWORD fo = offPos ? Rd(ent + offPos) : 0;
        fprintf(f, "%-46s 0x%X\n", nm, fo);
    }
    fclose(f);
    diag::DLOGI("D172", "%s 字段 %d 个 -> %s", className, cnt, outPath);
    return true;
}


// 从本地玩家实例反查类链，导出每一层的字段（父类字段偏移才是实例内的绝对偏移）
bool DumpInstanceChain(const char* outPath) {
    if (!g_inst) { diag::DLOGE("D175", "Inst 为空，无法反查类链"); return false; }
    DWORD klass = Rd(g_inst);                    // 对象的第一个 dword 是 Il2CppClass*
    if (!Readable(klass, dm::sz::CLASS)) { diag::DLOGE("D176", "klass 指针无效"); return false; }

    FILE* fp = nullptr;
    if (fopen_s(&fp, outPath, "w") != 0 || !fp) return false;
    fprintf(fp, "# instance=%08X\n", g_inst);

    int level = 0;
    for (DWORD k = klass; k && level < 8; k = Rd(k + (DWORD)dm::off::CLASS_PARENT), ++level) {   // parent @0x2C
        char nm[96] = { 0 };
        ReadStr(Rd(k + (DWORD)dm::off::CLASS_NAME), nm, 96);                                    // name @0x8
        int cnt = 0; DWORD off = 0, offPos = 12; int stride = 16;
        DWORD fields = FindFieldsArray(k, &cnt, &off, &stride, &offPos);
        fprintf(fp, "\n# --- level %d: %s klass=%08X fields@+0x%X count=%d stride=%d ---\n",
                level, nm[0] ? nm : "?", k, off, cnt, stride);
        for (int i = 0; fields && i < cnt; ++i) {
            DWORD ent = fields + i * stride;
            char fn[96] = { 0 };
            ReadStr(Rd(ent), fn, 96);
            DWORD fo = offPos ? Rd(ent + offPos) : 0;
            fprintf(fp, "%-46s 0x%X\n", fn, fo);
        }
        if (nm[0] && strcmp(nm, "Object") == 0) break;
    }
    fclose(fp);
    diag::DLOGI("D177", "类链字段已导出 -> %s", outPath);
    return true;
}

static bool ClassNameEquals(DWORD klass, const char* want) {
    if (!Readable(klass, dm::sz::CLASS)) return false;
    char nm[96] = { 0 };
    if (!ReadStr(Rd(klass + (DWORD)dm::off::CLASS_NAME), nm, 96)) return false;
    return strcmp(nm, want) == 0;
}

// 缓存首个命中的 klass，后续扫描只做 4 字节比较（快 100 倍）
static DWORD g_cachedKlass = 0;

int ScanForInstances(DWORD* out, int cap) {
    int found = 0;
    MEMORY_BASIC_INFORMATION mbi;
    DWORD addr = 0x00010000;
    DWORD limit = 0x7FFF0000;
    int scanned = 0;

    while (addr < limit && found < cap) {
        if (!VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi))) break;
        DWORD base = (DWORD)(uintptr_t)mbi.BaseAddress;
        DWORD size = (DWORD)mbi.RegionSize;
        bool okProt = (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)) != 0;
        bool ours = (base >= g_base && base < g_base + g_size);
        if (mbi.State == MEM_COMMIT && okProt && !ours && size >= 0x1000 && size <= 0x4000000) {
            __try {
                for (DWORD p = base; p + 8 < base + size && found < cap; p += 4) {
                    DWORD k = *(DWORD*)p;
                    if (k < 0x1000000 || k >= 0x7FFF0000) continue;
                    if (k & 3) continue;
                    if (g_cachedKlass && k != g_cachedKlass) continue;
                    __try {
                        if (!ClassNameEquals(k, "PlayerController")) continue;
                        g_cachedKlass = k;
                        // 校验：对象的第二个字段应是 monitor（0）或合理指针
                        out[found++] = p;
                        diag::DLOGI("D178", "候选实例 %08X klass=%08X", p, k);
                    } __except (EXCEPTION_EXECUTE_HANDLER) {}
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
            scanned++;
        }
        DWORD next = base + size;
        if (next <= addr) break;
        addr = next;
    }
    diag::DLOGI("D179", "堆扫描完成：候选 %d 个（扫描 %d 个区域）", found, scanned);
    return found;
}

bool DumpHeapInstances(const char* outPath) {
    DWORD arr[8]; int n = ScanForInstances(arr, 8);
    FILE* fp = nullptr;
    if (fopen_s(&fp, outPath, "w") != 0 || !fp) return false;
    fprintf(fp, "# heap scan: %d instance(s)\n", n);
    for (int i = 0; i < n; ++i) {
        DWORD inst = arr[i], k = Rd(inst);
        char nm[96] = { 0 }; ReadStr(Rd(k + (DWORD)dm::off::CLASS_NAME), nm, 96);
        int cnt = 0; DWORD off = 0, offPos = 12; int stride = 16;
        DWORD fields = FindFieldsArray(k, &cnt, &off, &stride, &offPos);
        fprintf(fp, "\n# inst=%08X klass=%08X name=%s fields@+0x%X count=%d stride=%d\n",
                inst, k, nm[0] ? nm : "?", off, cnt, stride);
        for (int j = 0; fields && j < cnt; ++j) {
            DWORD ent = fields + j * stride;
            char fn[96] = { 0 }; ReadStr(Rd(ent), fn, 96);
            DWORD fo = offPos ? Rd(ent + offPos) : 0;
            fprintf(fp, "%-46s 0x%X\n", fn, fo);
        }
    }
    fclose(fp);
    diag::DLOGI("D182", "堆实例字段已导出 -> %s", outPath);
    return n > 0;
}

bool ProbeSubObjects(const char* outPath) {
    DWORD inst = g_inst;
    if (!inst) { diag::DLOGE("D183", "Inst 为空，无法探测"); return false; }
    FILE* fp = nullptr;
    if (fopen_s(&fp, outPath, "w") != 0 || !fp) return false;
    fprintf(fp, "# instance=%08X  解码前 8 个 EncFloat（每项 raw=值^keys[idx]）\n", inst);
    fprintf(fp, "# raw = 加密后的 32 位值；浮点 = 用 keys[idx] 异或后解释为 float\n");

    for (DWORD off = 0x30; off <= 0x240; off += 4) {
        DWORD sub = Rd(inst + off);
        if (!Readable(sub, dm::sz::SUBOBJ)) continue;
        fprintf(fp, "\n[0x%03X] -> %08X :", off, sub);
        for (int i = 0; i < 8; ++i) {
            DWORD a = sub + i * 8;              // EncFloat 8 字节对齐
            if (!Readable(a, 8)) break;
            char tmp[64];
            float v = DecF(a);
            _snprintf_s(tmp, sizeof(tmp), _TRUNCATE, " %8.2f", v);
            fprintf(fp, "%s", tmp);
        }
        fprintf(fp, "\n");
    }
    // Movement 明细：已知 0x9C 有效，逐偏移解码 16 项，确认 speed/rotation/jump 位置
    DWORD mv = Rd(inst + PC_MOVE);
    fprintf(fp, "\n===== Movement @0x%X (inst+0x%X) 明细 =====\n", mv, PC_MOVE);
    if (Readable(mv, dm::sz::SUBOBJ)) {
        for (int i = 0; i < 16; ++i) {
            DWORD a = mv + i * 8;
            if (!Readable(a, 8)) break;
            float v = DecF(a);
            DWORD raw = Rd(a);
            int idx = RdB(a + 4);
            fprintf(fp, "  +0x%02X  raw=%08X idx=%3d  float=%12.4f\n", i * 8, raw, idx, v);
        }
    } else {
        fprintf(fp, "  （0x9C 指针不可读）\n");
    }

    fclose(fp);
    diag::DLOGI("D184", "子对象探测完成 -> %s", outPath);
    return true;
}

typedef void* (*fn_domain_get)();
typedef void* (*fn_thread_attach)(void*);
typedef void* (*fn_class_from_name)(void*, const char*, const char*);
typedef void* (*fn_domain_assembly_open)(void*, const char*);
typedef const char* (*fn_class_get_name)(void*);

bool ProbeIl2cppApi(char* out, int cap) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) { _snprintf_s(out, cap, _TRUNCATE, "GameAssembly 未加载"); return false; }

    fn_domain_get p_domain = (fn_domain_get)GetProcAddress(ga, "il2cpp_domain_get");
    fn_thread_attach p_attach = (fn_thread_attach)GetProcAddress(ga, "il2cpp_thread_attach");
    fn_class_from_name p_cfn = (fn_class_from_name)GetProcAddress(ga, "il2cpp_class_from_name");
    fn_domain_assembly_open p_dao = (fn_domain_assembly_open)GetProcAddress(ga, "il2cpp_domain_assembly_open");
    fn_class_get_name p_cname = (fn_class_get_name)GetProcAddress(ga, "il2cpp_class_get_name");

    int have = (p_domain ? 1 : 0) + (p_attach ? 1 : 0) + (p_cfn ? 1 : 0) + (p_dao ? 1 : 0) + (p_cname ? 1 : 0);
    _snprintf_s(out, cap, _TRUNCATE,
                "il2cpp API: domain=%d attach=%d class_from_name=%d asm_open=%d class_name=%d (共 %d/5)",
                p_domain != nullptr, p_attach != nullptr, p_cfn != nullptr, p_dao != nullptr, p_cname != nullptr, have);
    diag::DLOGI("D220", "%s", out);
    return have == 5;
}

static bool ClassNameHas(DWORD klass, const char* kw) {
    if (!Readable(klass, dm::sz::CLASS)) return false;
    char nm[96] = { 0 };
    if (!ReadStr(Rd(klass + (DWORD)dm::off::CLASS_NAME), nm, 96)) return false;
    return strstr(nm, kw) != nullptr;
}

int ScanByKeyword(const char* kw, DWORD* out, int cap) {
    int found = 0;
    DWORD addr = 0x00010000, limit = 0x7FFF0000;
    MEMORY_BASIC_INFORMATION mbi;
    while (addr < limit && found < cap) {
        if (!VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi))) break;
        DWORD base = (DWORD)(uintptr_t)mbi.BaseAddress, size = (DWORD)mbi.RegionSize;
        bool okProt = (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)) != 0;
        bool ours = (base >= g_base && base < g_base + g_size);
        if (mbi.State == MEM_COMMIT && okProt && !ours && size >= 0x1000 && size <= 0x4000000) {
            __try {
                for (DWORD q = base; q + 8 < base + size && found < cap; q += 4) {
                    DWORD k = *(DWORD*)q;
                    if (k < 0x1000000 || k >= 0x7FFF0000 || (k & 3)) continue;
                    __try {
                        if (ClassNameHas(k, kw)) out[found++] = q;
                    } __except (EXCEPTION_EXECUTE_HANDLER) {}
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        DWORD next = base + size;
        if (next <= addr) break;
        addr = next;
    }
    return found;
}

bool DumpKeywordObjects(const char* kw, const char* outPath) {
    DWORD arr[10];
    int n = ScanByKeyword(kw, arr, 10);
    FILE* fp = nullptr;
    if (fopen_s(&fp, outPath, "w") != 0 || !fp) return false;
    fprintf(fp, "# keyword=%s 命中 %d 个对象\n", kw, n);
    for (int i = 0; i < n; ++i) {
        DWORD obj = arr[i], k = Rd(obj);
        char nm[96] = { 0 }; ReadStr(Rd(k + (DWORD)dm::off::CLASS_NAME), nm, 96);
        fprintf(fp, "\n=== [%d] obj=%08X klass=%08X name=%s ===\n", i, obj, k, nm[0] ? nm : "?");
        for (DWORD off = 0x08; off <= 0xC0; off += 4) {
            if (!Readable(obj + off, 4)) break;
            DWORD raw = Rd(obj + off);
            float f = 0.0f; memcpy(&f, &raw, 4);
            const char* note = "";
            if (f > 0.0f && f < 100000.0f) note = "float?";
            if (raw > 0x1000000 && raw < 0x7FFF0000 && !(raw & 3)) note = "ptr?";
            fprintf(fp, "  +0x%03X  raw=%08X  float=%12.3f  %s\n", off, raw, f, note);
        }
    }
    fclose(fp);
    diag::DLOGI("D230", "关键字 %s 命中 %d 个 -> %s", kw, n, outPath);
    return n > 0;
}
}

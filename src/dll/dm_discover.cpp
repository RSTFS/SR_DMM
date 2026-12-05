// dm_discover.cpp - 类槽位、static_fields、实例的发现：PE 解析、已知 RVA 优先、按名兜底。
// 这一层的全部失败都只记日志返回 false，绝不写内存。
#include "dm_ptr.h"
#include "dm_ptr_internal.h"
#include "dm_diag.h"
#include "dm_il2cpp.h"
#include "../core/dm_enc.h"
#include <string.h>

namespace ptrmode {

DWORD g_pcKlass = 0;


bool InitModule() {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) { diag::DLOGT("D299", "GameAssembly 未加载"); return false; }
    g_base = (DWORD)(uintptr_t)ga;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)g_base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) { diag::DLOGE("D060b", "PE 头异常"); return false; }
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(g_base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) { diag::DLOGE("D061", "NT 头异常"); return false; }
    g_size = nt->OptionalHeader.SizeOfImage;
    diag::DLOGI("D021", "base=%08X size=%X", g_base, g_size);
    return true;
}

static char  g_dbgName[5][32];
static int   g_dbgCount = 0;

bool FindSlotByName(const char* want, DWORD* outSlot) {
    __try {
    if (!g_base) return false;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)g_base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(g_base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);

    for (WORD si = 0; si < nt->FileHeader.NumberOfSections; ++si) {
        if (!(sec[si].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;   // 只扫代码节
        const BYTE* p = (const BYTE*)(g_base + sec[si].VirtualAddress);
        DWORD n = sec[si].Misc.VirtualSize ? sec[si].Misc.VirtualSize : sec[si].SizeOfRawData;
        if (n > g_size) n = g_size;

        for (DWORD i = 0; i + 9 < n; ++i) {
            DWORD slot = 0;
            bool hit = false;
            if (p[i] == 0xA1 && p[i+5] == 0x8B && p[i+6] == 0x40 && p[i+7] == 0x5C) {
                memcpy(&slot, p + i + 1, 4); hit = true;
            } else if (p[i] == 0x8B && p[i+1] == 0x0D && p[i+6] == 0x8B && p[i+7] == 0x41 && p[i+8] == 0x5C) {
                memcpy(&slot, p + i + 2, 4); hit = true;
            } else if (p[i] == 0x8B && p[i+1] == 0x15 && p[i+6] == 0x8B && p[i+7] == 0x42 && p[i+8] == 0x5C) {
                memcpy(&slot, p + i + 2, 4); hit = true;
            }
            if (!hit) continue;
            if (!InRange(slot, 4)) continue;
            DWORD klass = 0;
            __try { klass = *(DWORD*)slot; } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!Readable(klass, dm::sz::CLASS_MINI)) continue;
            if (ClassNameIs(klass, want)) { *outSlot = slot; return true; }
            if (g_dbgCount < 5) {
                DWORD np = 0;
                __try { np = *(DWORD*)(klass + 8); } __except (EXCEPTION_EXECUTE_HANDLER) { np = 0; }
                g_dbgName[g_dbgCount][0] = 0;
                if (np) __try {
                    for (int k = 0; k < 31; ++k) {
                        char ch = ((const char*)np)[k];
                        g_dbgName[g_dbgCount][k] = ch;
                        if (!ch) break;
                    }
                } __except (EXCEPTION_EXECUTE_HANDLER) { g_dbgName[g_dbgCount][0] = 0; }
                g_dbgName[g_dbgCount][31] = 0;
                g_dbgCount++;
            }
        }
    }
    return false;

    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 已知槽位 RVA（来自历史成功日志换算），优先尝试，命中即用
bool TryKnownRva(const char* want, const DWORD* rvas, int n, DWORD* outSlot) {
    __try {
    for (int i = 0; i < n; ++i) {
        DWORD slot = g_base + rvas[i];
        if (!InRange(slot, 4)) continue;
        DWORD klass = Rd(slot);
        if (!Readable(klass, dm::sz::CLASS_MINI)) continue;
        if (ClassNameIs(klass, want)) {
            diag::DLOGI("D031", "%s 命中已知 RVA 0x%X (slot=%08X klass=%08X)", want, rvas[i], slot, klass);
            *outSlot = slot;
            return true;
        }
        diag::DLOGT("D031e", "%s RVA 0x%X 校验失败 (klass=%08X)", want, rvas[i], klass);
    }
    return false;

    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool InitKeys() {
    if (!g_base) return false;
    DWORD slot = 0;
    static const DWORD kKeyRva[] = { dm::off::KEYFACTORY_CLASS_SLOT_RVA_LEGACY, dm::off::KEYFACTORY_CLASS_SLOT_RVA };
    if (!TryKnownRva("KeyFactory", kKeyRva, 2, &slot)) {
        if (!FindSlotByName("KeyFactory", &slot)) {
            diag::DLOGE("D040e", "未找到 KeyFactory（候选: %s | %s | %s）",
                        g_dbgName[0], g_dbgName[1], g_dbgName[2]);
            return false;
        }
    }
    DWORD klass = Rd(slot);
    DWORD sf = Rd(klass + SF_OFF);
    diag::DLOGI("D022b", "KeyFactory 槽位=%08X klass=%08X sf=%08X", slot, klass, sf);
    if (!Readable(sf, dm::sz::SF_PROBE)) { diag::DLOGE("D022", "static_fields 不可读 %08X", sf); return false; }

    // 不再依赖固定偏移：在静态字段里找 "长度合理的 int[]"，其 max_length 与 MaxKeyIndex 一致
    uint8_t maxIdx = RdB(sf);                       // 0x0 = MaxKeyIndex
    diag::DLOGI("D022c", "MaxKeyIndex=%u  静态字段: %08X %08X %08X %08X %08X %08X %08X %08X",
                maxIdx, Rd(sf), Rd(sf+4), Rd(sf+8), Rd(sf+0xC),
                Rd(sf+0x10), Rd(sf+0x14), Rd(sf+0x18), Rd(sf+0x1C));

    // 数组对象布局：klass@0, monitor@4, bounds@8, max_length@0xC, **元素内联@0x10**
    for (DWORD off = 4; off <= 0x3C; off += 4) {
        DWORD arr = Rd(sf + off);
        if (!Readable(arr, dm::sz::ARRAY)) continue;
        DWORD len = Rd(arr + ARR_LEN);
        if (len < 8 || len > 4096) continue;

        // 校验：arr 的 klass 名字应以 "Int32[]" 结尾，排除 s_Random 之类的普通对象
        DWORD arrKlass = Rd(arr);
        char kname[40] = { 0 };
        if (Readable(arrKlass, dm::sz::CLASS_MINI)) {
            DWORD np = Rd(arrKlass + 8);
            if (Readable(np, 4)) __try {
                for (int k = 0; k < 39; ++k) { char ch = ((const char*)np)[k]; kname[k] = ch; if (!ch) break; }
            } __except (EXCEPTION_EXECUTE_HANDLER) { kname[0] = 0; }
        }
        bool isInt = (strstr(kname, "Int32[]") != nullptr);
        diag::DLOGT("D041", "off=0x%X arr=%08X len=%u klass=%s%s",
                    off, arr, len, kname[0] ? kname : "?", isInt ? " [OK]" : "");
        if (!isInt) continue;

        g_keys = arr + ARR_DATA;                       // 元素内联，不再解引用
        // MaxKeyIndex 必须 <= 数组长度，否则 DecF/EncF 会按 idx 越界读密钥表
        uint8_t safe = maxIdx ? maxIdx : (uint8_t)(len > 255 ? 255 : len);
        if (safe > len) { diag::DLOGE("D040c", "MaxKeyIndex=%u > 数组长度=%u，已截断", safe, len); safe = (uint8_t)len; }
        if (!safe) { diag::DLOGE("D040d", "密钥索引上限为 0，放弃"); return false; }
        g_maxIdx = safe;
        diag::DLOGI("D040", "偏移=0x%X arr=%08X len=%u inline=%08X maxIdx=%u",
                    off, arr, len, g_keys, g_maxIdx);
        diag::DLOGI("D040b", "keys[0..3]=%08X %08X %08X %08X",
                    Rd(g_keys), Rd(g_keys + 4), Rd(g_keys + 8), Rd(g_keys + 12));
        return true;
    }
    diag::DLOGE("D044", "静态字段里没找到合法 int[]（maxIdx=%u）", maxIdx);
    return false;
}

// \u5728\u53ef\u5199\u6570\u636e\u6bb5\u91cc\u626b\u63cf"\u503c\u7b49\u4e8e value \u7684 DWORD"\u2014\u2014\u6bd4\u6309\u7c7b\u540d\u5339\u914d\u53ef\u9760\u5f97\u591a
// \u7528\u4e8e\u627e\u5230 "\u6301\u6709\u8be5 klass \u6307\u9488\u7684\u9759\u6001\u5b57\u6bb5\u69fd\u4f4d"
bool FindSlotByValue(DWORD value, DWORD* outSlot) {
    __try {
    if (!g_base || !value) return false;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)g_base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(g_base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        DWORD ch = sec[i].Characteristics;
        if (!(ch & IMAGE_SCN_MEM_WRITE)) continue;      // \u53ea\u770b\u53ef\u5199\u6bb5
        if (ch & IMAGE_SCN_MEM_EXECUTE) continue;       // \u8df3\u8fc7\u4ee3\u7801\u6bb5
        DWORD start = g_base + sec[i].VirtualAddress;
        DWORD len = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        if (!len) continue;
        for (DWORD a = start; a + 4 <= start + len; a += 4) {
            DWORD v = 0;
            __try { v = *(DWORD*)a; } __except (EXCEPTION_EXECUTE_HANDLER) { break; }
            if (v != value) continue;
            if (!Readable(value, dm::sz::CLASS_MINI)) continue;
            *outSlot = a;
            diag::DLOGI("D031f", "\u6309\u503c\u547d\u4e2d\u69fd\u4f4d %08X (klass=%08X)", a, value);
            return true;
        }
    }
    return false;

    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool FindPcSlot() {
    DWORD slot = 0;
    static const DWORD kPcRva[] = { dm::off::PLAYERCONTROLLER_CLASS_SLOT_RVA };
    bool ok = TryKnownRva("PlayerController", kPcRva, 1, &slot);
    if (!ok) ok = FindSlotByName("PlayerController", &slot);
    if (!ok) {
        extern DWORD ga_class();
        DWORD k = ga_class();
        if (k) ok = FindSlotByValue(k, &slot);
    }
    if (!ok) {
            // D311 throttle: 每 10 秒最多一条，避免 200ms 刷屏
            static DWORD s311 = 0; DWORD n311 = GetTickCount();
            if (n311 - s311 > 10000) { s311 = n311;
diag::DLOGE("D031e", "未找到 PlayerController 类槽位（候选: %s | %s | %s）",
                g_dbgName[0], g_dbgName[1], g_dbgName[2]); }
        return false;
    }
    g_pcSlot = slot;
    diag::DLOGI("D031", "PlayerController 槽位=%08X klass=%08X", slot, Rd(slot));
    return true;
}

bool InitInst() {
    // 优先用 il2cpp 直接取类指针：不依赖 PE 扫描与猜 RVA
    // 类指针只能在主线程（游戏自己的线程）通过 il2cpp 取，
    // 否则 GC 会因为“无法挂起未附着线程”而 fatal。本函数只读内存。
    DWORD klass = g_pcKlass;
    if (!klass && g_pcSlot) klass = Rd(g_pcSlot);
    if (!klass) return false;
    if (!Readable(klass, dm::sz::CLASS)) return false;
    DWORD sf = Rd(klass + SF_OFF);
    if (!Readable(sf, PC_INST + 4)) return false;
    static bool dumped = false;
    if (!dumped) {
        dumped = true;
        #if DM_VERBOSE
diag::DLOGI("D030b", "PC sf=%08X [0..3C]:", sf);
        diag::DLOGI("D030c", "  %08X %08X %08X %08X  %08X %08X %08X %08X",
                    Rd(sf), Rd(sf+4), Rd(sf+8), Rd(sf+0xC),
                    Rd(sf+0x10), Rd(sf+0x14), Rd(sf+0x18), Rd(sf+0x1C));
        diag::DLOGI("D030d", "  %08X %08X %08X %08X  %08X %08X %08X %08X",
                    Rd(sf+0x20), Rd(sf+0x24), Rd(sf+0x28), Rd(sf+0x2C),
                    Rd(sf+0x30), Rd(sf+0x34), Rd(sf+0x38), Rd(sf+0x3C));
#endif

    }
    DWORD inst = Rd(sf + PC_INST);
    if (!Readable(inst, dm::sz::INST)) return false;
    g_inst = inst;
    diag::DLOGI("D030", "Inst=%08X", inst);
    return true;
}
}  // namespace ptrmode

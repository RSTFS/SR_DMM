// dm_ptr.cpp - 纯指针模式：只按 模块基址+RVA 读写，不调用任何 il2cpp API
// 这样就避开了 thread_attach / domain / GC 这些在 ACE 环境下容易崩的调用
#include "dm_ptr.h"
#include "../shared/dm_shared.h"
#include "dm_diag.h"
#include <stdio.h>
#include <string.h>

namespace ptrmode {
namespace {

DWORD   g_base = 0, g_size = 0, g_keys = 0, g_inst = 0, g_pcSlot = 0;
uint8_t g_maxIdx = 0;
// 唯一写闸门：布局不匹配 / 只读诊断时置 1，此后所有写入（EncF / EncBoolField）直接拒绝。
// 放在最底层，任何上层路径（功能写入、自检、扫描、探针）都绕不过去。
volatile long g_ro = 0;

const DWORD KEYFACTORY_SLOT_RVA = 0x60BBE90;   // KeyFactory 的 Il2CppClass* 槽位（dump 常量）
const DWORD SF_S_RANDOM    = 0x04;
const DWORD SF_BYTE_KEYS   = 0x08;
const DWORD SF_INT_KEYS    = 0x0C;   // KeyFactory 静态字段 s_IntXorKey
const DWORD ARR_LEN  = 0x0C;          // Il2CppArray::max_length
const DWORD ARR_DATA = 0x10;          // Il2CppArray 数据起点

DWORD PC_INST = PC_OFF_INST;
// 运行时可变偏移（可被自动校准覆盖）
DWORD PC_MOVE   = PC_OFF_MOVE;
DWORD PC_VIEW   = PC_OFF_VIEW;
DWORD PC_BATTLE = PC_OFF_BATTLE;
DWORD PC_TALENT = PC_OFF_TALENT;
DWORD OFF_LIFE  = DMM_BAT_LIFE;      // Battle+0x10=当前生命, +0x18=上限（探针实测）
DWORD OFF_MAXLIFE = DMM_BAT_MAX_LIFE;
const DWORD MOV_SPEED = DMM_MOV_SPEED, VIEW_FOG = DMM_VIEW_FOG,
            BAT_LIFE  = DMM_BAT_LIFE,  BAT_MAXLIFE = DMM_BAT_MAX_LIFE;

bool InRange(DWORD a, DWORD n) { return a >= g_base && (a + n) >= a && (a + n) <= g_base + g_size; }

// Il2CppClass / Inst / 子对象都分配在 il2cpp 堆上，不在模块范围内，
// 所以只能用"页可读"判断，不能用模块区间判断。
bool Readable(DWORD a, DWORD n) {
    if (!a || !n) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((LPCVOID)a, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    DWORD end = (DWORD)mbi.BaseAddress + mbi.RegionSize;
    return (a + n) <= end;
}
bool CanRead(DWORD a, DWORD n) { return Readable(a, n); }

// 可读 ≠ 可写：PAGE_READONLY 能读但一写就 AV。过去 EncF 只判 CanRead 就裸写，
// 一旦游戏把属性页改成只读（换局/GC 重排），写入会直接在游戏进程里抛访问违例。
bool Writable(DWORD a, DWORD n) {
    if (!a || !n) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((LPCVOID)a, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    const DWORD kWrite = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (!(mbi.Protect & kWrite)) return false;
    DWORD end = (DWORD)mbi.BaseAddress + mbi.RegionSize;
    return (a + n) <= end;
}

// 所有写内存的唯一出口：先判可写，再 SEH 兜住 VirtualQuery 与写入之间的竞态
bool Wr32(DWORD a, DWORD v) {
    if (!Writable(a, 4)) return false;
    __try { *(DWORD*)a = v; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool WrB(DWORD a, uint8_t v) {
    if (!Writable(a, 1)) return false;
    __try { *(uint8_t*)a = v; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

DWORD Rd(DWORD a) {
    if (!CanRead(a, 4)) return 0;
    // VirtualQuery 与解引用之间可能被 il2cpp GC 释放，必须 SEH 兜底
    __try { return *(DWORD*)a; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
uint8_t RdB(DWORD a) {
    if (!CanRead(a, 1)) return 0;
    __try { return *(uint8_t*)a; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

bool ClassNameIs(DWORD klass, const char* want) {
    if (!Readable(klass, 0x10)) return false;
    DWORD namePtr = Rd(klass + 8);
    if (!namePtr) return false;
    __try {
        const char* nm = (const char*)namePtr;
        for (int i = 0; i < 64; ++i) {
            if (!want[i]) return nm[i] == 0;
            if (nm[i] != want[i]) return false;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return false;
}

} // namespace

DWORD Inst()    { return g_inst; }
DWORD Base()    { return g_base; }
uint8_t MaxIdx(){ return g_maxIdx; }
DWORD KeysPtr() { return g_keys; }
DWORD ReadPtr(DWORD a) { return Readable(a, 4) ? Rd(a) : 0; }

bool Ready()    { return g_inst != 0 && g_keys != 0 && g_maxIdx != 0; }

bool InitModule() {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) { diag::DLOGT("D299", "GameAssembly 未加载"); return false; }
    g_base = (DWORD)(uintptr_t)ga;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)g_base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) { diag::DLOGE("D298", "PE 头异常"); return false; }
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(g_base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) { diag::DLOGE("D297", "NT 头异常"); return false; }
    g_size = nt->OptionalHeader.SizeOfImage;
    diag::DLOGI("D300", "base=%08X size=%X", g_base, g_size);
    return true;
}

static char  g_dbgName[5][32];
static int   g_dbgCount = 0;

static bool FindSlotByName(const char* want, DWORD* outSlot) {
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
            if (!Readable(klass, 0x10)) continue;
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
}


// 已知槽位 RVA（来自历史成功日志换算），优先尝试，命中即用
static bool TryKnownRva(const char* want, const DWORD* rvas, int n, DWORD* outSlot) {
    for (int i = 0; i < n; ++i) {
        DWORD slot = g_base + rvas[i];
        if (!InRange(slot, 4)) continue;
        DWORD klass = Rd(slot);
        if (!Readable(klass, 0x10)) continue;
        if (ClassNameIs(klass, want)) {
            diag::DLOGI("D162", "%s 命中已知 RVA 0x%X (slot=%08X klass=%08X)", want, rvas[i], slot, klass);
            *outSlot = slot;
            return true;
        }
        diag::DLOGT("D163", "%s RVA 0x%X 校验失败 (klass=%08X)", want, rvas[i], klass);
    }
    return false;
}

bool InitKeys() {
    if (!g_base) return false;
    DWORD slot = 0;
    static const DWORD kKeyRva[] = { 0x60CBE90, 0x60BBE90 };
    if (!TryKnownRva("KeyFactory", kKeyRva, 2, &slot)) {
        if (!FindSlotByName("KeyFactory", &slot)) {
            diag::DLOGE("D301", "未找到 KeyFactory（候选: %s | %s | %s）",
                        g_dbgName[0], g_dbgName[1], g_dbgName[2]);
            return false;
        }
    }
    DWORD klass = Rd(slot);
    DWORD sf = Rd(klass + SF_OFF);
    diag::DLOGI("D302b", "KeyFactory 槽位=%08X klass=%08X sf=%08X", slot, klass, sf);
    if (!Readable(sf, 0x40)) { diag::DLOGE("D302", "static_fields 不可读 %08X", sf); return false; }

    // 不再依赖固定偏移：在静态字段里找 "长度合理的 int[]"，其 max_length 与 MaxKeyIndex 一致
    uint8_t maxIdx = RdB(sf);                       // 0x0 = MaxKeyIndex
    diag::DLOGI("D302c", "MaxKeyIndex=%u  静态字段: %08X %08X %08X %08X %08X %08X %08X %08X",
                maxIdx, Rd(sf), Rd(sf+4), Rd(sf+8), Rd(sf+0xC),
                Rd(sf+0x10), Rd(sf+0x14), Rd(sf+0x18), Rd(sf+0x1C));

    // 数组对象布局：klass@0, monitor@4, bounds@8, max_length@0xC, **元素内联@0x10**
    for (DWORD off = 4; off <= 0x3C; off += 4) {
        DWORD arr = Rd(sf + off);
        if (!Readable(arr, 0x18)) continue;
        DWORD len = Rd(arr + ARR_LEN);
        if (len < 8 || len > 4096) continue;

        // 校验：arr 的 klass 名字应以 "Int32[]" 结尾，排除 s_Random 之类的普通对象
        DWORD arrKlass = Rd(arr);
        char kname[40] = { 0 };
        if (Readable(arrKlass, 0x10)) {
            DWORD np = Rd(arrKlass + 8);
            if (Readable(np, 4)) __try {
                for (int k = 0; k < 39; ++k) { char ch = ((const char*)np)[k]; kname[k] = ch; if (!ch) break; }
            } __except (EXCEPTION_EXECUTE_HANDLER) { kname[0] = 0; }
        }
        bool isInt = (strstr(kname, "Int32[]") != nullptr);
        diag::DLOGT("D303b", "off=0x%X arr=%08X len=%u klass=%s%s",
                    off, arr, len, kname[0] ? kname : "?", isInt ? " [OK]" : "");
        if (!isInt) continue;

        g_keys = arr + ARR_DATA;                       // 元素内联，不再解引用
        // MaxKeyIndex 必须 <= 数组长度，否则 DecF/EncF 会按 idx 越界读密钥表
        uint8_t safe = maxIdx ? maxIdx : (uint8_t)(len > 255 ? 255 : len);
        if (safe > len) { diag::DLOGE("D305c", "MaxKeyIndex=%u > 数组长度=%u，已截断", safe, len); safe = (uint8_t)len; }
        if (!safe) { diag::DLOGE("D305d", "密钥索引上限为 0，放弃"); return false; }
        g_maxIdx = safe;
        diag::DLOGI("D305", "偏移=0x%X arr=%08X len=%u inline=%08X maxIdx=%u",
                    off, arr, len, g_keys, g_maxIdx);
        diag::DLOGI("D305b", "keys[0..3]=%08X %08X %08X %08X",
                    Rd(g_keys), Rd(g_keys + 4), Rd(g_keys + 8), Rd(g_keys + 12));
        return true;
    }
    diag::DLOGE("D304", "静态字段里没找到合法 int[]（maxIdx=%u）", maxIdx);
    return false;
}

bool FindPcSlot() {
    DWORD slot = 0;
    static const DWORD kPcRva[] = { 0x60D8FBC };
    if (!TryKnownRva("PlayerController", kPcRva, 1, &slot) && !FindSlotByName("PlayerController", &slot)) {
        diag::DLOGE("D311", "未找到 PlayerController 类槽位（候选: %s | %s | %s）",
                g_dbgName[0], g_dbgName[1], g_dbgName[2]);
        return false;
    }
    g_pcSlot = slot;
    diag::DLOGI("D310", "PlayerController 槽位=%08X klass=%08X", slot, Rd(slot));
    return true;
}

bool InitInst() {
    if (!g_pcSlot) return false;
    DWORD klass = Rd(g_pcSlot);
    if (!Readable(klass, 0x60)) return false;
    DWORD sf = Rd(klass + SF_OFF);
    if (!Readable(sf, PC_INST + 4)) return false;
    static bool dumped = false;
    if (!dumped) {
        dumped = true;
        diag::DLOGI("D311b", "PC sf=%08X [0..3C]:", sf);
        diag::DLOGI("D311c", "  %08X %08X %08X %08X  %08X %08X %08X %08X",
                    Rd(sf), Rd(sf+4), Rd(sf+8), Rd(sf+0xC),
                    Rd(sf+0x10), Rd(sf+0x14), Rd(sf+0x18), Rd(sf+0x1C));
        diag::DLOGI("D311d", "  %08X %08X %08X %08X  %08X %08X %08X %08X",
                    Rd(sf+0x20), Rd(sf+0x24), Rd(sf+0x28), Rd(sf+0x2C),
                    Rd(sf+0x30), Rd(sf+0x34), Rd(sf+0x38), Rd(sf+0x3C));
    }
    DWORD inst = Rd(sf + PC_INST);
    if (!Readable(inst, 0x300)) return false;
    g_inst = inst;
    diag::DLOGI("D312", "Inst=%08X", inst);
    return true;
}

namespace {
float DecF(DWORD a) {
    DWORD raw = Rd(a);
    uint8_t idx = RdB(a + 4);
    if (!raw && !idx) return 0.0f;
    if (idx >= g_maxIdx) return 0.0f;
    DWORD key = Rd(g_keys + idx * 4);
    DWORD bits = raw ^ key;
    float f = 0.0f; memcpy(&f, &bits, 4); return f;
}
bool EncF(DWORD a, float v) {
    if (g_ro) return false;                    // 只读闸门：一处拦住全部浮点写入
    if (!CanRead(a, 8) || !g_maxIdx) return false;
    // 用"当前 idx"对应的密钥重新编码 raw，只做一次 4 字节写入：
    // 这样 (raw, idx) 永远自洽，游戏线程不会读到中间态
    uint8_t idx = RdB(a + 4);
    if (idx >= g_maxIdx) idx = 0;
    DWORD key = Rd(g_keys + idx * 4);
    DWORD bits = 0; memcpy(&bits, &v, 4);
    DWORD raw = bits ^ key;
    return Wr32(a, raw);       // 原子写（32 位对齐）+ 可写判定 + SEH
}
bool Props(DWORD& mv, DWORD& vw, DWORD& bt) {
    mv = Rd(g_inst + PC_MOVE);
    vw = Rd(g_inst + PC_VIEW);
    bt = Rd(g_inst + PC_BATTLE);
    return mv && vw && bt;
}
}

float Life()    { if (!g_inst) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(b, 0x20) ? DecF(b + OFF_LIFE) : 0.0f; }
float MaxLife() { if (!g_inst) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(b, 0x20) ? DecF(b + OFF_MAXLIFE) : 0.0f; }
float Speed()   { if (!g_inst) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(m, 0x10) ? DecF(m + MOV_SPEED) : 0.0f; }
float Fog()     { if (!g_inst) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(v, 0x20) ? DecF(v + VIEW_FOG) : 0.0f; }

float SpeedResult() {
    if (!g_inst) return 0.0f;
    DWORD m = Rd(g_inst + PC_MOVE);
    return Readable(m, 0x40) ? DecF(m + 0x08) : 0.0f;
}

bool SetSpeed(float x) { if (!g_inst) return false; DWORD m, v, b; Props(m, v, b); return Readable(m, 0x10) && EncF(m + MOV_SPEED, x); }
bool SetFog(float x)   { if (!g_inst) return false; DWORD m, v, b; Props(m, v, b); return Readable(v, 0x20) && EncF(v + VIEW_FOG, x); }
bool SetLife(float x)  { if (!g_inst) return false; DWORD m, v, b; Props(m, v, b); return Readable(b, 0x20) && EncF(b + OFF_LIFE, x); }


// ---- 扩展读写（第 2 批功能）----
static bool HasAll() { return g_inst != 0 && g_keys != 0 && g_maxIdx != 0; }

float CameraHeight() { if (!HasAll()) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(v, 0x20) ? DecF(v + 0x08) : 0.0f; }
float HidingDist()   { if (!HasAll()) return 0.0f; DWORD m, v, b; Props(m, v, b); return Readable(v, 0x20) ? DecF(v + 0x18) : 0.0f; }

bool SetCameraHeight(float x) { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(v, 0x20) && EncF(v + 0x08, x); }
bool SetHidingDist(float x)   { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(v, 0x20) && EncF(v + 0x18, x); }
bool SetSpeedUp(float x)      { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(m, 0x20) && EncF(m + 0x10, x); }
bool SetRotation(float x)     { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(m, 0x20) && EncF(m + 0x20, x); }
bool SetJumpVelocity(float x) { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(m, 0x40) && EncF(m + 0x28, x); }
bool SetJumpInterval(float x) { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(m, 0x40) && EncF(m + 0x38, x); }
bool SetMaxLife(float x)      { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return false; return Readable(b, 0x20) && EncF(b + OFF_MAXLIFE, x); }

float GetMaxLife2() { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(b, 0x20) ? DecF(b + 0x18) : 0.0f; }
float GetSpeedUp()  { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(m, 0x20) ? DecF(m + 0x10) : 0.0f; }
float GetRotation() { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(m, 0x20) ? DecF(m + 0x20) : 0.0f; }
float GetJumpVel()  { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(m, 0x40) ? DecF(m + 0x28) : 0.0f; }
float GetJumpIntv() { DWORD m, v, b; if (!HasAll() || !Props(m, v, b)) return 0.0f; return Readable(m, 0x40) ? DecF(m + 0x38) : 0.0f; }

// 天赋：PlayerController.m_TalentProperties @0xA8 -> door 0x8 / jailDoor 0x18 / lock 0x20 / trap? 用 0x8/0x18/0x20
bool SetTalent(int which, float x) {
    if (!HasAll()) return false;
    DWORD tal = Rd(g_inst + PC_TALENT);
    if (!Readable(tal, 0x40)) return false;
    DWORD off = (which == 0) ? 0x08 : (which == 1 ? 0x20 : 0x18);
    return EncF(tal + off, x);
}
float GetTalent(int which) {
    if (!HasAll()) return 0.0f;
    DWORD tal = Rd(g_inst + PC_TALENT);
    if (!Readable(tal, 0x40)) return 0.0f;
    DWORD off = (which == 0) ? 0x08 : (which == 1 ? 0x20 : 0x18);
    return DecF(tal + off);
}


// ---------------------------------------------------------------------------
// 对局内玩家枚举（静态 List<PlayerController>：+0x20 / +0x24 / +0x28）
// List 布局：_items@0x8  _size@0xC；数组：length@0xC  data@0x10
// ---------------------------------------------------------------------------
int PlayerCount() {
    if (!g_pcSlot) return 0;
    DWORD klass = Rd(g_pcSlot);
    DWORD sf = Rd(klass + SF_OFF);
    if (!Readable(sf, 0x30)) return 0;
    const DWORD cand[3] = { 0x20, 0x24, 0x28 };
    for (int i = 0; i < 3; ++i) {
        DWORD list = Rd(sf + cand[i]);
        if (!Readable(list, 0x14)) continue;
        DWORD items = Rd(list + 0x08);
        int   size = (int)Rd(list + 0x0C);
        if (!Readable(items, 0x14)) continue;
        if (size <= 0 || size > 64) continue;
        DWORD arrLen = Rd(items + ARR_LEN);
        if (arrLen < (DWORD)size) continue;
        return size;
    }
    return 0;
}

DWORD PlayerAt(int idx) {
    if (!g_pcSlot || idx < 0) return 0;
    DWORD klass = Rd(g_pcSlot);
    DWORD sf = Rd(klass + SF_OFF);
    if (!Readable(sf, 0x30)) return 0;
    const DWORD cand[3] = { 0x20, 0x24, 0x28 };
    for (int i = 0; i < 3; ++i) {
        DWORD list = Rd(sf + cand[i]);
        if (!Readable(list, 0x14)) continue;
        DWORD items = Rd(list + 0x08);
        int   size = (int)Rd(list + 0x0C);
        if (!Readable(items, 0x14) || size <= 0 || size > 64) continue;
        if (idx >= size) continue;
        DWORD p = Rd(items + ARR_DATA + idx * 4);
        if (Readable(p, 0x220)) return p;
    }
    return 0;
}

// 按对象读写（不影响 g_inst）
float LifeOf(DWORD pc)   { if (!Readable(pc, 0x220) || !g_keys) return 0.0f; DWORD b = Rd(pc + PC_BATTLE); return Readable(b, 0x20) ? DecF(b + OFF_LIFE) : 0.0f; }
float MaxLifeOf(DWORD pc){ if (!Readable(pc, 0x220) || !g_keys) return 0.0f; DWORD b = Rd(pc + PC_BATTLE); return Readable(b, 0x20) ? DecF(b + OFF_MAXLIFE) : 0.0f; }
float SpeedOf(DWORD pc)  { if (!Readable(pc, 0x220) || !g_keys) return 0.0f; DWORD m = Rd(pc + PC_MOVE);   return Readable(m, 0x20) ? DecF(m + MOV_SPEED) : 0.0f; }

bool SetSpeedOn(DWORD pc, float v) { if (!Readable(pc, 0x220)) return false; DWORD m = Rd(pc + PC_MOVE);   return Readable(m, 0x20) && EncF(m + MOV_SPEED, v); }
bool SetFogOn(DWORD pc, float v)   { if (!Readable(pc, 0x220)) return false; DWORD vw = Rd(pc + PC_VIEW);  return Readable(vw, 0x20) && EncF(vw + VIEW_FOG, v); }
bool SetJumpOn(DWORD pc, float v)  { if (!Readable(pc, 0x220)) return false; DWORD m = Rd(pc + PC_MOVE);   return Readable(m, 0x40) && EncF(m + 0x28, v); }
bool SetCamOn(DWORD pc, float v)   { if (!Readable(pc, 0x220)) return false; DWORD vw = Rd(pc + PC_VIEW);  return Readable(vw, 0x20) && EncF(vw + 0x08, v); }

// 取玩家自身是否本地（EncBool 在 0x201）
bool IsLocalOf(DWORD pc) {
    if (!Readable(pc, 0x220)) return false;
    uint8_t raw = RdB(pc + 0x201);
    uint8_t key = RdB(pc + 0x202);
    return (uint8_t)(raw ^ key) == 0x80;
}

bool SetFieldOn(DWORD pc, DWORD objSlot, DWORD fieldOff, float v) {
    if (!Readable(pc, 0x220)) return false;
    DWORD obj = Rd(pc + objSlot);
    if (!Readable(obj, fieldOff + 8)) return false;
    return EncF(obj + fieldOff, v);
}
float GetFieldOn(DWORD pc, DWORD objSlot, DWORD fieldOff) {
    if (!Readable(pc, 0x220)) return 0.0f;
    DWORD obj = Rd(pc + objSlot);
    if (!Readable(obj, fieldOff + 8)) return 0.0f;
    return DecF(obj + fieldOff);
}


// ---------------------------------------------------------------------------
// 运行时字段表导出：il2cpp 类字段偏移不在元数据里，只能从 Il2CppClass->fields 读
// Il2CppFieldInfo: name(4) type(4) parent(4) offset(4)
// ---------------------------------------------------------------------------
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
    const DWORD kFieldsOff = 0x40, kCountOff = 0xA8, kStride = 0x14, kOffIn = 0x0C;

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
    if (!Readable(klass, 0x60)) { diag::DLOGE("D176", "klass 指针无效"); return false; }

    FILE* fp = nullptr;
    if (fopen_s(&fp, outPath, "w") != 0 || !fp) return false;
    fprintf(fp, "# instance=%08X\n", g_inst);

    int level = 0;
    for (DWORD k = klass; k && level < 8; k = Rd(k + 0x2C), ++level) {   // parent @0x2C
        char nm[96] = { 0 };
        ReadStr(Rd(k + 0x8), nm, 96);                                    // name @0x8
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


// ---------------------------------------------------------------------------
// 堆扫描：按 klass->name 在堆里找 PlayerController 实例（Inst 静态字段不可靠时的兜底）
// ---------------------------------------------------------------------------
static bool ClassNameEquals(DWORD klass, const char* want) {
    if (!Readable(klass, 0x60)) return false;
    char nm[96] = { 0 };
    if (!ReadStr(Rd(klass + 8), nm, 96)) return false;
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
        char nm[96] = { 0 }; ReadStr(Rd(k + 8), nm, 96);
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


// ---------------------------------------------------------------------------
// 子对象探测：从实例出发，找出所有"指向可读对象"的槽位，解码其前若干个 EncFloat
// 用于确认 Movement / View / Battle / Talent 的真实偏移
// ---------------------------------------------------------------------------
bool ProbeSubObjects(const char* outPath) {
    DWORD inst = g_inst;
    if (!inst) { diag::DLOGE("D183", "Inst 为空，无法探测"); return false; }
    FILE* fp = nullptr;
    if (fopen_s(&fp, outPath, "w") != 0 || !fp) return false;
    fprintf(fp, "# instance=%08X  解码前 8 个 EncFloat（每项 raw=值^keys[idx]）\n", inst);
    fprintf(fp, "# raw = 加密后的 32 位值；浮点 = 用 keys[idx] 异或后解释为 float\n");

    for (DWORD off = 0x30; off <= 0x240; off += 4) {
        DWORD sub = Rd(inst + off);
        if (!Readable(sub, 0x80)) continue;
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
    if (Readable(mv, 0x80)) {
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

float DecField(DWORD a) { return Readable(a, 8) ? DecF(a) : 0.0f; }

void SetOffsets(DWORD mv, DWORD vw, DWORD bt, DWORD tl, DWORD life, DWORD maxlf) {
    if (mv) PC_MOVE = mv;
    if (vw) PC_VIEW = vw;
    if (bt) PC_BATTLE = bt;
    if (tl) PC_TALENT = tl;
    if (life) OFF_LIFE = life;
    if (maxlf) OFF_MAXLIFE = maxlf;
    diag::DLOGI("D210", "偏移覆盖: mv=0x%X view=0x%X battle=0x%X talent=0x%X life=0x%X max=0x%X",
                PC_MOVE, PC_VIEW, PC_BATTLE, PC_TALENT, OFF_LIFE, OFF_MAXLIFE);
}

DWORD GetMoveOff()   { return PC_MOVE; }
DWORD GetViewOff()   { return PC_VIEW; }
DWORD GetBattleOff() { return PC_BATTLE; }
DWORD GetTalentOff() { return PC_TALENT; }
DWORD GetLifeOff()   { return OFF_LIFE; }
DWORD GetMaxOff()    { return OFF_MAXLIFE; }


// ---------------------------------------------------------------------------
// C 阶段前置：探测 il2cpp 运行时 API 是否可用（只读，不做任何调用后写操作）
// ---------------------------------------------------------------------------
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


// ---------------------------------------------------------------------------
// 按类名关键字在堆里找对象，并把前 N 个 dword 按"float / int / 指针"三视图打印
// 用途：定位 FogView / MiniMap / Vision 这类可见性组件，改它们的半径/开关
// ---------------------------------------------------------------------------
static bool ClassNameHas(DWORD klass, const char* kw) {
    if (!Readable(klass, 0x60)) return false;
    char nm[96] = { 0 };
    if (!ReadStr(Rd(klass + 8), nm, 96)) return false;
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
        char nm[96] = { 0 }; ReadStr(Rd(k + 8), nm, 96);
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


// EncBool：2 字节 { byte raw; byte key }，真值约定 raw^key==0x80（按 m_IsLocalPlayer 实测）
bool DecBoolField(DWORD a) {
    if (!Readable(a, 2)) return false;
    uint8_t raw = RdB(a), key = RdB(a + 1);
    return (uint8_t)(raw ^ key) == 0x80;
}
bool EncBoolField(DWORD a, bool v) {
    if (g_ro) return false;                    // 同一道只读闸门
    if (!Readable(a, 2) || !Writable(a, 2)) return false;
    uint8_t key = 0;
    __try { key = ((const uint8_t*)a)[1]; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (key == 0) { key = 0xA5; if (!WrB(a + 1, key)) return false; }
    return WrB(a, (uint8_t)((v ? 0x80 : 0x00) ^ key));
}

void SetReadOnly(bool on) { InterlockedExchange(&g_ro, on ? 1 : 0); }
bool ReadOnly() { return g_ro != 0; }

} // namespace ptrmode
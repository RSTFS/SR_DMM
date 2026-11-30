// dm_probe.cpp - 导出与探测（从 dm_entry.cpp 抽出，逻辑未改）
#include "dm_probe.h"
#include "dm_bridge.h"
#include "dm_ptr.h"
#include "dm_il2cpp.h"
#include "dm_fieldmap.h"
#include "../core/dm_diag.h"
#include "../core/dm_enc.h"      // DM_DIAG 开关
#include <stdio.h>

void DumpBrms() {
    HMODULE brms = GetModuleHandleA("BRMS.dll");
    if (!brms) brms = GetModuleHandleA("brms.dll");
    if (!brms) { diag::DLOGE("D140", "BRMS 未加载"); BridgeLog("ERR BRMS 未加载"); return; }

    DWORD base = (DWORD)(uintptr_t)brms;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    DWORD size = nt->OptionalHeader.SizeOfImage;

    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\brms_dump_%lu.bin", OutDir(), GetCurrentProcessId());
    FILE* f = nullptr;
    if (fopen_s(&f, path, "wb") != 0 || !f) { BridgeLog("ERR 无法创建 BRMS dump"); return; }
    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    DWORD written = 0;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        DWORD va = sec[i].VirtualAddress;
        DWORD vs = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        if (!vs || va >= size) continue;
        if (va + vs > size) vs = size - va;
        __try { fwrite((const void*)(base + va), 1, vs, f); written += vs; }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    fclose(f);
    diag::DLOGI("D145", "BRMS dump %u 字节", written);
    BridgeLog("OK BRMS 已导出 %u KB", written / 1024);
}

void DumpIl2cppMetadata() {
    SYSTEM_INFO si; GetSystemInfo(&si);
    DWORD addr = (DWORD)(uintptr_t)si.lpMinimumApplicationAddress;
    DWORD maxA = (DWORD)(uintptr_t)si.lpMaximumApplicationAddress;
    while (addr < maxA) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi))) break;
        DWORD base = (DWORD)(uintptr_t)mbi.BaseAddress, size = (DWORD)mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && size > 0x100000) {
            __try {
                const BYTE* p = (const BYTE*)base;
                for (DWORD i = 0; i + 32 < size; i += 4) {
                    if (p[i] != 0xAF || p[i+1] != 0x1B || p[i+2] != 0xB1 || p[i+3] != 0xFA) continue;
                    int ver = *(const int*)(p + i + 4);
                    if (ver < 20 || ver > 40) continue;
                    DWORD len = size - i;
                    if (len > 96u * 1024 * 1024) len = 96u * 1024 * 1024;
                    char path[MAX_PATH];
                    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\il2cpp_meta_%lu.dat", OutDir(), GetCurrentProcessId());
                    FILE* f = nullptr;
                    if (fopen_s(&f, path, "wb") == 0 && f) {
                        fwrite(p + i, 1, len, f);
                        fclose(f);
                        diag::DLOGI("D150", "元数据 dump ver=%d %u 字节", ver, len);
                        BridgeLog("OK 元数据已导出 %u KB", len / 1024);
                        return;
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        DWORD next = base + size;
        if (next <= addr) break;
        addr = next;
    }
    diag::DLOGE("D151", "未找到 il2cpp 元数据特征");
    BridgeLog("ERR 未找到元数据特征");
}

void DoDumpFields() {
    char p1[MAX_PATH], p2[MAX_PATH];
    _snprintf_s(p1, sizeof(p1), _TRUNCATE, "%s\\fields_PlayerController.txt", OutDir());
    _snprintf_s(p2, sizeof(p2), _TRUNCATE, "%s\\fields_LocalPlayer.txt", OutDir());
    bool a = false;
    if (ptrmode::Inst()) a = ptrmode::DumpInstanceChain(p1);
    if (!a) a = ptrmode::DumpHeapInstances(p1);          // Inst 为空 -> 堆扫描
    if (!a) a = ptrmode::DumpClassFields("PlayerController", p1);
    if (ptrmode::Inst()) {
        char pp[MAX_PATH];
        _snprintf_s(pp, sizeof(pp), _TRUNCATE, "%s\\probe_subobjects.txt", OutDir());
        ptrmode::ProbeSubObjects(pp);
        BridgeLog("OK 子对象探测 -> probe_subobjects.txt");
    }
#if DM_DIAG
    if (ptrmode::Inst()) ProbeRuntimeObjects(ptrmode::Inst());   // 按字段名查运行时对象（meta 模块）
#endif
    bool b = ptrmode::DumpClassFields("LocalPlayerController", p2);
    if (!b) b = ptrmode::DumpClassFields("PlayerControllerLocal", p2);
    if (!b) b = ptrmode::DumpClassFields("SelfPlayerController", p2);
    if (a || b) BridgeLog("OK 字段表已导出");
    else        BridgeLog("ERR 字段表导出失败（类槽位未找到）");
}

#if DM_DIAG
// 运行时移动对象探针：m_Body / m_SpeedForAnimator / m_PlayerForceMove
// 这三个是玩家身上的"运行时"对象，不是配置快照
void ProbeRuntimeObjects(DWORD pc) {
    if (!pc) return;
    const char* names[3] = { "m_Body", "m_SpeedForAnimator", "m_PlayerForceMove" };
    for (int i = 0; i < 3; ++i) {
        DWORD off = meta::FieldOffset("PlayerController", names[i], nullptr);
        if (!off) { BridgeLog("OBJ %s: 未找到偏移", names[i]); continue; }
        DWORD val = 0; __try { val = *(DWORD*)(pc + off); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        float f = meta::ReadF(pc, off);
        BridgeLog("OBJ %s @0x%X 值=%08X (float %.3f)", names[i], off, val, f);

        if (!val || val < 0x10000) continue;
        void* k = il2::ObjectClass((void*)val);
        if (!k) continue;
        char path[MAX_PATH];
        _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\fields_%s.txt", OutDir(), names[i]);
        int n = il2::DumpFieldsFull(k, path);
        BridgeLog("OBJ %s 类=%s 字段 %d 个 -> fields_%s.txt", names[i], il2::ClassName(k), n, names[i]);
    }
}
#endif

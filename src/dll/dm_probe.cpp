// dm_probe.cpp - 导出与探测（恢复自 git HEAD 版，适配当前架构）
// 与旧版差异：
//   1) 元数据落盘尺寸按头部 (offset,size) 对取 max(offset+size)（版本无关），
//      修复旧版"按区域末尾截断"的截尾问题；头部不可信时回退区域剩余。
//   2) ProbeRuntimeObjects 改用 il2 导出查偏移（旧 meta::FieldOffset 模块已删除）。
#include "dm_probe.h"
#include "dm_bridge.h"
#include "dm_ptr.h"
#include "dm_il2cpp.h"
#include "../core/dm_diag.h"
#include "../core/dm_enc.h"      // DM_DIAG 开关
#include <stdio.h>
#include <string.h>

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

// 元数据头部自偏移 8 起是一串 (offset,size) int32 对；max(offset+size) 即真实
// 文件尺寸（各版本头部布局不同但都是这种对，取最大值与版本无关）。
// 返回值可能大于 avail（元数据跨区域）：调用方按 avail 截断。
static DWORD MetaTrueSize(const BYTE* p, DWORD avail) {
    if (avail < 16) return 0;
    DWORD pairs = (avail - 8) / 8;
    if (pairs > 64) pairs = 64;
    DWORD best = 0;
    for (DWORD k = 0; k < pairs; ++k) {
        int off = *(const int*)(p + 8 + k * 8);
        int sz  = *(const int*)(p + 12 + k * 8);
        if (off <= 0 || sz < 0) continue;
        DWORD end = (DWORD)off + (DWORD)sz;
        if (end > best && end <= 96u * 1024 * 1024) best = end;
    }
    return best;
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
                    DWORD avail = size - i;
                    DWORD len = MetaTrueSize(p + i, avail);
                    if (len < 0x100000) len = avail;   // 头部不可信：回退区域剩余
                    if (len > avail) len = avail;      // 跨区域：取区域剩余（旧版行为）
                    if (len > 96u * 1024 * 1024) len = 96u * 1024 * 1024;
                    char path[MAX_PATH];
                    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\il2cpp_meta_%lu.dat", OutDir(), GetCurrentProcessId());
                    FILE* f = nullptr;
                    if (fopen_s(&f, path, "wb") == 0 && f) {
                        fwrite(p + i, 1, len, f);
                        fclose(f);
                        diag::DLOGI("D150", "元数据 dump ver=%d %u 字节", ver, len);
                        BridgeLog("OK 元数据已导出 %u KB -> il2cpp_meta_%lu.dat", len / 1024, GetCurrentProcessId());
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
    if (ptrmode::Inst()) ProbeRuntimeObjects(ptrmode::Inst());   // 按字段名查运行时对象（il2 导出）
#endif
    bool b = ptrmode::DumpClassFields("LocalPlayerController", p2);
    if (!b) b = ptrmode::DumpClassFields("PlayerControllerLocal", p2);
    if (!b) b = ptrmode::DumpClassFields("SelfPlayerController", p2);
    if (a || b) BridgeLog("OK 字段表已导出");
    else        BridgeLog("ERR 字段表导出失败（类槽位未找到）");
}

#if DM_DIAG
// 按字段名在类里查真实偏移（il2cpp_field_get_offset 导出，不需要猜）
static DWORD FindFieldOffsetIl2(void* klass, const char* name) {
    if (!klass) return 0;
    void* iter = nullptr;
    void* fld = nullptr;
    while (il2::NextField(klass, &iter, &fld)) {
        const char* fn = il2::FieldName(fld);
        if (fn && strcmp(fn, name) == 0) return (DWORD)il2::FieldOffsetRaw(fld);
    }
    return 0;
}

// 运行时移动对象探针：m_Body / m_SpeedForAnimator / m_PlayerForceMove
// 这三个是玩家身上的"运行时"对象，不是配置快照
void ProbeRuntimeObjects(DWORD pc) {
    if (!pc) return;
    void* pcKlass = il2::FindClass(nullptr, "PlayerController");
    const char* names[3] = { "m_Body", "m_SpeedForAnimator", "m_PlayerForceMove" };
    for (int i = 0; i < 3; ++i) {
        DWORD off = FindFieldOffsetIl2(pcKlass, names[i]);
        if (!off) { BridgeLog("OBJ %s: 未找到偏移", names[i]); continue; }
        DWORD val = 0; __try { val = *(DWORD*)(pc + off); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        float fv = 0; __try { fv = *(float*)(pc + off); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        BridgeLog("OBJ %s @0x%X 值=%08X (float %.3f)", names[i], off, val, fv);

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
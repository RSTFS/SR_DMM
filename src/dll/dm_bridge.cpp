// dm_bridge.cpp - 共享内存桥的实现（GUI ↔ DLL）
// 只依赖 dm_shared 协议、日志、ptrmode 的只读状态；不依赖主流程，避免循环。
#include "dm_bridge.h"
#include "dm_ptr.h"
#include "../core/dm_diag.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static HANDLE g_shmMap = nullptr;      // 本进程内的映射句柄（不导出）

DmmShared*    g_shm = nullptr;
volatile long g_readOnly = 0;
volatile long g_stopping = 0;
volatile long g_mtTicks = 0;   // 1 = DLL 正在退出，一切钩子/写入立即空转
volatile long g_paused = 0;
volatile long g_mtEnabled = 1;
volatile long g_mtAlive = 0;

void BridgeLog(const char* fmt, ...) {
    if (!g_shm) return;
    char body[160];
    va_list ap; va_start(ap, fmt); _vsnprintf(body, sizeof(body) - 1, fmt, ap); va_end(ap);
    body[sizeof(body) - 1] = 0;
    // 原子取槽位：两个线程（Worker / SettingsThread）都会写日志，非原子自增会互相覆盖
    uint32_t i = (uint32_t)InterlockedIncrement((volatile LONG*)&g_shm->logCount) - 1;
    char* slot = g_shm->log[i % 48];
    memset(slot, 0, sizeof(g_shm->log[0]));
    strncpy_s(slot, sizeof(g_shm->log[0]), body, _TRUNCATE);
}

bool BridgeInit() {
    char shmName[64] = { 0 };
    DmmShmName(shmName, sizeof(shmName), GetCurrentProcessId());
    g_shmMap = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(DmmShared), shmName);
    if (!g_shmMap) return false;
    g_shm = (DmmShared*)MapViewOfFile(g_shmMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(DmmShared));
    if (!g_shm) return false;
    if (g_shm->magic == DMM_SHM_MAGIC) {
        uint32_t mine = DmmLayoutHash();
        if (g_shm->layoutHash == 0) {
            g_shm->layoutHash = mine;                 // GUI 还没写，先占位
        } else if (g_shm->layoutHash != mine) {
            diag::DLOGE("D009", "布局指纹不一致: DLL=%08X GUI=%08X（GUI/DLL 不是同一次编译）",
                        mine, g_shm->layoutHash);
            g_shm->stage = 9;
            return false;
        }
    }
    if (g_shm->magic == DMM_SHM_MAGIC && g_shm->version != DMM_SHM_VER) {
        diag::DLOGE("D009", "共享内存版本不匹配: DLL=%u GUI=%u", DMM_SHM_VER, g_shm->version);
        return false;
    }
    if (g_shm->magic != DMM_SHM_MAGIC) {
        memset(g_shm, 0, sizeof(DmmShared));
        g_shm->magic = DMM_SHM_MAGIC;
        g_shm->version = DMM_SHM_VER;
    }
    g_shm->pid = GetCurrentProcessId();
    return true;
}

void FeatPublish(int id, int state, int count) {
    if (!g_shm || id < 0 || id >= DMM_MAX_ID) return;
    g_shm->cmd.featState[id] = state;
    g_shm->cmd.featCount[id] = count;
}

DmmCmd BridgePoll() {
    DmmCmd c = { 0 };
    if (!g_shm) return c;
    // 关键：功能开关是"状态"，必须每次读取当前值（电平触发）。
    // 之前只在 seq 变化时返回数据，导致 seq 被消费后后续全部返回空命令，
    // ApplyFeatures 看到 on[]=0 就把刚开启的功能当成关闭并还原 -> 功能永久无效。
    for (int f = 0; f < DMM_MAX_ID; ++f) {
        c.on[f]  = g_shm->cmd.on[f];
        c.val[f] = g_shm->cmd.val[f];
    }
    c.tierRank   = g_shm->cmd.tierRank;
    c.actionId   = g_shm->cmd.actionId;
    c.actionParam = g_shm->cmd.actionParam;
    c.restoreAll = g_shm->cmd.restoreAll;
    c.seq = g_shm->cmd.seq;
    return c;
}

void BridgePublish(float life, float maxLife, float speed, float fog,
                   float baseSpeed, float baseFog) {
    if (!g_shm) return;
    g_shm->ready       = ptrmode::Inst() ? 1u : 0u;
    g_shm->keysOk      = (ptrmode::KeysPtr() != 0 && ptrmode::MaxIdx() != 0) ? 1u : 0u;
    g_shm->maxKeyIndex = ptrmode::MaxIdx();
    g_shm->selfAddr    = ptrmode::Inst();
    g_shm->selfLife    = life;
    g_shm->selfMaxLife = maxLife;
    g_shm->selfSpeed   = speed;
    g_shm->selfFog     = fog;
    g_shm->baseSpeed   = baseSpeed;
    g_shm->baseFog     = baseFog;
    InterlockedIncrement((volatile LONG*)&g_shm->frame);
}

void SetStage(int stage, const char* note) {
    if (g_shm) { g_shm->stage = (uint32_t)stage; BridgeLog("%s", note); }
    diag::DLOGI("D020", "stage=%d %s", stage, note);
}

const char* OutDir() {
    static char d[MAX_PATH] = { 0 };
    if (d[0]) return d;
    if (g_shm && g_shm->outDir[0]) { strncpy_s(d, g_shm->outDir, _TRUNCATE); return d; }
    GetModuleFileNameA(nullptr, d, MAX_PATH);
    char* s = strrchr(d, '\\'); if (s) *s = 0;
    return d;
}

const char* ExeDir() {
    static char d[MAX_PATH] = { 0 };
    if (d[0]) return d;
    GetModuleFileNameA(nullptr, d, MAX_PATH);
    char* s = strrchr(d, '\\');
    if (s) *s = 0;
    return d;
}

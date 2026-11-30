#pragma once
#include <windows.h>
#include "../shared/dm_shared.h"

// ---------------------------------------------------------------------------
// 功能表 / 写入 / 自检 / 校准 / 诊断探针
// 从 dm_entry.cpp 抽出：这一层是"真正碰游戏内存"的地方，
// 写入一律经过 ApplyFeatures → WriteFeature（只读闸门在最底层 ptrmode::EncF）。
// ---------------------------------------------------------------------------

struct FeatureDesc { int id; DWORD objSlot; DWORD fieldOff; int kind; float lo, hi, def; int mode; };
extern const FeatureDesc g_fd[];      // 功能表（由 dm_shared.h 的 DMM_FEATURES 生成）
extern const int FD_N;

extern bool          g_offsetsOk;     // 偏移自检结果；Worker 每次进入对局都会复查
extern volatile long g_writeTrace;    // 1 = 记录前 20 次写入的 before/after

// 写回统计（Worker 每 5 秒读一次，推给 GUI 显示；计数在 ApplyFeatures 里累加）
extern long  g_rbTotal[F_COUNT];      // 写入次数
extern long  g_rbRevert[F_COUNT];     // 读回发现被游戏改回的次数
extern DWORD g_rbLastReport;
extern DWORD g_probedInst;            // 自动探针已探测过的实例（换局重探）

bool SelfCheckOffsets();              // 四个 Properties 指针都必须可读
void RestoreAllFeatures();            // 退出/安全模式：把开着的功能写回基准值
void ApplyFeatures(const DmmCmd& cmd);// 命令 → 写入（每帧/每 8 次消息调用）

void AutoCalibrate();                 // 按值域特征识别 Movement / Battle 子对象
void SelfTestFeatures(bool writeTest);// 逐个试写→读回→还原，报告哪些功能真能写
void AutoWriteProbe();                // 就绪后自动写一次再读回（区分"通道不通"与"写坏"）
void AutoSweepMatch();                // 自动偏移扫描：写入候选 → 采样 → 分类
void FieldWatch();                    // 字段变化监视（每 400ms 采样，超过 5% 才记）

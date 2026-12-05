#pragma once
// dm_journal.h —— 修改账本（ModificationJournal）
//
// 目的：所有"我们改过游戏内存/指针"的操作都登记在案，退出或换局时按逆序可靠还原。
// 这是把现有 SnapSave / g_slots 两套零散记录统一到一个可审计结构的第一步。
//
// 设计要点（对应审查 R-01 / R-04 / R-10）：
//   1) 逆序还原：后改的先还，避免依赖倒挂
//   2) 写前核对：当前值不是"我方预期值"时判为 Conflict，不覆盖第三方修改
//   3) 代次校验：对象重建后旧地址不再写入，标记 TargetGone
//   4) 部分失败可观察：返回成功数，失败保留记录，不谎报"已全部恢复"
#include <windows.h>

namespace journal {

typedef unsigned Dword;
static const Dword kAnyValue = 0xFFFFFFFFu;   // expected 为此值时不做冲突检查

enum Kind {
    K_FIELD = 0,        // 对象字段（4 字节值）
    K_METHOD_SLOT = 1,  // MethodInfo / vtable 中的函数指针
    K_PATCH_WORD = 2,   // 代码或数据里的 4 字节补丁
    K_COUNT
};

enum State {
    S_APPLIED = 0,   // 已写入，未还原
    S_RESTORING = 1, // 还原中（并发保护用）
    S_RESTORED = 2,  // 已还原
    S_CONFLICT = 3,  // 当前值已非我方预期，放弃还原
    S_TARGET_GONE = 4, // 目标对象已失效（代次不符或不可读）
    S_FAILED = 5     // 还原失败
};

struct Entry {
    unsigned id;
    int      ownerFeature;  // 功能 id（-1 表示基础设施）
    Kind     kind;
    DWORD    target;
    DWORD    original;
    DWORD    expected;
    State    state;
    int      gen;
    const char* note;
};

// 当前对象代次。换局 / 实例重建时自增，旧代次的字段类记录不再写回。
void SetGeneration(int gen);
int  Generation();

// 登记一次修改；返回记录 id（0 表示登记表已满）。
unsigned Record(int ownerFeature, Kind kind, DWORD target, DWORD original, DWORD expected, const char* note);
// 便捷版：自动读取 original（失败则不登记）
unsigned RecordAuto(int ownerFeature, Kind kind, DWORD target, DWORD expected, const char* note);

// 逆序还原全部未还原项；返回成功数。不因单项失败中断。
int RestoreAll();

// 统计
int Count(State s);
int Total();

// 输出 D077 汇总（累计量在日志里可审计）
void Report();
void Clear();

} // namespace journal

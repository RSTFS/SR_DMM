#pragma once
// dm_hooktab.h —— 声明式 hook 表（借鉴 MDB 的 HookManager）
// 目的：把"装哪个 hook / 是否已装 / 命中多少次"集中到一张表，
//       避免散落在各函数里导致 id 冲突、重复安装、计数丢失。
#include <windows.h>

namespace hooktab {

struct Def {
    const char* cls;        // 类名
    const char* method;     // 方法名
    int         argc;       // 参数个数
    void*       stub;       // 我们的裸函数
    void**      tramp;      // 输出：trampoline
    volatile long* hits;    // 命中计数
    const char* tag;        // 逻辑名（开关用）
    DWORD*      slotOut;    // 可选：记录被替换的指针地址（守护用）
};

// 按 tag 确保安装/不安装
bool Ensure(Def* defs, int n, const char* tag, bool on);
// 全部卸载（GUI 断开时调用）
void Disable(Def* defs, int n);
// 每 5 秒汇总一次 D055
void LogCounters(Def* defs, int n);

} // namespace hooktab

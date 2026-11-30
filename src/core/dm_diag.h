#pragma once
// dm_diag.h - 分阶段诊断日志（用于判定"偏移错"还是"注入过早"）
// 设计要点:
//   1) 每条日志立即 fflush -> 崩溃前的最后一条一定落盘
//   2) 内存环形缓冲 256 条 -> 崩溃回调里能把最后上下文再写一遍
//   3) 每个自检项带错误码 (D0xx) -> 测试者只回传日志，就能定位到具体环节
//   4) 阶段(Phase) 带相对毫秒 -> 能看出卡在"等 Inst"还是"改指针"
#include <windows.h>
#include <stdint.h>

namespace diag {

// 日志脱敏：地址只保留低 3 字节（0x00xxxxxx），日志外发时不暴露模块基址。
// 需要完整地址时在本地打断点或临时改这里，不要把未脱敏日志发给别人。
inline void* MaskAddr(const void* p) { return (void*)((uintptr_t)p & 0xFFFFFFu); }

enum Level { LV_TRACE = 0, LV_INFO, LV_WARN, LV_ERR, LV_FATAL };

// 生命周期
void Init(const char* tag);
void SetPath(const char* path);   // 统一日志：由 GUI 通过共享内存指定          // 建日志文件 + 装崩溃处理器 + 写环境头
void Shutdown();                     // 写 report + 关闭

// 日志
void Log(Level lv, const char* code, const char* fmt, ...);
void Phase(const char* name);        // 阶段标记，自动记录与上一阶段的耗时
void Check(const char* code, bool ok, const char* fmt, ...);  // 自检项（进汇总表）
void DumpBytes(const char* code, const void* addr, int n);
void DumpModuleInfo();

// 等待门：判定"注入过早"的核心
//   pred 返回 true 表示就绪；超时写 D0xx + 最后一次观测值
bool WaitFor(const char* name, const char* code, int timeoutMs,
             bool (*pred)(void* ctx), void* ctx);

// 汇总 / 打包
void Report();
const char* LogPath();
void MakeDiagPackage();              // 生成 diag_<pid>_<time>.zip（调用 PowerShell）

// 崩溃处理
void InstallCrashHandler();

} // namespace diag

#define DLOGI(code, ...) Log(::diag::LV_INFO,  code, __VA_ARGS__)
#define DLOGW(code, ...) Log(::diag::LV_WARN,  code, __VA_ARGS__)
#define DLOGE(code, ...) Log(::diag::LV_ERR,   code, __VA_ARGS__)
#define DLOGT(code, ...) Log(::diag::LV_TRACE, code, __VA_ARGS__)

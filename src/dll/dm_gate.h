#pragma once
// dm_gate.h —— 写入门槛的唯一入口
//
// 为什么要这个：之前写入路径上有 9 道各自独立的提前 return（只读/暂停/
// 密钥/偏移/实例/类匹配…），任何一道失败都表现为同一句"功能无效"，
// 且后面的诊断日志也被挡住。
//
// 现在：所有判断集中到 Evaluate()，返回"第一个阻挡原因"；
// 心跳行永远打印（不受门影响），一眼看出卡在哪。
//
// 为了可测，纯逻辑抽到 EvaluateFrom()（不读全局变量）；
// Evaluate() 只负责把全局状态填进 Input。
#include <stdint.h>

namespace gate {

enum Reason {
    R_OK = 0,
    R_STOPPING,      // 正在退出
    R_EXITING,       // 游戏窗口消失
    R_READONLY,      // 只读（熔断 / Manifest 不匹配 / 布局不符）
    R_PAUSED,        // 自检 / 校准期间暂停
    R_NO_KEYS,       // 密钥环未就绪
    R_NO_INSTANCE,   // 未取得玩家实例
    R_OFFSETS,       // 偏移自检未通过
    R_COUNT
};

struct Input {
    bool     stopping;
    bool     exiting;
    bool     readOnly;
    bool     paused;
    bool     keysOk;
    bool     offsetsOk;
    uint32_t instance;
    uint32_t keyMax;
};

struct State {
    Reason   reason;
    Input    in;
};

// 纯逻辑：给定输入返回第一个阻挡原因
State EvaluateFrom(const Input& in);
const char* ReasonName(Reason r);

// 环境型：读取全局状态（DLL 内部使用）
State Evaluate();

// 状态变化立即打，否则每 intervalMs 打一次 D061
void Heartbeat(const State& s, uint32_t intervalMs);

} // namespace gate

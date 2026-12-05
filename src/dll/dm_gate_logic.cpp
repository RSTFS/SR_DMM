#include "dm_gate.h"

namespace gate {

State EvaluateFrom(const Input& in) {
    State s;
    s.in = in;
    // 顺序就是优先级：退出类 > 环境类 > 目标类
    if (in.stopping)        s.reason = R_STOPPING;
    else if (in.exiting)    s.reason = R_EXITING;
    else if (in.readOnly)   s.reason = R_READONLY;
    else if (in.paused)     s.reason = R_PAUSED;
    else if (!in.keysOk)    s.reason = R_NO_KEYS;
    else if (!in.instance)  s.reason = R_NO_INSTANCE;
    else if (!in.offsetsOk) s.reason = R_OFFSETS;
    else                    s.reason = R_OK;
    return s;
}

const char* ReasonName(Reason r) {
    switch (r) {
    case R_OK:          return "通过";
    case R_STOPPING:    return "停止中";
    case R_EXITING:     return "游戏退出中";
    case R_READONLY:    return "只读";
    case R_PAUSED:      return "暂停";
    case R_NO_KEYS:     return "密钥环未就绪";
    case R_NO_INSTANCE: return "无实例";
    case R_OFFSETS:     return "偏移未通过";
    default:            return "?";
    }
}

} // namespace gate

#pragma once
// dm_shared.h - GUI 与 SR_DMM.dll 的唯一数据源：功能表 / 偏移 / 共享内存协议
#include <stdint.h>
#include "../core/dm_str.h"

#define DMM_SHM_NAME    (::dm::EncStr<sizeof("Local\\SR_DMM_SHM")>("Local\\SR_DMM_SHM").get())
#define DMM_SHM_NAME_W  (::dm::EncWStr<(sizeof(L"Local\\SR_DMM_SHM") / sizeof(wchar_t))>(L"Local\\SR_DMM_SHM").get())
#define DMM_ATTACH_EVENT_PREFIX (::dm::EncStr<sizeof("Local\\SR_DMM_ATTACH_")>("Local\\SR_DMM_ATTACH_").get())
// 审查建议：共享内存按目标 PID 隔离，避免多开互相污染
#include <stdio.h>
inline void DmmShmName(char* out, size_t cap, unsigned long pid) {
    _snprintf_s(out, cap, _TRUNCATE, "Local\\SR_DMM_SHM_%lu", pid);
}
inline void DmmShmNameW(wchar_t* out, size_t cap, unsigned long pid) {
    _snwprintf_s(out, cap, _TRUNCATE, L"Local\\SR_DMM_SHM_%lu", pid);
}
#define DMM_TOGGLES 96   // 旧定义（保留兼容）
#define DMM_MAX_ID 256   // 开关/数值容量：按 id 直接索引（UI id 最大 152）
#define DMM_SHM_MAGIC   0x4D524453u
#define DMM_SHM_VER 19u

// ---------------------------------------------------------------------------
// 玩家对象内的固定偏移（唯一定义处，dm_ptr.cpp 从这里取）
// ---------------------------------------------------------------------------
#define PC_OFF_INST     0x2C
#define PC_OFF_MOVE     0x9C   // MovementProperties
#define PC_OFF_VIEW     0xA0   // ViewProperties
#define PC_OFF_BATTLE   0xA4   // BattleProperties
#define PC_OFF_TALENT   0xA8   // TalentProperties
#define PC_OFF_VEL      0x184  // PhysicsVelocityCaculator
#define SF_OFF          0x5C   // Il2CppClass::static_fields

// ---------------------------------------------------------------------------
// 子对象内部字段偏移（同样只在这里定义一次）
// dm_ptr 的读写、dm_enc 的常量表、dm_entry/dm_feature 的候选表都引用这组宏，避免三份数字漂移
// ---------------------------------------------------------------------------
#define DMM_MOV_SPEED          0x08   // EncFloat speed
#define DMM_MOV_SPEED_UP       0x10   // EncFloat speedUpFactor
#define DMM_MOV_SPEED_DOWN     0x18   // EncFloat speedDownFactor
#define DMM_MOV_ROTATION       0x20   // EncFloat rotationFactor
#define DMM_MOV_JUMP_VELOCITY  0x28   // EncFloat jumpVelocity
#define DMM_MOV_JUMP_VARIANCE  0x30   // EncFloat jumpVariance
#define DMM_MOV_JUMP_INTERVAL  0x38   // EncFloat jumpInterval
#define DMM_MOV_DYING_MOVE     0x40   // EncFloat dyingMove
#define DMM_BAT_LIFE          0x10   // EncFloat 当前生命
#define DMM_BAT_MAX_LIFE      0x18   // EncFloat 生命上限
#define DMM_BAT_EXTRA_LIFE    0x24   // EncFloat extraDamagableMaxLifeLimit
#define DMM_VIEW_DAMAGE_TIME  0x20   // EncFloat damageShowTime
#define DMM_VEL_INTERVAL      0x10   // float m_Interval（明文）
#define DMM_VIEW_FOG          0x10   // EncFloat 雾距
#define DMM_VIEW_FOG_DIST   0x10   // EncFloat fogViewDistance
#define DMM_TAL_DOOR      0x08   // EncFloat doorSpeedUp
#define DMM_TAL_TRAP      0x10   // EncFloat trapSpeedUp
#define DMM_TAL_JAILDOOR  0x18   // EncFloat jailDoorSpeedUp
#define DMM_TAL_LOCK      0x20   // EncFloat lockSpeedUp
#define DMM_TAL_BOX       0x28   // EncFloat supplementBoxSpeedUp
#define DMM_VIEW_HEIGHT   0x08   // EncFloat cameraHeight
#define DMM_TAL_RESCUE    0x30   // EncFloat rescuePoliceGamePointSpeedUp
#define DMM_TAL_TELEPORT  0x38   // EncFloat superManTeleporteSpeedUp
#define DMM_VIEW_HIDING   0x18   // EncFloat hidingPlayerViewDistance

// ---------------------------------------------------------------------------
// 功能表：唯一数据源。DLL 用它生成描述表，GUI 用它生成控件。
//   X(id, 分组, 名称, 单位, 说明, 槽位, 偏移, 类型(0=绝对值 1=百分比), 下限, 上限, 默认)
// ---------------------------------------------------------------------------
#define DMM_FEATURES(X) \
    X(F_MOVE_FAST, "人物", "移动速度", "%", "直接改写 MovementProperties.speed",\
      PC_OFF_MOVE, DMM_MOV_SPEED, 1, 100, 250, 150) \
    X(F_SUPER_JUMP, "人物", "跳跃初速", "", "起跳初速度，决定跳跃高度",\
      PC_OFF_MOVE, DMM_MOV_JUMP_VELOCITY, 0, 3, 15, 9) \
    X(F_JUMP_INTERVAL, "人物", "跳跃间隔", "s", "连续起跳的最小间隔",\
      PC_OFF_MOVE, DMM_MOV_JUMP_INTERVAL, 0, 0.1, 2, 1) \
    X(F_SPEED_UP, "人物", "加速倍率", "%", "冲刺时的速度倍率",\
      PC_OFF_MOVE, DMM_MOV_SPEED_UP, 1, 100, 400, 150) \
    X(F_DYING_MOVE,    "人物", "倒地速度", "%", "dyingMove 倒地爬行速度", \
      PC_OFF_MOVE, DMM_MOV_DYING_MOVE, 1, 100, 500, 200) \
    X(F_REBORN_SPEED,  "对战", "复活速度", "%", "BattleProperties.rebornSpeed 明文 float", \
      PC_OFF_BATTLE, 0x2C, 3, 100, 800, 200) \
    X(F_STORE_CD,      "对战", "商店冷却", "%", "BattleProperties.ingameStoreColdDownSpeedUp 明文 float", \
      PC_OFF_BATTLE, 0x30, 3, 1, 100, 100) \
    X(F_VEL_SMOOTH, "人物", "速度平滑", "s", "PhysicsVelocityCaculator.m_Interval 位置插值间隔",\
      PC_OFF_VEL, DMM_VEL_INTERVAL, 2, 0.01, 0.5, 0.05)

#define DMM_AS_ENUM(id, ...) id,
enum DmmFeature { DMM_FEATURES(DMM_AS_ENUM) F_COUNT };

// 功能所需最低等级：1=BASIC 2=PRO 3=RS（GUI 与 DLL 共用同一份映射）
inline int FeatureMinTier(int id) {
    switch (id) {
    case F_MOVE_FAST:     return 1;
    case F_SUPER_JUMP:    return 2;
    case F_JUMP_INTERVAL: return 2;
    case F_SPEED_UP:      return 3;
    default:              return 3;
    }
}



struct DmmCmd {
    volatile long on[DMM_MAX_ID];
    volatile long val[DMM_MAX_ID];
    // 每个开关的执行状态回显（0=未运行 1=生效 2=无目标 3=未实现 4=等级不足）
    volatile long featState[DMM_MAX_ID];
    volatile long featCount[DMM_MAX_ID];
    volatile long featReadX100[DMM_MAX_ID];  // 写后读回值
    volatile long featConflict[DMM_MAX_ID];  // 1=与其他功能写同一字段
    volatile long antiCheatValid;      // 1=已读到 AntiCheatingSetting
    volatile long antiCheatX100[16];   // 16 个阈值（×100）
    volatile long writeMode;      // 0=每帧强写 1=仅变化时写
    volatile long inMatch;        // DLL 置 1：已在对局内（玩家实例 + 偏移就绪）   // 附带数量（如命中对象数）
    volatile long writeTrace;
    volatile long mtHook;
    volatile long quit;         // GUI 退出：请求 DLL 收手
    // 运行时偏移覆盖（0 = 用默认值）；由 GUI 从 ini 读取后写入，校准后回写
    volatile long offMove, offView, offBattle, offTalent, offLife, offMax;
    volatile long brmsMode;
    volatile long netLog;
    volatile long netHook;   // 1 = 挂载网络 IAT 钩子（有可检测风险）          // 1 = 记录网络收发        // 0=不干预 1=仅记录 2=拦截上报
    volatile long restoreAll;
    volatile long tierRank;   // 当前授权等级：0=未授权 1=BASIC 2=PRO 3=RS
    volatile long actionId;
    volatile long actionParam;   // 动作参数（下拉框选项 / 数值）
    volatile long seq;
    // 审查建议：动作要有请求序号与确认，不能靠单个 actionId 覆盖
    volatile long actionSeq;   // GUI 每发一次动作 +1
    volatile long ackSeq;      // DLL 处理完把 actionSeq 回写
    volatile long ackStatus;   // 1=成功 2=失败 3=未知动作
};

#pragma pack(push, 4)
struct DmmShared {
    uint32_t magic, version, pid, ready, stage, errMask;
    uint32_t keysOk, maxKeyIndex, frame, selfAddr;
    float    selfLife, selfMaxLife, selfSpeed, selfFog;
    float    baseSpeed, baseFog;
    char     logPath[260];
    // 运行时偏移覆盖（0 = 用默认值，由自动校准写入并持久化）
    int32_t  offMove, offView, offBattle, offTalent, offLife, offMax;
    char     outDir[260];    // 导出目录（由 GUI 指定，DLL 写文件用）
    DmmCmd   cmd;
    uint32_t layoutHash;     // 结构布局指纹：GUI/DLL 不一致时立刻报错
    uint32_t dllDetached;    // DLL 确认已收手（1 = 可以安全销毁共享内存）
    uint32_t logCount;
    char     log[48][192];
    char     scanKeyword[32];    // GUI 输入的关键字（空 = 默认）
    char     scanText[4096];     // 最近一次扫描结果
    volatile long scanDone;      // 递增表示有新结果
    char     dbgClass[64];       // 调试写入：类名
    volatile long dbgOffset;     // 调试写入：字段偏移
    volatile long dbgValueX100;  // 调试写入：值（×100）
    volatile long selfTestPass;  // 写入自检：PASS 数
    volatile long selfTestFail;  // 写入自检：FAIL 数
    volatile long dbgReadX100;   // 调试读取：结果（×100，-999999 = 失败）
};
#pragma pack(pop)

// 功能表指纹：把每条功能的槽位 / 字段偏移 / 类型 / 上下限 / 默认值 / 执行方式
// 全部揉进哈希。改了功能表却忘了 bump DMM_SHM_VER 时，这里能兜住。
inline uint32_t DmmFeatureFingerprint() {
    uint32_t h = 2166136261u;
#define DMM_FP(id, sec, label, unit, desc, slot, off, kind, lo, hi, def) \
    h = (h ^ (uint32_t)(slot))                 * 16777619u; \
    h = (h ^ (uint32_t)(off))                  * 16777619u; \
    h = (h ^ (uint32_t)(kind))                 * 16777619u; \
    h = (h ^ (uint32_t)(int)((lo)  * 1000.0f)) * 16777619u; \
    h = (h ^ (uint32_t)(int)((hi)  * 1000.0f)) * 16777619u; \
    h = (h ^ (uint32_t)(int)((def) * 1000.0f)) * 16777619u; \
    DMM_FEATURES(DMM_FP)
#undef DMM_FP
    return h;
}

// 布局指纹：结构尺寸 + 关键字段偏移 + 功能数量 + 协议版本
//         + 功能表指纹 + 全部字段偏移常量。
// GUI 首个写入，DLL 比对；不一致说明两边不是同一次编译，必须拒绝工作。
inline uint32_t DmmLayoutHash() {
    uint32_t h = (uint32_t)sizeof(DmmShared);
    h = h * 16777619u ^ (uint32_t)offsetof(DmmShared, cmd);
    h = h * 16777619u ^ (uint32_t)offsetof(DmmShared, logCount);
    h = h * 16777619u ^ (uint32_t)offsetof(DmmShared, layoutHash);
    h = h * 16777619u ^ (uint32_t)DMM_MAX_ID;   // 容量
    h = h * 16777619u ^ (uint32_t)F_COUNT;      // 功能数量（F_COUNT 参与哈希）
    h = h * 16777619u ^ (uint32_t)DMM_SHM_VER;
    h = h * 16777619u ^ DmmFeatureFingerprint();
    // 玩家对象与子对象偏移：这几个数字最容易被手改，逐个混进来
    h = h * 16777619u ^ (uint32_t)PC_OFF_INST;
    h = h * 16777619u ^ (uint32_t)PC_OFF_MOVE;
    h = h * 16777619u ^ (uint32_t)PC_OFF_VIEW;
    h = h * 16777619u ^ (uint32_t)PC_OFF_BATTLE;
    h = h * 16777619u ^ (uint32_t)PC_OFF_TALENT;
    h = h * 16777619u ^ (uint32_t)SF_OFF;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_SPEED;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_SPEED_UP;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_SPEED_DOWN;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_ROTATION;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_JUMP_VELOCITY;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_SPEED_UP;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_JUMP_INTERVAL;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_DYING_MOVE;
    h = h * 16777619u ^ (uint32_t)DMM_BAT_LIFE;
    h = h * 16777619u ^ (uint32_t)DMM_BAT_MAX_LIFE;
    h = h * 16777619u ^ (uint32_t)DMM_VIEW_FOG;
    return h;
}

#pragma once
// dm_shared.h - GUI 与 SR_DMM.dll 的唯一数据源：功能表 / 偏移 / 共享内存协议
#include <stdint.h>

#define DMM_SHM_NAME    "Local\\SR_DMM_SHM"
#define DMM_SHM_NAME_W  L"Local\\SR_DMM_SHM"
#define DMM_ATTACH_EVENT_PREFIX "Local\\SR_DMM_ATTACH_"
#define DMM_SHM_MAGIC   0x4D524453u
#define DMM_SHM_VER     13u

// ---------------------------------------------------------------------------
// 玩家对象内的固定偏移（唯一定义处，dm_ptr.cpp 从这里取）
// ---------------------------------------------------------------------------
#define PC_OFF_INST     0x2C
#define PC_OFF_MOVE     0x9C   // MovementProperties
#define PC_OFF_VIEW     0xA0   // ViewProperties
#define PC_OFF_BATTLE   0xA4   // BattleProperties
#define PC_OFF_TALENT   0xA8   // TalentProperties
#define SF_OFF          0x5C   // Il2CppClass::static_fields

// ---------------------------------------------------------------------------
// 子对象内部字段偏移（同样只在这里定义一次）
// dm_ptr 的读写、dm_enc 的常量表、dm_entry/dm_feature 的候选表都引用这组宏，避免三份数字漂移
// ---------------------------------------------------------------------------
#define DMM_MOV_SPEED         0x08   // 移动速度（位置驱动不改它）
#define DMM_MOV_SPEED_UP      0x10   // 加速倍率（冲刺）
#define DMM_MOV_SPEED_DOWN    0x18   // 减速倍率
#define DMM_MOV_ROTATION      0x20
#define DMM_MOV_JUMP_VELOCITY 0x28
#define DMM_MOV_JUMP_VARIANCE 0x30
#define DMM_MOV_JUMP_INTERVAL 0x38
#define DMM_MOV_DYING_MOVE    0x40
#define DMM_BAT_LIFE          0x10   // EncFloat 当前生命
#define DMM_BAT_MAX_LIFE      0x18   // EncFloat 生命上限
#define DMM_VIEW_FOG          0x10   // EncFloat 雾距

// ---------------------------------------------------------------------------
// 功能表：唯一数据源。DLL 用它生成描述表，GUI 用它生成控件。
//   X(id, 分组, 名称, 单位, 说明, 槽位, 偏移, 类型(0=绝对值 1=百分比), 下限, 上限, 默认, 执行方式(0=写字段 1=位置驱动))
// ---------------------------------------------------------------------------
#define DMM_FEATURES(X) \
    X(F_MOVE_FAST,     "人物", "移动速度", "%", "位置驱动加速：按实际位移增量放大（不写速度配置字段）", \
      PC_OFF_MOVE, DMM_MOV_SPEED, 1, 100, 250, 150, 1) \
    X(F_SUPER_JUMP,    "人物", "跳跃初速", "", "起跳初速度，决定跳跃高度", \
      PC_OFF_MOVE, DMM_MOV_JUMP_VELOCITY, 0, 3, 15, 9, 0) \
    X(F_JUMP_INTERVAL, "人物", "跳跃间隔", "s", "连续起跳的最小间隔，越小连跳越快", \
      PC_OFF_MOVE, DMM_MOV_JUMP_INTERVAL, 0, 0.1, 2, 1, 0) \
    X(F_SPEED_UP,      "人物", "加速倍率", "%", "冲刺/加速状态的倍率（实测基准约 20）", \
      PC_OFF_MOVE, DMM_MOV_SPEED_DOWN, 1, 100, 400, 150, 0)

// 待定位功能（语义已确认，但偏移未验证，暂不提供开关）
//   完美开锁   —— 让开锁结算为"完美"，不是加快开锁速度
//   开物加速   —— 对"所有可交互物"加速（门、箱子、道具…），不是只加快开门
//   视野雾距   —— 需改 Camera 相关字段，与 ViewProperties 无关
//   满级天赋   —— 需写 TalentProperties 多个字段，当前偏移未验证

#define DMM_AS_ENUM(id, ...) id,
enum DmmFeature { DMM_FEATURES(DMM_AS_ENUM) F_COUNT };

struct DmmCmd {
    volatile long on[F_COUNT];
    volatile long val[F_COUNT];
    volatile long wantDumpMeta;
    volatile long wantDumpBrms;
    volatile long wantDumpFields;
    volatile long wantCalib;
    volatile long wantScanVision;
    volatile long wantSelfTest;
    volatile long wantBrmsImp;
    volatile long writeTrace;
    volatile long mtHook;
    volatile long autoSweep;   // 1 = 进入对局后自动扫描候选偏移
    volatile long quit;         // GUI 退出：请求 DLL 收手
    volatile long wantIl2cpp;   // 1 = 列出 PlayerController 方法清单并落盘   // 1 = 记录写入前后值（调试）   // 1 = 扫描 FogView/视野组件
    // 运行时偏移覆盖（0 = 用默认值）；由 GUI 从 ini 读取后写入，校准后回写
    volatile long offMove, offView, offBattle, offTalent, offLife, offMax;
    volatile long brmsMode;
    volatile long netLog;
    volatile long netHook;   // 1 = 挂载网络 IAT 钩子（有可检测风险）          // 1 = 记录网络收发        // 0=不干预 1=仅记录 2=拦截上报
    volatile long restoreAll;
    volatile long seq;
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
};
#pragma pack(pop)

// 功能表指纹：把每条功能的槽位 / 字段偏移 / 类型 / 上下限 / 默认值 / 执行方式
// 全部揉进哈希。改了功能表却忘了 bump DMM_SHM_VER 时，这里能兜住。
inline uint32_t DmmFeatureFingerprint() {
    uint32_t h = 2166136261u;
#define DMM_FP(id, sec, label, unit, desc, slot, off, kind, lo, hi, def, mode) \
    h = (h ^ (uint32_t)(slot))                 * 16777619u; \
    h = (h ^ (uint32_t)(off))                  * 16777619u; \
    h = (h ^ (uint32_t)(kind))                 * 16777619u; \
    h = (h ^ (uint32_t)(int)((lo)  * 1000.0f)) * 16777619u; \
    h = (h ^ (uint32_t)(int)((hi)  * 1000.0f)) * 16777619u; \
    h = (h ^ (uint32_t)(int)((def) * 1000.0f)) * 16777619u; \
    h = (h ^ (uint32_t)(mode))                 * 16777619u;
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
    h = h * 16777619u ^ (uint32_t)F_COUNT;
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
    h = h * 16777619u ^ (uint32_t)DMM_MOV_JUMP_VARIANCE;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_JUMP_INTERVAL;
    h = h * 16777619u ^ (uint32_t)DMM_MOV_DYING_MOVE;
    h = h * 16777619u ^ (uint32_t)DMM_BAT_LIFE;
    h = h * 16777619u ^ (uint32_t)DMM_BAT_MAX_LIFE;
    h = h * 16777619u ^ (uint32_t)DMM_VIEW_FOG;
    return h;
}

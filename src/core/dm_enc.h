#pragma once
// dmmdzz / 逃跑吧少年 - 32 位 IL2CPP 结构定义与偏移表
// 依据: analysis/深度分析_v2.md §4/§5 (Il2CppDumper 6.7.46 + global-metadata v31)
// 编译: Win32 / MT / 静态 CRT
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "dm_offsets_generated.h"   // 由 dump.cs 自动生成，编译期对账
#include "dm_shared.h"               // PC_OFF_* / DMM_MOV_* 等偏移的唯一定义处

// ---------------------------------------------------------------------------
// 编译开关（默认：只诊断，不改任何内存）
//   /DDM_ENABLE_PATCH=1  杀掉托管反作弊 ASys（改 MethodInfo->methodPointer）
//   /DDM_ENABLE_WRITE=1  开放速度/视野/传送等写操作
// 只跑诊断拿基线时两个都留 0
// ---------------------------------------------------------------------------
#ifndef DM_ENABLE_PATCH
#define DM_ENABLE_PATCH 0
#endif
#ifndef DM_HIDE_NAME
#define DM_HIDE_NAME 0   // 伪装模块名有副作用，保持关闭
#endif
#ifndef DM_WIPE_PE
#define DM_WIPE_PE 0     // 擦 PE 头：默认关（非标准镜像反而是一个特征）
#endif
// 诊断/探针总开关：独立于其它宏，避免 /DDM_WIPE_PE=0 把诊断一起静默去掉
#ifndef DM_DIAG
#define DM_DIAG 1
#endif
#ifndef DM_UNLINK_PEB
#define DM_UNLINK_PEB 0
#endif
#ifndef DM_ENABLE_WRITE
#define DM_ENABLE_WRITE 0
#endif

namespace dm {

#pragma pack(push, 4)
// EncryptionModule.LMNA.EncFloat (TD 37468, size 8)
struct EncFloat { uint32_t raw; uint8_t keyIndex; uint8_t _pad[3]; };
// EncryptionModule.LMNA.EncInt   (TD 37469, size 8)
struct EncInt   { int32_t  raw; uint8_t keyIndex; uint8_t _pad[3]; };
// EncryptionModule.LMNA.EncBool  (TD 37467, size 2)
struct EncBool  { uint8_t  raw; uint8_t encKey; };
#pragma pack(pop)

struct Vec3 { float x, y, z; };

// ---------------------------------------------------------------------------
// 偏移表（本 build 实测值；都相对对象基址，32 位）
// ---------------------------------------------------------------------------
namespace off {

  // PlayerController 静态字段（相对 static_fields）
  constexpr size_t PC_INST              = PC_OFF_INST;   // public static PlayerController Inst
  constexpr size_t PC_LIST_A            = 0x20;   // static List<PlayerController>
  constexpr size_t PC_LIST_B            = 0x24;
  constexpr size_t PC_LIST_C            = 0x28;

  // PlayerController 实例字段
  constexpr size_t PC_MOVEMENT          = PC_OFF_MOVE;
  constexpr size_t PC_VIEW              = PC_OFF_VIEW;
  constexpr size_t PC_BATTLE            = PC_OFF_BATTLE;
  constexpr size_t PC_TALENT            = PC_OFF_TALENT;
  constexpr size_t PC_PHOTON_VIEW       = 0xAC;
  constexpr size_t PC_BODY              = 0xB8;
  constexpr size_t PC_TRANSFORM_CACHE   = 0xC8;
  constexpr size_t PC_POS_CACHE         = 0xE0;   // Vector3
  constexpr size_t PC_AIR_SLOPE         = 0x15C;
  constexpr size_t PC_VELOCITY_CALC     = 0x184;
  constexpr size_t PC_DAMAGABLE         = 0x1AC;
  constexpr size_t PC_IS_LOCAL          = 0x201;  // EncBool
  constexpr size_t PC_FRAME_INTERVAL    = 0x20C;  // int

  // PlayerController.MovementProperties
  constexpr size_t MOV_SPEED            = DMM_MOV_SPEED;
  constexpr size_t MOV_SPEED_UP         = DMM_MOV_SPEED_UP;
  constexpr size_t MOV_SPEED_DOWN       = DMM_MOV_SPEED_DOWN;
  constexpr size_t MOV_ROTATION         = DMM_MOV_ROTATION;
  constexpr size_t MOV_JUMP_VELOCITY    = DMM_MOV_JUMP_VELOCITY;
  constexpr size_t MOV_JUMP_VARIANCE    = DMM_MOV_JUMP_VARIANCE;
  constexpr size_t MOV_JUMP_INTERVAL    = DMM_MOV_JUMP_INTERVAL;
  constexpr size_t MOV_DYING_MOVE       = DMM_MOV_DYING_MOVE;

  // PlayerController.BattleProperties
  constexpr size_t BAT_DAMAGE_TEXT      = 0x08;
  constexpr size_t BAT_RECOVER_TEXT     = 0x0C;
  constexpr size_t BAT_LIFE             = DMM_BAT_LIFE;      // EncFloat
  constexpr size_t BAT_MAX_LIFE         = DMM_BAT_MAX_LIFE;  // EncFloat
  constexpr size_t BAT_RADIUS           = 0x20;   // float
  constexpr size_t BAT_EXTRA_MAX_LIFE   = 0x24;   // EncFloat
  constexpr size_t BAT_REBORN_SPEED     = 0x2C;   // float
  constexpr size_t BAT_STORE_CD_SPEED   = 0x30;   // float

  // PlayerController.ViewProperties
  constexpr size_t VIEW_CAMERA_HEIGHT   = 0x08;   // EncFloat
  constexpr size_t VIEW_FOG_DISTANCE    = DMM_VIEW_FOG;   // EncFloat
  constexpr size_t VIEW_HIDING_DISTANCE = 0x18;   // EncFloat
  constexpr size_t VIEW_DAMAGE_TIME     = 0x20;   // EncFloat

  // KeyFactory 静态字段（相对 static_fields）
  constexpr size_t KF_MAX_KEY_INDEX     = 0x00;   // byte
  constexpr size_t KF_RANDOM            = 0x04;
  constexpr size_t KF_BYTE_KEYS         = 0x08;   // byte[]
  constexpr size_t KF_INT_KEYS          = 0x0C;   // int[]

  // il2cpp 对象/数组通用布局（32 位）
  constexpr size_t CLASS_STATIC_FIELDS  = SF_OFF;   // Il2CppClass::static_fields
  constexpr size_t ARRAY_LENGTH         = 0x0C;
  constexpr size_t ARRAY_DATA           = 0x10;
  constexpr size_t LIST_ITEMS           = 0x08;   // List<T>._items
  constexpr size_t LIST_SIZE            = 0x0C;   // List<T>._size

  // KeyFactory 的 Il2CppClass* 槽位（GameAssembly RVA，硬编码捷径）
  constexpr uint32_t KEYFACTORY_CLASS_SLOT_RVA = 0x60BBE90;
  // 历史日志换算出来的旧 RVA：只作候选，命中前仍按类名复核
  constexpr uint32_t KEYFACTORY_CLASS_SLOT_RVA_LEGACY = 0x60CBE90;
  constexpr uint32_t PLAYERCONTROLLER_CLASS_SLOT_RVA  = 0x60D8FBC;

  // Il2CppClass / Il2CppFieldInfo 布局（il2cpp_out\il2cpp.h）
  constexpr size_t CLASS_NAME         = 0x08;   // char* name
  constexpr size_t CLASS_PARENT       = 0x2C;   // Il2CppClass* parent
  constexpr size_t CLASS_FIELDS       = 0x40;   // FieldInfo* fields
  constexpr size_t CLASS_FIELD_COUNT  = 0xA8;   // Il2CppClass_2::field_count（uint16）
  constexpr size_t FIELDINFO_NAME     = 0x00;
  constexpr size_t FIELDINFO_OFFSET   = 0x0C;   // 注意 0x10 是 token，不是 offset
  constexpr size_t FIELDINFO_STRIDE   = 0x14;

  // EncBool 约定：真值 = raw^key == 0x80；key 为 0 时写 0xA5 兜底
  constexpr uint8_t ENCB_TRUE         = 0x80;
  constexpr uint8_t ENCB_DEFAULT_KEY  = 0xA5;

  // TalentProperties 子字段（探针实测，dump 未给出字段名）
  constexpr size_t TALENT_DOOR        = 0x08;
  constexpr size_t TALENT_JAIL_DOOR   = 0x18;
  constexpr size_t TALENT_LOCK        = 0x20;
}

// ---------------------------------------------------------------------------
// 可读窗口：只用于 VirtualQuery 前置校验，不是字段偏移。
// 取值 = 运行时观察到的最小可用窗口（探针实测），够覆盖要读的最后 4 字节即可。
// ---------------------------------------------------------------------------
namespace sz {
  constexpr DWORD CLASS_MINI = 0x10;   // 只取 name 指针
  constexpr DWORD CLASS      = 0x60;   // 直到 static_fields
  constexpr DWORD SF_PROBE   = 0x40;   // 静态字段探测窗口
  constexpr DWORD SF_LIST    = 0x30;   // 静态 List 槽位窗口
  constexpr DWORD INST       = 0x300;  // PlayerController 实例
  constexpr DWORD PC         = 0x220;
  constexpr DWORD MOVE_HEAD  = 0x10;   // 到 MOV_SPEED 够用
  constexpr DWORD MOVE       = 0x40;
  constexpr DWORD VIEW       = 0x20;
  constexpr DWORD BATTLE     = 0x20;
  constexpr DWORD TALENT     = 0x40;
  constexpr DWORD ARRAY      = 0x18;   // Il2CppArray 头 + 首个元素
  constexpr DWORD LIST       = 0x14;   // List<T> 头
  constexpr DWORD SUBOBJ     = 0x80;   // 子对象探测
}

// ---------------------------------------------------------------------------
// il2cpp 导出函数表（GameAssembly.dll 共 241 个 il2cpp_* 导出）
// ---------------------------------------------------------------------------
struct IL2CPP {
    void*      (*domain_get)();
    void*      (*thread_attach)(void* domain);
    void       (*gc_disable)();
    void       (*gc_enable)();
    void**     (*domain_get_assemblies)(void* domain, size_t* count);
    void*      (*assembly_get_image)(void* assembly);
    void*      (*domain_assembly_open)(void* domain, const char* name);

    void*      (*class_from_name)(void* image, const char* ns, const char* name);
    const char* (*class_get_name)(void* klass);
    const char* (*class_get_namespace)(void* klass);
    void*      (*class_get_parent)(void* klass);
    uint32_t   (*image_get_class_count)(void* image);
    void*      (*image_get_class)(void* image, size_t index);

    void*      (*class_get_field_from_name)(void* klass, const char* name);
    const char* (*field_get_name)(void* field);
    size_t     (*field_get_offset)(void* field);
    void       (*field_get_value)(void* obj, void* field, void* out);
    void       (*field_set_value)(void* obj, void* field, void* val);
    void       (*field_static_get_value)(void* field, void* out);
    void       (*field_static_set_value)(void* field, void* val);
    void*      (*class_get_static_field_data)(void* klass);

    void*      (*class_get_method_from_name)(void* klass, const char* name, int argc);
    void*      (*runtime_invoke)(void* method, void* obj, void** params, void** exc);

    void*      (*string_new)(const char* utf8);
    uint16_t*  (*string_chars)(void* il2cppString);
    uint32_t   (*array_length)(void* array);
    void*      (*object_unbox)(void* boxed);
    int32_t    (*array_object_header_size)();
};

// 密钥环：运行时从 KeyFactory 静态字段解析（每次启动随机，不能硬编码）
struct KeyRing {
    int32_t* intKeys = nullptr;
    uint8_t* byteKeys = nullptr;
    uint8_t  maxIndex = 0;
    int32_t  intCount = 0;
};

inline bool KeyRingReady(const KeyRing& k) { return k.intKeys && k.maxIndex > 0; }

inline float EncDec(const EncFloat& e, const KeyRing& k) {
    if (e.raw == 0 && e.keyIndex == 0) return 0.0f;
    uint32_t bits = e.raw ^ (uint32_t)k.intKeys[e.keyIndex % k.intCount];
    float f = 0.0f; memcpy(&f, &bits, 4); return f;
}

inline void EncEnc(EncFloat& e, float v, const KeyRing& k) {
    uint8_t idx = (uint8_t)((e.keyIndex + 1) % k.maxIndex);
    uint32_t bits = 0; memcpy(&bits, &v, 4);
    e.raw = bits ^ (uint32_t)k.intKeys[idx % k.intCount];
    e.keyIndex = idx;
}

inline int32_t EncIntDec(const EncInt& e, const KeyRing& k) {
    return e.raw ^ k.intKeys[e.keyIndex % k.intCount];
}

inline void EncIntEnc(EncInt& e, int32_t v, const KeyRing& k) {
    uint8_t idx = (uint8_t)((e.keyIndex + 1) % k.maxIndex);
    e.raw = v ^ k.intKeys[idx % k.intCount];
    e.keyIndex = idx;
}

inline bool EncBoolDec(const EncBool& e) { return (uint8_t)(e.raw ^ e.encKey) == 0x80; }

inline void EncBoolEnc(EncBool& e, bool v) {
    e.encKey = (uint8_t)((e.encKey + 1) % 255);
    e.raw = (uint8_t)(e.encKey ^ (v ? 0x80 : 0));
}

// ---------------------------------------------------------------------------
// 编译期对账：手写偏移必须与 dump.cs 生成值一致，否则直接编不过
// ---------------------------------------------------------------------------
static_assert(dmgen::OFF_PLAYERCONTROLLER__INST == dm::off::PC_INST, "Inst 偏移漂移");
static_assert(dmgen::OFF_PLAYERCONTROLLER__M_MOVEMENTPROPERTIES == dm::off::PC_MOVEMENT, "MovementProperties 漂移");
static_assert(dmgen::OFF_PLAYERCONTROLLER__M_VIEWPROPERTIES == dm::off::PC_VIEW, "ViewProperties 漂移");
static_assert(dmgen::OFF_PLAYERCONTROLLER__M_BATTLEPROPERTIES == dm::off::PC_BATTLE, "BattleProperties 漂移");
static_assert(dmgen::OFF_PLAYERCONTROLLER__M_ISLOCALPLAYER == dm::off::PC_IS_LOCAL, "m_IsLocalPlayer 漂移");
static_assert(dmgen::OFF_PC_MOVEMENTPROPERTIES__SPEED == dm::off::MOV_SPEED, "speed 漂移");
static_assert(dmgen::OFF_PC_BATTLEPROPERTIES__LIFE == dm::off::BAT_LIFE, "life 漂移");
static_assert(dmgen::OFF_PC_VIEWPROPERTIES__FOGVIEWDISTANCE == dm::off::VIEW_FOG_DISTANCE, "fog 漂移");
static_assert(dmgen::OFF_KEYFACTORY__MAXKEYINDEX == dm::off::KF_MAX_KEY_INDEX, "MaxKeyIndex 漂移");
static_assert(dmgen::OFF_KEYFACTORY__S_INTXORKEY == dm::off::KF_INT_KEYS, "s_IntXorKey 漂移");

// 功能表（DMM_FEATURES）里出现的每一个字段偏移，都必须被 dump.cs 生成值钉住。
// 这比在 verify.bat 里跑运行时核对更强：任何一次编译都会检查，改错直接编不过是比回归更早的拦截。
static_assert(dmgen::OFF_PLAYERCONTROLLER__M_TALENTPROPERTIES == dm::off::PC_TALENT, "TalentProperties 漂移");
static_assert(dmgen::OFF_PC_MOVEMENTPROPERTIES__SPEEDUPFACTOR == dm::off::MOV_SPEED_UP, "speedUpFactor 漂移");
static_assert(dmgen::OFF_PC_MOVEMENTPROPERTIES__SPEEDDOWNFACTOR == dm::off::MOV_SPEED_DOWN, "speedDownFactor 漂移");
static_assert(dmgen::OFF_PC_MOVEMENTPROPERTIES__ROTATIONFACTOR == dm::off::MOV_ROTATION, "rotationFactor 漂移");
static_assert(dmgen::OFF_PC_MOVEMENTPROPERTIES__JUMPVELOCITY == dm::off::MOV_JUMP_VELOCITY, "jumpVelocity 漂移");
static_assert(dmgen::OFF_PC_MOVEMENTPROPERTIES__JUMPVARIANCE == dm::off::MOV_JUMP_VARIANCE, "jumpVariance 漂移");
static_assert(dmgen::OFF_PC_MOVEMENTPROPERTIES__JUMPINTERVAL == dm::off::MOV_JUMP_INTERVAL, "jumpInterval 漂移");
static_assert(dmgen::OFF_PC_MOVEMENTPROPERTIES__DYINGMOVE == dm::off::MOV_DYING_MOVE, "dyingMove 漂移");
static_assert(dmgen::OFF_PC_BATTLEPROPERTIES__MAXLIFE == dm::off::BAT_MAX_LIFE, "maxLife 漂移");

// 功能表自身的取值约束也做成编译期断言：下限 ≤ 默认 ≤ 上限，类型/执行方式只能是 0/1。
// 改功能表时手滑把默认值写到范围外，编不过，比运行时被限幅悄悄改掉更容易发现。
#define DMM_RANGE_CHECK(id, grp, name, unit, desc, slot, off, kind, lo, hi, def, mode) \
    static_assert((lo) <= (def) && (def) <= (hi), #id " 的默认值不在 [lo,hi] 内"); \
    static_assert((kind) == 0 || (kind) == 1, #id " 的类型只能是 0(绝对值)/1(百分比)"); \
    static_assert((mode) == 0 || (mode) == 1, #id " 的执行方式只能是 0(写字段)/1(位置驱动)");
DMM_FEATURES(DMM_RANGE_CHECK)
#undef DMM_RANGE_CHECK

} // namespace dm

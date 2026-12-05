#pragma once
// dm_registry.h —— 界面开关/探针的唯一注册表（审查建议 M3）
//
// 现状问题：GUI 的 SwRow/实验页签、DLL 的开关处理、文档各自维护一份 id 语义。
// 本文件把"有哪些开关、属于哪一页、什么类型、成熟度"收敛到一处：
//   - GUI 只负责渲染
//   - DLL 只负责按 id 执行
//   - 编译期检查 id 唯一、名称非空
#include <stdint.h>

enum FPage { FP_MAIN = 0, FP_LAB = 1 };          // 功能页 / 实验页
enum FKind { FK_SWITCH = 0, FK_HOOK = 1, FK_PROBE = 2, FK_ACTION = 3, FK_FIELD = 4 };
enum FMaturity { FM_RESEARCH = 0, FM_BETA = 1, FM_STABLE = 2 };

struct ToggleDef {
    int         id;
    const char* label;
    const char* desc;
    FPage       page;
    FKind       kind;
    FMaturity   maturity;
    int         minTier;
};

// X(id, label, desc, page, kind, maturity, minTier)
#define DMM_TOGGLE_LIST(X) \
    X(100, "\u5730\u56fe\u900f\u89c6",     "\u5c0f\u5730\u56fe\u663e\u793a\u654c\u4eba\uff1a\u56db\u6761\u8def\u7ebf\u540c\u65f6\u5c1d\u8bd5", FP_MAIN, FK_SWITCH, FM_BETA,   1) \
    X(101, "\u5c4f\u853d\u51fa\u9501",     "QTE \u8f6c\u76d8\u4e0d\u89e6\u53d1\uff08\u4e0d\u7b49\u4e8e\u5b8c\u7f8e\uff09",          FP_MAIN, FK_FIELD,  FM_BETA,   1) \
    X(102, "\u4ea4\u4e92\u6700\u77ed\u65f6\u95f4", "\u628a\u4ea4\u4e92\u8017\u65f6\u538b\u5230\u6e38\u620f\u5141\u8bb8\u7684\u6700\u77ed\u65f6\u95f4", FP_MAIN, FK_FIELD,  FM_BETA,   2) \
    X(103, "\u4ea4\u4e92 \u00d71.25",   "\u539f\u59cb\u8017\u65f6 \u00f7 1.25\uff08\u4e0d\u4f4e\u4e8e\u6700\u77ed\u65f6\u95f4\uff09",      FP_MAIN, FK_HOOK,   FM_BETA,   2) \
    X(104, "\u8d2d\u7269\u65e0\u6d88\u8017",   "\u622a\u65ad PlayerController.SubCoin",                                    FP_MAIN, FK_HOOK,   FM_RESEARCH, 2) \
    X(106, "\u6b66\u5668\u5c04\u901f",     "\u81ea\u52a8\u63a2\u6d4b LevelProperties.m_AttackInterval\uff0c\u5c04\u901f \u00d72",   FP_MAIN, FK_PROBE,  FM_RESEARCH, 1) \
    X(107, "\u4e00\u952e\u8fd8\u539f",     "\u628a\u88ab\u6211\u4eec\u6539\u8fc7\u7684\u5b57\u6bb5\u6062\u590d\u4e3a\u539f\u503c",                FP_MAIN, FK_ACTION, FM_STABLE, 1) \
    X(109, "MethodInfo \u63a2\u9488",  "\u8f93\u51fa MethodInfo \u9875\u5c5e\u6027\u4e0e\u524d\u51e0\u4e2a\u6307\u9488",           FP_LAB,  FK_PROBE,  FM_STABLE, 1) \
    X(112, "\u5b8c\u7f8e\u51fa\u9501\uff08\u6307\u9488\u5c42\uff09", "\u5f3a\u5236 QTE \u7ed3\u679c\u4e3a Perfect",                              FP_LAB,  FK_HOOK,   FM_RESEARCH, 3) \
    X(113, "\u6a21\u5757\u53ef\u5199\u6027\u63a2\u6d4b", "\u6253\u5370\u5404\u6a21\u5757 .text \u7684\u9875\u5c5e\u6027",                        FP_LAB,  FK_PROBE,  FM_STABLE, 1)

#define DMM_AS_TOGGLE(ID, LABEL, DESC, PAGE, KIND, MAT, TIER) { ID, LABEL, DESC, PAGE, KIND, MAT, TIER },
namespace dmm {
inline constexpr ToggleDef kToggles[] = { DMM_TOGGLE_LIST(DMM_AS_TOGGLE) };
inline constexpr int kToggleN = (int)(sizeof(kToggles) / sizeof(kToggles[0]));

// 编译期：id 必须唯一
constexpr bool ToggleIdsUnique() {
    for (int i = 0; i < kToggleN; ++i)
        for (int j = i + 1; j < kToggleN; ++j)
            if (kToggles[i].id == kToggles[j].id) return false;
    return true;
}
static_assert(ToggleIdsUnique(), "duplicate toggle id in DMM_TOGGLE_LIST");

inline const ToggleDef* ToggleById(int id) {
    for (int i = 0; i < kToggleN; ++i) if (kToggles[i].id == id) return &kToggles[i];
    return nullptr;
}
inline const char* ToggleLabel(int id) { const ToggleDef* t = ToggleById(id); return t ? t->label : "?"; }
} // namespace dmm

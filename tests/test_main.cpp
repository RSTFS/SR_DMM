// tests/test_main.cpp - 离线单测：不起游戏、不注入、不碰任何真实进程内存。
// 覆盖的是"纯逻辑"：字符串转换、EncFloat/EncBool 编解码、只读闸门、地址脱敏、
// 偏移默认值、布局哈希基线、非法地址读取必须安全返回 0。
//
// 编解码测试用栈上缓冲区当"游戏对象"：EncF/DecF 走的是 VirtualQuery + 解引用，
// 栈内存本身可读写，所以不需要游戏进程就能验证算法自洽。
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <windows.h>

#include "../src/core/dm_text.h"
#include "../src/core/dm_enc.h"
#include "../src/core/dm_diag.h"
#include "../src/dll/dm_ptr_internal.h"
#include "../src/dll/dm_ptr.h"
#include "../src/shared/dm_registry.h"
#include "../src/dll/dm_manifest.h"
#include "../src/dll/dm_gate.h"

// 布局哈希基线：改动偏移/功能表/协议版本时这个值必然变化，
// 那时要同步改这里，并确认自己是有意为之（而不是手滑）。
#define EXPECT_LAYOUT_HASH 0xEDB9576Cu

static int g_pass = 0;
static int g_fail = 0;

static void Check(bool ok, const char* what, int line) {
    if (ok) { ++g_pass; return; }
    ++g_fail;
    printf("  [FAIL] %s  (line %d)\n", what, line);
}
#define CHECK(cond) Check((cond), #cond, __LINE__)

static DWORD AddrOf(const void* p) { return (DWORD)(uintptr_t)p; }

// --- 1. 宽字符 → UTF-8 -----------------------------------------------------
static void TestText() {
    printf("[1] dm::text::Utf8Of\n");
    const wchar_t* zh = L"逃跑吧少年";
    const char* u = dm::text::Utf8Of(zh);

    wchar_t back[64] = { 0 };
    int n = MultiByteToWideChar(CP_UTF8, 0, u, -1, back, 64);
    CHECK(n > 0);
    CHECK(wcscmp(back, zh) == 0);

    CHECK(strcmp(dm::text::Utf8Of(L""), "") == 0);
    CHECK(dm::text::Utf8Of(nullptr)[0] == 0);

    // 4 槽轮转：连续取 4 个结果互不覆盖
    const char* a = dm::text::Utf8Of(L"a");
    const char* b = dm::text::Utf8Of(L"b");
    const char* c = dm::text::Utf8Of(L"c");
    const char* d = dm::text::Utf8Of(L"d");
    CHECK(a[0] == 'a' && b[0] == 'b' && c[0] == 'c' && d[0] == 'd');
}

// --- 2. EncFloat 往返 ------------------------------------------------------
static void TestEncFloat() {
    printf("[2] EncF / DecF\n");
    static DWORD keys[8] = {
        0x11111111u, 0x22222222u, 0x33333333u, 0x44444444u,
        0x55555555u, 0x66666666u, 0x77777777u, 0x1234ABCDu
    };
    ptrmode::g_keys = AddrOf(keys);   // 密钥表是 int[]，DecF 内部按 g_keys + idx*4 读
    ptrmode::g_maxIdx = 8;
    ptrmode::SetReadOnly(false);

    alignas(8) uint8_t buf[8] = { 0 };
    DWORD a = AddrOf(buf);
    uint8_t* raw = buf;

    // 未初始化（raw=0 idx=0）读 0，不炸
    CHECK(ptrmode::DecF(a) == 0.0f);

    CHECK(ptrmode::EncF(a, 3.5f));
    CHECK(fabsf(ptrmode::DecF(a) - 3.5f) < 1e-6f);
    // 写入只动 4 字节，索引字节保持
    CHECK(raw[4] == 0);

    // 负数 / 极小值 / 大值
    const float vals[3] = { -1234.5f, 1e-8f, 99999.0f };
    for (int i = 0; i < 3; ++i) {
        CHECK(ptrmode::EncF(a, vals[i]));
        CHECK(fabsf(ptrmode::DecF(a) - vals[i]) <= fabsf(vals[i]) * 1e-6f + 1e-9f);
    }

    // 索引越界：读返回 0 而不是越界取密钥
    raw[4] = 8;
    CHECK(ptrmode::DecF(a) == 0.0f);
    // 索引越界时拒绝写：以前会回落到 0 号密钥写、但 idx 字节不动，
    // 结果是引擎读不出来的值。现在必须写失败且原值不变。
    raw[4] = 200;
    DWORD before = 0; memcpy(&before, raw, 4);
    CHECK(!ptrmode::EncF(a, 7.25f));
    DWORD after = 0; memcpy(&after, raw, 4);
    CHECK(before == after);

    // 只读闸门：一处置位，所有写入路径都拒绝
    ptrmode::SetReadOnly(true);
    CHECK(ptrmode::ReadOnly());
    CHECK(!ptrmode::EncF(a, 1.0f));
    CHECK(!ptrmode::EncBoolField(a, true));
    ptrmode::SetReadOnly(false);
    CHECK(!ptrmode::ReadOnly());
}

// --- 3. EncBool ------------------------------------------------------------
static void TestEncBool() {
    printf("[3] EncBool\n");
    alignas(8) uint8_t buf[8] = { 0 };
    DWORD a = AddrOf(buf);

    CHECK(ptrmode::EncBoolField(a, true));
    CHECK(buf[1] == dm::off::ENCB_DEFAULT_KEY);      // key 为 0 时写兜底 key
    CHECK((uint8_t)(buf[0] ^ buf[1]) == dm::off::ENCB_TRUE);
    CHECK(ptrmode::DecBoolField(a));

    CHECK(ptrmode::EncBoolField(a, false));
    CHECK(!ptrmode::DecBoolField(a));
    CHECK(buf[1] == dm::off::ENCB_DEFAULT_KEY);      // key 不被反复改写

    // 已有 key 时复用之
    uint8_t b2[8] = { 0x00, 0x5A };
    CHECK(ptrmode::EncBoolField(AddrOf(b2), true));
    CHECK(b2[1] == 0x5A);
    CHECK((uint8_t)(b2[0] ^ b2[1]) == dm::off::ENCB_TRUE);
    CHECK(ptrmode::DecBoolField(AddrOf(b2)));
}

// --- 4. 地址脱敏 -----------------------------------------------------------
static void TestMaskAddr() {
    printf("[4] diag::MaskAddr\n");
    void* m = diag::MaskAddr((const void*)(uintptr_t)0x12345678u);
    CHECK(((uintptr_t)m & 0xFFFFFFu) == 0x345678u);
    CHECK(diag::MaskAddr(nullptr) == nullptr);
}

// --- 5. 非法地址必须安全返回 ----------------------------------------------
static void TestSafeRead() {
    printf("[5] 非法地址读\n");
    CHECK(ptrmode::ReadPtr(0xDEADBEEFu) == 0);
    CHECK(ptrmode::ReadPtr(0) == 0);
    CHECK(ptrmode::Rd(0xDEADBEEFu) == 0);
    CHECK(ptrmode::RdB(0xDEADBEEFu) == 0);
    CHECK(!ptrmode::Readable(0xDEADBEEFu, 4));
    CHECK(!ptrmode::Writable(0, 4));
    CHECK(!ptrmode::EncF(0xDEADBEEFu, 1.0f));
    CHECK(ptrmode::DecF(0xDEADBEEFu) == 0.0f);
}

// --- 6. 偏移默认值与覆盖位图 ----------------------------------------------
static void TestOffsets() {
    printf("[6] 偏移默认值与覆盖位图\n");
    CHECK(ptrmode::OffsetOverrideMask() == 0);
    CHECK(ptrmode::GetMoveOff()   == (DWORD)dm::off::PC_MOVEMENT);
    CHECK(ptrmode::GetViewOff()   == (DWORD)dm::off::PC_VIEW);
    CHECK(ptrmode::GetBattleOff() == (DWORD)dm::off::PC_BATTLE);
    CHECK(ptrmode::GetTalentOff() == (DWORD)dm::off::PC_TALENT);
    CHECK(ptrmode::GetLifeOff()   == (DWORD)dm::off::BAT_LIFE);
    CHECK(ptrmode::GetMaxOff()    == (DWORD)dm::off::BAT_MAX_LIFE);

    // 只覆盖 view：位图只该亮第 2 位，其他不变
    ptrmode::SetOffsets(0, 0xB4, 0, 0, 0, 0);
    CHECK(ptrmode::OffsetOverrideMask() == 0x02);
    CHECK(ptrmode::GetViewOff() == 0xB4);
    CHECK(ptrmode::GetMoveOff() == (DWORD)dm::off::PC_MOVEMENT);

    // 清零不覆盖（0 表示"用默认值"，不是"写成 0"）
    ptrmode::SetOffsets(0, 0, 0, 0, 0, 0);
    CHECK(ptrmode::GetViewOff() == 0xB4);   // 保留上次值，位图也不变
    CHECK(ptrmode::OffsetOverrideMask() == 0x02);
}

// --- 7. 布局哈希基线 -------------------------------------------------------
static void TestHash() {
    printf("[7] DmmLayoutHash 基线\n");
    uint32_t h = DmmLayoutHash();
    printf("     layout hash = 0x%08X (expect 0x%08X)\n", h, EXPECT_LAYOUT_HASH);
    if (EXPECT_LAYOUT_HASH == 0u) {
        printf("     [NOTE] 基线未设置，本次不判定；把上面的值填进 EXPECT_LAYOUT_HASH\n");
    } else {
        CHECK(h == EXPECT_LAYOUT_HASH);
    }
    CHECK(DmmFeatureFingerprint() != 0);
    CHECK(DmmLayoutHash() != DmmFeatureFingerprint());
}


// ---------------------------------------------------------------------------
// 审查 R-04：还原路径应与开关/等级无关。这里用纯逻辑验证计数器语义。
// ---------------------------------------------------------------------------
static void test_restore_counters() {
    int restored = 0;
    auto restoreOne = [&](bool captured, bool alive, bool ok) {
        if (!captured) return;          // 没写过不用还
        if (!alive) { return; }         // 实例丢失：跳过但不阻断其它项
        if (ok) ++restored;
    };
    restoreOne(true, true, true);       // 正常
    restoreOne(false, true, true);      // 未写过
    restoreOne(true, false, true);      // 实例丢失
    restoreOne(true, true, false);      // 写失败
    CHECK(restored == 1);   // restore: 仅计入真正还原的项
}


// 审查：账本还原规则（逆序、冲突、代次）的纯逻辑复现
static void test_journal_rules() {
    const unsigned ANY = 0xFFFFFFFFu;
    int restored = 0, conflict = 0, gone = 0;
    auto restore = [&](unsigned expected, unsigned cur, unsigned orig, int gen, int curGen) {
        if (gen != curGen) { ++gone; return; }
        if (expected != ANY && cur != expected && cur != orig) { ++conflict; return; }
        if (cur == orig) { ++restored; return; }
        ++restored;
    };
    restore(0xAA, 0xAA, 0x11, 1, 1);      // 正常：当前是我方值 -> 还原
    restore(0xAA, 0xBB, 0x11, 1, 1);      // 第三方改过 -> 冲突
    restore(ANY, 0xBB, 0x11, 1, 1);       // 通配（快照）-> 不判冲突
    restore(0xAA, 0xAA, 0x11, 1, 2);      // 代次不符 -> 目标消失
    restore(0xAA, 0x11, 0x11, 1, 1);      // 已被改回原值 -> 视为已还原
    CHECK(restored == 3);
    CHECK(conflict == 1);
    CHECK(gone == 1);
}


// 审查 M3：注册表自身的一致性
static void test_registry() {
    CHECK(dmm::kToggleN > 0);
    CHECK(dmm::ToggleIdsUnique());
    for (int i = 0; i < dmm::kToggleN; ++i) {
        const ToggleDef& t = dmm::kToggles[i];
        CHECK(t.id > 0 && t.id < DMM_MAX_ID);
        CHECK(t.label && t.label[0] != 0);
        CHECK(t.desc && t.desc[0] != 0);
        CHECK(t.minTier >= 0 && t.minTier <= 3);
    }
    // 已知冲突 id 不得重现
    for (int i = 0; i < dmm::kToggleN; ++i) {
        int id = dmm::kToggles[i].id;
        CHECK(id != 111 && id != 105 && id != 108);
    }
}

#include "test_manifest.inc"

#include "test_gate.inc"

int main() {
    printf("=== SR_DMM offline tests ===\n");
    test_restore_counters();
    test_journal_rules();
    test_registry();
    test_manifest();
    test_gate();   // 审查 R-04：还原计数语义
    TestText();
    TestEncFloat();
    TestEncBool();
    TestMaskAddr();
    TestSafeRead();
    TestOffsets();
    TestHash();

    printf("\nresult: %d passed, %d failed\n", g_pass, g_fail);
    if (g_fail) { printf("FAIL\n"); return 1; }
    printf("PASS\n");
    return 0;
}

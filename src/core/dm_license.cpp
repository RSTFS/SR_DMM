// dm_license.cpp - 本地凭证实现（无网络）
#include "dm_license.h"
#include "dm_diag.h"
#include "dm_ed25519.h"
#include "dm_hwid.h"
#include <stdio.h>
#include <string.h>
#include <wincrypt.h>
#include <intrin.h>
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")

namespace lic {


// 固定公钥（拆段存放，避免被一次性替换）
static const char kPk1[] = "gAI1j0S6h934YEruCw8D";
static const char kPk2[] = "Fq5nq7GuGRVo9uD7AJlIZmY=";   // Ed25519 实现就位后置 true，此前只警告不拒绝
static State  g_state = ST_NONE;
static char   g_subject[64] = { 0 };
static char   g_expiry[16]  = { 0 };
static unsigned g_feat = 0;
static char   g_pk[64]  = { 0 };   // base64 公钥
static char   g_sig[128] = { 0 };  // base64 签名
static char   g_note[64] = { 0 };
static char   g_hw[32]   = { 0 };
static char   g_featStr[16] = { 0 };
static char   g_tier[32] = { 0 };
static char   g_seats[16] = { 0 };
static char   g_mode[16]  = { 0 };   // specified / none（auto 已废弃）

// 最小 base64 解码（仅用于 pk/sig）
static int B64Decode(const char* in, uint8_t* out, int cap) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int n = 0; unsigned buf = 0; int bits = 0;
    for (const char* p = in; *p && n < cap; ++p) {
        const char* q = strchr(tbl, *p);
        if (!q) { if (*p == '=') break; continue; }
        buf = (buf << 6) | (unsigned)(q - tbl); bits += 6;
        if (bits >= 8) { bits -= 8; out[n++] = (uint8_t)((buf >> bits) & 0xFF); }
    }
    return n;
}

static void CopyStr(char* dst, int cap, const char* src) {
    if (!dst || cap <= 0) return;
    strncpy_s(dst, cap, src ? src : "", _TRUNCATE);
}

// ---- 机器指纹：复合硬件信息（见 dm_hwid.cpp） ----
void MachineId(char* out, int cap) { hwid::MachineId(out, cap); }

// ---- DPAPI 缓存：验证通过后写 %s\\license.cache ----
static bool CacheWrite(const char* dir, const char* payload) {
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\license.cache", dir);
    DATA_BLOB in = { (DWORD)strlen(payload), (BYTE*)payload };
    DATA_BLOB out = { 0, nullptr };
    if (!CryptProtectData(&in, L"SR_DMM", nullptr, nullptr, nullptr, 0, &out)) return false;
    FILE* f = nullptr;
    bool ok = (fopen_s(&f, path, "wb") == 0 && f);
    if (ok) { fwrite(out.pbData, 1, out.cbData, f); fclose(f); }
    LocalFree(out.pbData);
    return ok;
}

static bool CacheRead(const char* dir, char* out, int cap) {
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\license.cache", dir);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "rb") != 0 || !f) return false;
    static BYTE buf[2048];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    DATA_BLOB in = { (DWORD)n, buf }, plain = { 0, nullptr };
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &plain)) return false;
    int m = (int)(plain.cbData < (DWORD)(cap - 1) ? plain.cbData : (DWORD)(cap - 1));
    memcpy(out, plain.pbData, m); out[m] = 0;
    LocalFree(plain.pbData);
    return true;
}

// ---- 到期检查：与系统时间比较，并把最近运行时间写注册表防回拨 ----
static int g_cachedLastRun = 0;   // 缓存里记录的上次运行（防删注册表）

static bool CheckExpiry(const char* expiry) {
    int y = 0, m = 0, d = 0;
    if (sscanf_s(expiry, "%d-%d-%d", &y, &m, &d) != 3) return false;
    SYSTEMTIME st; GetLocalTime(&st);
    int now = st.wYear * 10000 + st.wMonth * 100 + st.wDay;
    int exp = y * 10000 + m * 100 + d;

    // 时钟回拨检测：上次运行日期大于今天即判为异常（零容忍）
    HKEY k = nullptr;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\SR_DMM", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        DWORD sz = 0; int last = 0;
        bool hasReg = (RegQueryValueExA(k, "last_run", nullptr, nullptr, (LPBYTE)&last, &sz) == ERROR_SUCCESS);
        int maxLast = hasReg ? last : 0;
        if (g_cachedLastRun > maxLast) maxLast = g_cachedLastRun;   // 取两者最大，删注册表也没用
        if (maxLast > (int)now) { RegCloseKey(k); return false; }   // 严格：任何未来日期均判为回拨
        RegSetValueExA(k, "last_run", 0, REG_DWORD, (const BYTE*)&now, sizeof(now));
        RegCloseKey(k);
    }
    return now <= exp;
}

// 从缓存中读取上次运行日（只用于回拨检测，不授予授权）
static int CacheLastRun(const char* dir) {
    char buf[128] = { 0 };
    if (!CacheRead(dir, buf, sizeof(buf))) return 0;
    char* p1 = strchr(buf, ';');
    if (!p1) return 0;
    char* p2 = strchr(p1 + 1, ';');
    if (!p2) return 0;
    return atoi(p2 + 1);
}

State Load(const char* dir, char* info, int cap) {
    g_state = ST_NONE;
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\license.lic", dir);

    FILE* f = nullptr;
    if (fopen_s(&f, path, "r") != 0 || !f) {
        // 回落：%USERPROFILE%\.srdmm\license.lic（防止更新/重建后丢失）
        char alt[MAX_PATH] = { 0 };
        char home[MAX_PATH] = { 0 };
        DWORD hn = GetEnvironmentVariableA("USERPROFILE", home, MAX_PATH);
        if (hn > 0 && hn < MAX_PATH) {
            _snprintf_s(alt, sizeof(alt), _TRUNCATE, "%s\\.srdmm\\license.lic", home);
            if (fopen_s(&f, alt, "r") == 0 && f) { CopyStr(path, sizeof(path), alt); }
        }
    }
    if (fopen_s(&f, path, "r") != 0 || !f) {
        // 没有许可证文件：直接判为未授权
        // （旧版本允许凭 DPAPI 缓存“离线续用”，但缓存无法签名，同机可伪造 → 已废弃）
        g_state = ST_NONE; CopyStr(info, cap, "no license"); return g_state;
    }
    char line[256] = { 0 };
    while (fgets(line, sizeof(line), f)) {
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char* key = line; char* val = eq + 1;
        while (*val == ' ') ++val;
        size_t n = strlen(val); while (n && (val[n-1] == '\n' || val[n-1] == '\r' || val[n-1] == ' ')) val[--n] = 0;
        if (!_stricmp(key, "sub"))  CopyStr(g_subject, sizeof(g_subject), val);
        else if (!_stricmp(key, "exp")) CopyStr(g_expiry, sizeof(g_expiry), val);
        else if (!_stricmp(key, "feat")) { g_feat = (unsigned)strtoul(val, nullptr, 0); CopyStr(g_featStr, sizeof(g_featStr), val); }
        else if (!_stricmp(key, "hw"))  CopyStr(g_hw,  sizeof(g_hw),  val);
        else if (!_stricmp(key, "tier")) CopyStr(g_tier, sizeof(g_tier), val);
        else if (!_stricmp(key, "seats")) CopyStr(g_seats, sizeof(g_seats), val);
        else if (!_stricmp(key, "mode"))  CopyStr(g_mode, sizeof(g_mode), val);
        else if (!_stricmp(key, "pk"))  CopyStr(g_pk, sizeof(g_pk), val);
        else if (!_stricmp(key, "sig")) CopyStr(g_sig, sizeof(g_sig), val);
        else if (!_stricmp(key, "note")) CopyStr(g_note, sizeof(g_note), val);
    }
    fclose(f);

    if (!g_expiry[0]) { g_state = ST_BADFILE; CopyStr(info, cap, "bad license"); return g_state; }

    // 强制验签：缺少 pk/sig 就当作损坏，避免“删两行就跳过验签”
    if (!g_pk[0] || !g_sig[0]) {
        g_state = ST_BADFILE; CopyStr(info, cap, "unsigned license"); return g_state;
    }
    if (g_pk[0] && g_sig[0]) {
        uint8_t pk[32] = { 0 }, sig[64] = { 0 };
        char payload[256];
        _snprintf_s(payload, sizeof(payload), _TRUNCATE,
                    "sub=%s|exp=%s|hw=%s|note=%s|tier=%s|mode=%s",
                    g_subject, g_expiry, g_hw, g_note, g_tier, g_mode);
        int pkn = B64Decode(g_pk, pk, 32), sgn = B64Decode(g_sig, sig, 64);
        char pinned[64];
        _snprintf_s(pinned, sizeof(pinned), _TRUNCATE, "%s%s", kPk1, kPk2);
        if (_stricmp(g_pk, pinned) != 0) {
            g_state = ST_TAMPER; CopyStr(info, cap, "pk mismatch"); return g_state;
        }
        bool sigOk = (pkn == 32 && sgn == 64) &&
                     ed25519_verify(pk, sig, (const uint8_t*)payload, (int)strlen(payload));
        // 验签失败永远致命（不再留任何“降级”开关，避免改 .data 就能关掉验签）
        if (!sigOk) { g_state = ST_TAMPER; CopyStr(info, cap, "sig bad"); return g_state; }
    }
    if (!CheckExpiry(g_expiry)) { g_state = ST_EXPIRED; CopyStr(info, cap, "expired"); return g_state; }

    g_cachedLastRun = CacheLastRun(dir);   // 双源回拨检测

    // ---- 指纹模式 ----
    char mid[64] = { 0 };   // 16 位指纹 + NUL，预留余量
    MachineId(mid, sizeof(mid));
    if (g_mode[0] && !_stricmp(g_mode, "specified")) {
        if (!g_hw[0] || _stricmp(g_hw, mid) != 0) {
            char dbg[MAX_PATH];
            _snprintf_s(dbg, sizeof(dbg), _TRUNCATE, "%s\\hw_debug.txt", dir);
            FILE* df = nullptr;
            if (fopen_s(&df, dbg, "w") == 0 && df) {
                fprintf(df, "license hw=%s\nmachine  hw=%s\n", g_hw, mid);
                fclose(df);
            }
            g_state = ST_TAMPER; CopyStr(info, cap, "hw mismatch"); return g_state;
        }
    } else if (g_mode[0] && _stricmp(g_mode, "none") != 0) {
        // 只允许 specified / none（旧版 auto 等一律拒绝）
        g_state = ST_TAMPER; CopyStr(info, cap, "unsupported mode"); return g_state;
    }

    {
        char blob[96];
        SYSTEMTIME st; GetLocalTime(&st);
        int today = st.wYear * 10000 + st.wMonth * 100 + st.wDay;
        _snprintf_s(blob, sizeof(blob), _TRUNCATE, "%s;%s;%d", g_expiry, g_hw, today);
        CacheWrite(dir, blob);
    }
    g_state = ST_VALID;
    CopyStr(info, cap, "ok");
    return g_state;
}

State Current() { return g_state; }
const char* StateText() {
    switch (g_state) {
    case ST_VALID:   return "\u5df2\u6388\u6743";
    case ST_EXPIRED: return "\u5df2\u8fc7\u671f";
    case ST_BADFILE: return "\u8bb8\u53ef\u8bc1\u635f\u574f";
    case ST_TAMPER:  return "\u635f\u574f/\u7bc6\u6539";
    case ST_REVOKED: return "已吊销";  // 黑名单命中
    default:         return "\u672a\u627e\u5230\u8bb8\u53ef\u8bc1";
    }
}
const char* Subject() { return g_subject; }
const char* Expiry()  { return g_expiry; }
unsigned Features()   { return g_feat; }
const char* Tier()    { return g_tier[0] ? g_tier : "-"; }
const char* Seats()   { return g_seats[0] ? g_seats : "-"; }
const char* Mode()    { return g_mode[0] ? g_mode : "-"; }

int TierRank() {
    if (g_state != ST_VALID) return 0;
    if (!_stricmp(g_tier, "BASIC")) return 1;
    if (!_stricmp(g_tier, "PRO"))   return 2;
    if (!_stricmp(g_tier, "RS"))    return 3;
    return 0;
}

int DaysLeft() {
    int y = 0, m = 0, d = 0;
    if (sscanf_s(g_expiry, "%d-%d-%d", &y, &m, &d) != 3) return -1;
    SYSTEMTIME st; GetLocalTime(&st);
    // 简单按日期序列值相减的近似（足够用于界面显示）
    int nowD = st.wYear * 365 + st.wMonth * 30 + st.wDay;
    int expD = y * 365 + m * 30 + d;
    return expD - nowD;
}

} // namespace lic

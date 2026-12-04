#pragma once
// dm_license.h - 本地凭证：许可证解析 / 到期检查 / DPAPI 加密缓存
// 签名校验留出接口（License_SetPublicKey / License_VerifySig），
// 默认未配置公钥时只校验到期与指纹，便于先跑通流程。
#include <windows.h>

namespace lic {

enum State { ST_NONE = 0, ST_VALID = 1, ST_EXPIRED = 2, ST_BADFILE = 3, ST_TAMPER = 4, ST_REVOKED = 5 };

// 载入并校验许可证（相对运行目录的 license.lic）
State Load(const char* dir, char* info, int cap);

// 当前状态与摘要（GUI 显示用）
State Current();
const char* StateText();
const char* Subject();     // 客户名
const char* Expiry();      // 到期日
const char* Tier();        // 等级 BASIC/PRO/RS
const char* Seats();       // 席位
const char* Mode();        // 指纹模式 specified/auto/none
int         TierRank();   // BASIC=1 PRO=2 RS=3，无效/ 未授权=0
int         DaysLeft();    // 剩余天数（负数 = 已过期）

// 机器指纹（CPU + 卷序列号，SHA-256 前 12 位十六进制）
void MachineId(char* out, int cap);

} // namespace lic

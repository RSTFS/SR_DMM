#pragma once
// dm_ui.h - 界面功能定义（GUI 与 DLL 共用）
// 每个条目 = 一个复选框或一个控制台按钮。

struct UiToggle {
    int         id;       // 100+ ；写入 shm.on[id]
    const char* page;     // 页面名
    const char* section;  // 分区名（空 = 无分区）
    const char* label;    // 复选框文字
    const char* desc;     // 悬停说明
};

struct UiAction {
    int         id;       // 1000+ ；写入 shm.actionId
    const char* page;
    const char* label;
    const char* desc;
    const char* const* options;  // 下拉框选项（nullptr = 纯按钮）
    int         optionCount;
};

// ---------- 实用功能 / 实用功能2 ----------
static const UiToggle kToggles[] = {
    // 分区一：视野
    { 100, "\u5b9e\u7528\u529f\u80fd",  "\u89c6\u91ce",       "\u5730\u56fe\u900f\u89c6",   "\u5c0f\u5730\u56fe\u663e\u793a\u5168\u56fe" },
    { 101, "\u5b9e\u7528\u529f\u80fd",  "\u89c6\u91ce",       "\u6a21\u578b\u900f\u89c6",   "\u5c4f\u853d\u906e\u6321\u7269\u6e32\u67d3\u5efa\u7b51" },
    { 102, "\u5b9e\u7528\u529f\u80fd",  "\u89c6\u91ce",       "\u9ad8\u4eae\u5730\u56fe",   "\u5730\u56fe\u4eae\u5ea6\u63d0\u5347" },
    { 103, "\u5b9e\u7528\u529f\u80fd",  "\u89c6\u91ce",       "\u6ed1\u8f6e\u89c6\u91ce",   "\u6eda\u8f6e\u8c03\u6574\u89c6\u91ce\u8ddd\u79bb" },
    // 分区二：道具
    { 110, "\u5b9e\u7528\u529f\u80fd",  "\u9053\u5177",       "\u8d2d\u7269\u65e0\u6d88\u8017", "\u8d2d\u4e70\u9053\u5177\u4e0d\u6263\u91d1\u5e01" },
    { 111, "\u5b9e\u7528\u529f\u80fd",  "\u9053\u5177",       "\u9053\u5177\u65e0\u51b7\u5374", "\u9053\u5177\u4f7f\u7528\u540e\u4e0d\u8fdb\u5165\u51b7\u5374" },
    { 112, "\u5b9e\u7528\u529f\u80fd",  "\u9053\u5177",       "\u8fdc\u7a0b\u9053\u5177",   "\u6295\u63b7\u7c7b\u9053\u5177\u53ef\u8fdc\u7a0b\u6295\u63b7" },
    { 113, "\u5b9e\u7528\u529f\u80fd",  "\u9053\u5177",       "\u6b7b\u4ea1\u8d2d\u7269",   "\u5012\u5730\u540e\u4ecd\u53ef\u8d2d\u7269\u4e0e\u4f7f\u7528\u9053\u5177" },
    { 114, "\u5b9e\u7528\u529f\u80fd",  "\u9053\u5177",       "\u9053\u5177\u8303\u56f4\u589e\u5927", "\u9053\u5177\u4f5c\u7528\u8303\u56f4\u653e\u5927" },
    // 分区三：武器
    { 120, "\u5b9e\u7528\u529f\u80fd",  "\u6b66\u5668",       "\u6ee1\u7ea7\u653b\u901f",   "\u4ee5\u6ee1\u7ea7\u5c5e\u6027\u7684\u653b\u901f\u5f00\u706b" },
    { 121, "\u5b9e\u7528\u529f\u80fd",  "\u6b66\u5668",       "\u65e0\u51b7\u5c04\u901f",   "\u53d6\u6d88\u5c04\u901f\u95f4\u9694" },
    { 122, "\u5b9e\u7528\u529f\u80fd",  "\u6b66\u5668",       "\u65e0\u9650\u5b50\u5f39",   "\u5f39\u5323\u4e0d\u51cf\u5c11" },
    { 123, "\u5b9e\u7528\u529f\u80fd",  "\u6b66\u5668",       "\u65e0\u540e\u5750\u529b",   "\u53d6\u6d88\u540e\u5750\u529b\u4e0e\u6269\u6563" },
    { 124, "\u5b9e\u7528\u529f\u80fd",  "\u6b66\u5668",       "\u79d2\u6362\u5f39\u5323",   "\u6362\u5f39\u52a8\u4f5c\u77ac\u95f4\u5b8c\u6210" },
    { 125, "\u5b9e\u7528\u529f\u80fd",  "\u6b66\u5668",       "\u771f\u5b9e\u4f24\u5bb3",   "\u5ffd\u7565\u62a4\u76fe\u76f4\u63a5\u9020\u6210\u4f24\u5bb3" },
    { 126, "\u5b9e\u7528\u529f\u80fd",  "\u6b66\u5668",       "\u5b50\u5f39\u8fde\u5c04",   "\u4e00\u6b21\u6e05\u7a7a\u5f39\u5323" },
    // 分区：人物
    { 130, "\u5b9e\u7528\u529f\u80fd2", "\u4eba\u7269",       "\u79fb\u52a8\u52a0\u901f",   "\u4eba\u7269\u79fb\u52a8\u901f\u5ea6\u63d0\u5347" },
    { 131, "\u5b9e\u7528\u529f\u80fd2", "\u4eba\u7269",       "\u8d85\u7ea7\u8df3\u8dc3",   "\u8df3\u8dc3\u9ad8\u5ea6\u63d0\u5347" },
    { 132, "\u5b9e\u7528\u529f\u80fd2", "\u4eba\u7269",       "\u4eba\u7269\u722c\u5899",   "\u9760\u5899\u5373\u53ef\u6500\u722c" },
    { 133, "\u5b9e\u7528\u529f\u80fd2", "\u4eba\u7269",       "\u5feb\u901f\u8f6c\u5411",   "\u8f6c\u5411\u901f\u5ea6\u63d0\u5347" },
    { 134, "\u5b9e\u7528\u529f\u80fd2", "\u4eba\u7269",       "\u4eba\u7269\u7a7f\u5899",   "\u53ef\u7a7f\u8fc7\u90e8\u5206\u5899\u4f53" },
    { 135, "\u5b9e\u7528\u529f\u80fd2", "\u4eba\u7269",       "\u4eba\u7269\u9501\u8840",   "\u751f\u547d\u503c\u4e0d\u4e0b\u964d" },
    { 136, "\u5b9e\u7528\u529f\u80fd2", "\u4eba\u7269",       "\u6b7b\u4ea1\u590d\u6d3b",   "\u5012\u5730\u540e\u81ea\u52a8\u590d\u6d3b" },
    // 分区四：交互
    { 140, "\u5b9e\u7528\u529f\u80fd2", "\u4ea4\u4e92",       "\u5f00\u7269\u52a0\u901f",   "\u5f00\u9501/\u62c6\u7269\u901f\u5ea6\u63d0\u5347" },
    { 141, "\u5b9e\u7528\u529f\u80fd2", "\u4ea4\u4e92",       "\u5f00\u7269\u4e0d\u65ad",   "\u79fb\u52a8\u4e0d\u4e2d\u65ad\u5f00\u7269" },
    { 142, "\u5b9e\u7528\u529f\u80fd2", "\u4ea4\u4e92",       "\u5b8c\u7f8e\u5f00\u9501",   "\u5f00\u9501\u7ed3\u7b97\u4e3a\u5b8c\u7f8e" },
    { 143, "\u5b9e\u7528\u529f\u80fd2", "\u4ea4\u4e92",       "\u5c4f\u853d\u51fa\u9501",   "\u4e0d\u663e\u793a\u5f00\u9501\u5c0f\u6e38\u620f" },
    // 分区五：其他
    { 150, "\u5b9e\u7528\u529f\u80fd2", "\u5176\u4ed6",       "R \u952e\u77ac\u79fb",      "\u6309 R \u77ac\u95f4\u79fb\u52a8\u5230\u6307\u5411\u4f4d\u7f6e" },
    { 151, "\u5b9e\u7528\u529f\u80fd2", "\u5176\u4ed6",       "F1 \u52a0\u91d1\u5e01",     "\u6309 F1 \u589e\u52a0\u91d1\u5e01" },
    { 152, "\u5b9e\u7528\u529f\u80fd2", "\u5176\u4ed6",       "\u4efb\u52a1\u5feb\u901f\u5b8c\u6210", "\u5bf9\u5c40\u4efb\u52a1\u81ea\u52a8\u5b8c\u6210" },
};

// 哪些开关已接入真实写入（GUI 用来标注“未实现”）
inline int ImplementedLevel(int id) {
    // 2 = 已验证有效（实测后才标）  1 = 已接入待验证  0 = 未实现
    switch (id) {
    case 100: case 101: case 102: case 103:
    case 110: case 111: case 112: case 113: case 114:
    case 120: case 121:
    case 130: case 131: case 132: case 133: case 135: case 136:
    case 140: case 142: case 143:
    case 150: case 151: case 152:
        return 1;
    default: return 0;
    }
}

// 未实现项的阻塞原因（GUI 直接显示）
inline const char* BlockedReason(int id) {
    switch (id) {
    case 122: case 123: case 124: case 125: case 126: return "需服务端同步";
    case 134:                       return "需物理层";
    case 141:                       return "无可用字段";
    default:                        return "未实现";
    }
}

// ---------- 控制台 ----------
static const char* kCoinTypes[] = { "\u91d1\u5e01", "\u94bb\u77f3", "\u4ee3\u5e01" };
static const char* kEmotes[] = { "\u52a8\u4f5c1", "\u52a8\u4f5c2", "\u52a8\u4f5c3", "\u52a8\u4f5c4" };

static const UiAction kActions[] = {
    { 1000, "\u63a7\u5236\u53f0", "\u52a0\u91d1\u5e01", "\u4e0b\u62c9\u9009\u62e9\u8d27\u5e01\u7c7b\u578b", kCoinTypes, 3 },
    { 1001, "\u63a7\u5236\u53f0", "\u590d\u6d3b",     "\u81ea\u5df1\u7acb\u5373\u590d\u6d3b", nullptr, 0 },
    { 1002, "\u63a7\u5236\u53f0", "\u52a0\u8840",     "\u751f\u547d\u503c\u6062\u590d", nullptr, 0 },
    { 1003, "\u63a7\u5236\u53f0", "\u6263\u8840",     "\u751f\u547d\u503c\u51cf\u5c11", nullptr, 0 },
    { 1004, "\u63a7\u5236\u53f0", "\u9501\u8840",     "\u751f\u547d\u503c\u4e0d\u4e0b\u964d", nullptr, 0 },
    { 1005, "\u63a7\u5236\u53f0", "\u52a0\u7981\u95ed\u5012\u8ba1\u65f6", "\u7981\u95ed\u65f6\u95f4\u5ef6\u957f", nullptr, 0 },
    { 1006, "\u63a7\u5236\u53f0", "\u4f20\u9001",     "\u8c03\u7528\u4f20\u9001\u95e8\u9053\u5177", nullptr, 0 },
    { 1007, "\u63a7\u5236\u53f0", "\u98de\u5929",     "\u4eba\u7269\u4e0a\u5347", nullptr, 0 },
    { 1008, "\u63a7\u5236\u53f0", "\u505a\u52a8\u4f5c", "\u4e0b\u62c9\u9009\u62e9\u52a8\u4f5c", kEmotes, 4 },
    { 1009, "\u63a7\u5236\u53f0", "\u5b9a\u4eba",     "\u5b9a\u4f4f\u76ee\u6807", nullptr, 0 },
    { 1010, "\u63a7\u5236\u53f0", "\u89e3\u5b9a",     "\u89e3\u9664\u5b9a\u8eab", nullptr, 0 },
    { 1011, "\u63a7\u5236\u53f0", "\u796d\u5929",     "\u76f4\u63a5\u5224\u5b9a\u5931\u8d25", nullptr, 0 },
    { 1012, "\u63a7\u5236\u53f0", "\u65ad\u7ebf",     "\u65ad\u5f00\u8fde\u63a5", nullptr, 0 },
    { 1013, "\u63a7\u5236\u53f0", "\u8e22\u51fa\u5bf9\u5c40", "\u5c06\u76ee\u6807\u79fb\u51fa\u5bf9\u5c40", nullptr, 0 },
    { 1014, "\u63a7\u5236\u53f0", "\u5c01\u53f7",     "\u5c01\u7981\u76ee\u6807\u8d26\u53f7", nullptr, 0 },
    { 1015, "\u63a7\u5236\u53f0", "\u9003\u51fa\u751f\u5929", "\u76f4\u63a5\u5224\u5b9a\u80dc\u5229", nullptr, 0 },
};

static const char* kUiPages[] = { "\u5b9e\u7528\u529f\u80fd", "\u5b9e\u7528\u529f\u80fd2", "\u63a7\u5236\u53f0" };
static const int kUiPageCount = 3;

#include "dm_manifest.h"
#include "../core/dm_diag.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace manifest {

static State  g_state = M_NONE;
static Identity g_want = { 0, 0, 0 };
static char   g_ver[64] = { 0 };
static char   g_gen[64] = { 0 };

struct Row { char key[96]; uint32_t value; bool stable; };
static Row g_fields[256];  static int g_fieldN = 0;
static Row g_methods[256]; static int g_methodN = 0;

static void Trim(char* s) {
    if (!s) return;
    size_t n = strlen(s);
    while (n && (s[n-1] == '\r' || s[n-1] == '\n' || s[n-1] == ' ' || s[n-1] == '\t')) s[--n] = 0;
    char* p = s; while (*p == ' ' || *p == '\t') ++p;
    if (p != s) memmove(s, p, strlen(p) + 1);
}

static void CopyStr(char* dst, size_t cap, const char* src) {
    if (!cap) return;
    _snprintf_s(dst, cap, _TRUNCATE, "%s", src ? src : "");
}

static bool ParseHex(const char* s, uint32_t* out) {
    if (!s) return false;
    char* end = nullptr;
    unsigned long v = strtoul(s, &end, 16);
    if (end == s) return false;
    *out = (uint32_t)v;
    return true;
}

const char* StateName(State s) {
    switch (s) {
    case M_OK:          return "OK";
    case M_MISMATCH:    return "MISMATCH";
    case M_PARSE_ERROR: return "PARSE_ERROR";
    default:            return "NONE";
    }
}

State Current() { return g_state; }
const char* GameVersion() { return g_ver; }
const char* GeneratedAt() { return g_gen; }
int FieldCount() { return g_fieldN; }
int MethodCount() { return g_methodN; }

static Row* FindRow(Row* rows, int n, const char* key) {
    for (int i = 0; i < n; ++i) if (strcmp(rows[i].key, key) == 0) return &rows[i];
    return nullptr;
}

uint32_t FieldOffset(const char* key, bool* ok) {
    if (ok) *ok = false;
    if (!key) return 0;
    Row* r = FindRow(g_fields, g_fieldN, key);
    if (!r) return 0;
    if (ok) *ok = true;
    return r->value;
}

uint32_t MethodRva(const char* key, bool* ok) {
    if (ok) *ok = false;
    if (!key) return 0;
    Row* r = FindRow(g_methods, g_methodN, key);
    if (!r) return 0;
    if (ok) *ok = true;
    return r->value;
}

static void ParseRow(char* line, Row* rows, int cap, int* n, const char* secName, int secNameLen) {
    char* eq = strchr(line, '=');
    if (!eq) return;
    *eq = 0;
    char* key = line;
    char* val = eq + 1;
    Trim(key); Trim(val);
    if (!key[0] || !val[0]) return;
    // 值形式：0xOFF 或 0xOFF:1 （:1 表示稳定）
    char* colon = strchr(val, ':');
    bool stable = false;
    if (colon) { *colon = 0; stable = (colon[1] == '1'); }
    uint32_t v = 0;
    if (!ParseHex(val, &v)) return;
    if (*n >= cap) return;
    CopyStr(rows[*n].key, sizeof(rows[*n].key), key);
    rows[*n].value = v;
    rows[*n].stable = stable;
    ++(*n);
}

State Load(const char* path) {
    g_fieldN = g_methodN = 0;
    g_ver[0] = g_gen[0] = 0;
    memset(&g_want, 0, sizeof(g_want));

    FILE* f = nullptr;
    if (!path || fopen_s(&f, path, "r") != 0 || !f) {
        g_state = M_NONE;
        diag::DLOGE("D081", "未找到 Manifest（%s），默认只读", path ? path : "?");
        return g_state;
    }

    enum Sec { S_NONE, S_META, S_FIELDS, S_METHODS } sec = S_NONE;
    char line[512];
    int badLines = 0;
    while (fgets(line, sizeof(line), f)) {
        Trim(line);
        if (!line[0] || line[0] == '#') continue;
        if (line[0] == '[') {
            if (!strcmp(line, "[meta]"))         sec = S_META;
            else if (!strcmp(line, "[fields]"))  sec = S_FIELDS;
            else if (!strcmp(line, "[methods]")) sec = S_METHODS;
            else                                 sec = S_NONE;
            continue;
        }
        if (sec == S_META) {
            char* eq = strchr(line, '=');
            if (!eq) { ++badLines; continue; }
            *eq = 0;
            char* k = line; char* v = eq + 1; Trim(k); Trim(v);
            if (!strcmp(k, "gameVersion"))        CopyStr(g_ver, sizeof(g_ver), v);
            else if (!strcmp(k, "generatedAt"))   CopyStr(g_gen, sizeof(g_gen), v);
            else if (!strcmp(k, "gaSizeOfImage")) ParseHex(v, &g_want.sizeOfImage);
            else if (!strcmp(k, "gaTimeDateStamp")) ParseHex(v, &g_want.timeDateStamp);
            else if (!strcmp(k, "gaChecksum"))    ParseHex(v, &g_want.checksum);
        } else if (sec == S_FIELDS) {
            ParseRow(line, g_fields, 256, &g_fieldN, "fields", 6);
        } else if (sec == S_METHODS) {
            ParseRow(line, g_methods, 256, &g_methodN, "methods", 7);
        }
    }
    fclose(f);

    if (g_fieldN == 0 && g_methodN == 0) {
        g_state = M_PARSE_ERROR;
        diag::DLOGE("D081", "Manifest 无有效条目，判为格式错误");
        return g_state;
    }
    g_state = M_OK;   // 待 Check() 比对标识
    diag::DLOGI("D081", "Manifest 已载入：游戏 %s，字段 %d 方法 %d",
                g_ver[0] ? g_ver : "?", g_fieldN, g_methodN);
    return g_state;
}

State Check(const Identity& id) {
    if (g_state == M_NONE || g_state == M_PARSE_ERROR) return g_state;
    bool sizeOk = (g_want.sizeOfImage == 0) || (g_want.sizeOfImage == id.sizeOfImage);
    bool timeOk = (g_want.timeDateStamp == 0) || (g_want.timeDateStamp == id.timeDateStamp);
    if (!sizeOk || !timeOk) {
        g_state = M_MISMATCH;
        diag::DLOGE("D081", "版本不匹配：Manifest(size=%08X time=%08X) 实际(%08X %08X)，进入只读",
                    g_want.sizeOfImage, g_want.timeDateStamp, id.sizeOfImage, id.timeDateStamp);
        return g_state;
    }
    g_state = M_OK;
    diag::DLOGI("D081", "Manifest 标识匹配：%s", g_ver[0] ? g_ver : "?");
    return g_state;
}

} // namespace manifest

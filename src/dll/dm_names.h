#pragma once
// dm_names.h —— 混淆类名 -> 语义名（借鉴 MDB 的 Deobfuscation 映射）
// 用法：日志里打印 Nic("yuhsYuLIu...") 而不是裸混淆名
#include <string.h>

inline const char* Nic(const char* c) {
    if (!c) return "?";
    static const struct { const char* k; const char* v; } m[] = {
        { "yuhsYuLIuBYIoBqILAQbgopibJWiAmivWmSvhmAe", "Weapon(LevelProps)"   },
        { "bipmVpDyAUsamqfmVzUoQZjdPjrpqyWRdhUdPoy",  "Weapon(cand2)"        },
        { "zCheAFvvkvNCFedczbPOTWLzdotbVezTTOTHtzV",  "Weapon(cand3)"        },
        { "nUzAmfTAsSjguEimeGAUZFuVcyoedUIeWJYKisZd", "AntiCheatHolder(UI)"  },
        { "HAtGtxnRpBXjnXAsTLNjNARuQvPxy",            "CoinService"          },
        { "RuRWrwjmeceRaMOHXLREqLLOaYwLiLNgaYdVGVLR", "VehicleMove(kart)"    },
        { "QWFNaIzlWOpQJStatigxLuJtrPJfUNuNzHymofNF", "BoneSlotConfig"       },
    };
    for (int i = 0; i < (int)(sizeof(m) / sizeof(m[0])); ++i)
        if (strcmp(c, m[i].k) == 0) return m[i].v;
    return c;
}

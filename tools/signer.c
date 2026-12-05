#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "ed25519.h"

static unsigned char* read_all(const char* p, size_t* n) {
    FILE* f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* b = (unsigned char*)malloc(sz);
    if (fread(b, 1, sz, f) != (size_t)sz) { fclose(f); free(b); return NULL; }
    fclose(f); *n = (size_t)sz; return b;
}

static DWORD crc_sections(const unsigned char* d, size_t n) {
    if (n < 0x400) return 0;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)d;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(d + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    DWORD crc = 0xFFFFFFFFu;
    static DWORD tbl[256]; static int init = 0;
    if (!init) { init = 1; for (DWORD k = 0; k < 256; ++k) { DWORD c = k; for (int b = 0; b < 8; ++b) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1); tbl[k] = c; } }
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        char name[9] = {0}; memcpy(name, s[i].Name, 8);
        if (strcmp(name, ".text") && strcmp(name, ".rdata")) continue;
        DWORD off = s[i].PointerToRawData, len = s[i].SizeOfRawData;
        if (!len || off + len > n) continue;
        for (DWORD k = 0; k < len; ++k) crc = tbl[(crc ^ d[off + k]) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

int main(int argc, char** argv) {
    char home[MAX_PATH] = {0}, keyp[MAX_PATH] = {0};
    GetEnvironmentVariableA("USERPROFILE", home, MAX_PATH);
    _snprintf_s(keyp, sizeof(keyp), _TRUNCATE, "%s\\.srdmm\\sign_key.txt", home);
    FILE* kf = fopen(keyp, "rb");
    if (!kf) { printf("[CRC] no key at %s\n", keyp); return 1; }
    char hex[256] = {0};
    if (!fgets(hex, sizeof(hex), kf)) { fclose(kf); printf("[CRC] bad key file\n"); return 1; }
    fclose(kf);
    unsigned char seed[32];
    for (int i = 0; i < 32; ++i) {
        unsigned v = 0;
        if (sscanf_s(hex + i * 2, "%2x", &v) != 1) { printf("[CRC] key hex invalid\n"); return 1; }
        seed[i] = (unsigned char)v;
    }
    unsigned char pk[32], sk[64];
    ed25519_create_keypair(pk, sk, seed);

    int bad = 0;
    int done = 0;
    for (int a = 1; a < argc; ++a) {
        size_t n = 0;
        unsigned char* d = read_all(argv[a], &n);
        if (!d) { printf("[CRC] FAIL read: %s\n", argv[a]); ++bad; continue; }

        size_t base = n;
        if (n >= 72 && !memcmp(d + n - 72, "SRDM", 4)) base = n - 72;
        else if (n >= 8 && !memcmp(d + n - 8, "SRDM", 4)) base = n - 8;

        DWORD crc = crc_sections(d, base);
        if (crc == 0) { printf("[CRC] FAIL invalid PE: %s\n", argv[a]); free(d); ++bad; continue; }

        unsigned char sig[64];
        ed25519_sign(sig, (const unsigned char*)&crc, 4, pk, sk);

        FILE* f = NULL;
        if (fopen_s(&f, argv[a], "wb") != 0 || !f) { printf("[CRC] FAIL open for write: %s\n", argv[a]); free(d); ++bad; continue; }
        size_t w1 = fwrite(d, 1, base, f);
        size_t w2 = fwrite("SRDM", 1, 4, f);
        size_t w3 = fwrite(&crc, 1, 4, f);
        size_t w4 = fwrite(sig, 1, 64, f);
        int closed = fclose(f);
        free(d);
        if (w1 != base || w2 != 4 || w3 != 4 || w4 != 64 || closed != 0) {
            printf("[CRC] FAIL short write: %s\n", argv[a]); ++bad; continue;
        }

        // 写后自验：重新读取并核对 trailer + 签名，确保产物真的可用
        size_t m = 0;
        unsigned char* v = read_all(argv[a], &m);
        int ok = 0;
        if (v && m >= 72 && !memcmp(v + m - 72, "SRDM", 4)) {
            DWORD rcrc = 0; memcpy(&rcrc, v + m - 68, 4);
            if (rcrc == crc && ed25519_verify(v + m - 64, v + m - 68, 4, pk)) ok = 1;
        }
        if (v) free(v);
        if (!ok) { printf("[CRC] FAIL self-verify: %s\n", argv[a]); ++bad; continue; }

        printf("[CRC] %s .text=%08X (signed+verified)\n", argv[a], crc);
        ++done;
    }

    if (bad) { printf("[CRC] %d target(s) failed, %d signed\n", bad, done); return 1; }
    if (!done) { printf("[CRC] nothing to sign\n"); return 1; }
    return 0;
}

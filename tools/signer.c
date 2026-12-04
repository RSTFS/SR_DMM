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
    if (!kf) { printf("[CRC] no key\n"); return 1; }
    char hex[256] = {0};
    if (!fgets(hex, sizeof(hex), kf)) { fclose(kf); return 1; }
    fclose(kf);
    unsigned char seed[32];
    for (int i = 0; i < 32; ++i) { unsigned v; sscanf_s(hex + i * 2, "%2x", &v); seed[i] = (unsigned char)v; }
    unsigned char pk[32], sk[64];
    ed25519_create_keypair(pk, sk, seed);

    for (int a = 1; a < argc; ++a) {
        size_t n = 0; unsigned char* d = read_all(argv[a], &n);
        if (!d) continue;
        size_t base = n;
        if (n >= 72 && !memcmp(d + n - 72, "SRDM", 4)) base = n - 72;
        else if (n >= 8 && !memcmp(d + n - 8, "SRDM", 4)) base = n - 8;
        DWORD crc = crc_sections(d, base);
        unsigned char sig[64];
        ed25519_sign(sig, (const unsigned char*)&crc, 4, pk, sk);
        FILE* f = fopen(argv[a], "wb");
        fwrite(d, 1, base, f);
        fwrite("SRDM", 1, 4, f);
        fwrite(&crc, 1, 4, f);
        fwrite(sig, 1, 64, f);
        fclose(f);
        free(d);
        printf("[CRC] %s .text=%08X (signed)\n", argv[a], crc);
    }
    return 0;
}

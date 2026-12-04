// dm_hwid.cpp - 复合硬件指纹：MachineGuid + SMBIOS UUID + 磁盘序列号 + 卷序列号
#include "dm_hwid.h"
#include <stdio.h>
#include <string.h>
#include <winioctl.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")

namespace hwid {

static bool ReadMachineGuid(char* out, int cap) {
    HKEY k = nullptr;
    LONG r = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography",
                           0, KEY_READ | KEY_WOW64_64KEY, &k);
    if (r != ERROR_SUCCESS)
        r = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", 0, KEY_READ, &k);
    if (r != ERROR_SUCCESS) return false;
    DWORD sz = (DWORD)cap, type = 0;
    bool ok = (RegQueryValueExA(k, "MachineGuid", nullptr, &type, (LPBYTE)out, &sz) == ERROR_SUCCESS);
    RegCloseKey(k);
    return ok && out[0] != 0;
}

static bool ReadSmbiosUuid(char* out, int cap) {
    const DWORD sig = 0x52534D42u;  // MSDN: provider signature "RSMB"
    DWORD size = GetSystemFirmwareTable(sig, 0, nullptr, 0);
    if (size < 16) return false;
    BYTE* buf = (BYTE*)VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE);
    if (!buf) return false;
    bool ok = false;
    if (GetSystemFirmwareTable(sig, 0, buf, size) == size) {
        BYTE* p = buf + 8;
        BYTE* limit = buf + size;
        int guard = 0;
        while (p + 4 <= limit && guard++ < 256) {
            BYTE type = p[0];
            BYTE len = p[1];
            if (len < 4) break;
            if (type == 1 && len >= 0x19 && p + 0x19 <= limit) {
                const BYTE* u = p + 0x08;
                _snprintf_s(out, cap, _TRUNCATE,
                    "%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X",
                    u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7],
                    u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
                ok = out[0] != 0;
                break;
            }
            BYTE* q = p + len;
            while (q + 1 < limit && !(q[0] == 0 && q[1] == 0)) ++q;
            p = q + 2;
        }
    }
    VirtualFree(buf, 0, MEM_RELEASE);
    return ok;
}

static bool ReadDiskSerial(char* out, int cap) {
    HANDLE h = CreateFileA("\\\\.\\PhysicalDrive0", 0,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    BYTE buf[1024];
    memset(buf, 0, sizeof(buf));
    STORAGE_PROPERTY_QUERY q;
    memset(&q, 0, sizeof(q));
    q.PropertyId = StorageDeviceProperty;
    q.QueryType = PropertyStandardQuery;
    DWORD ret = 0;
    bool ok = false;
    if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf, sizeof(buf), &ret, nullptr)) {
        STORAGE_DEVICE_DESCRIPTOR* d = (STORAGE_DEVICE_DESCRIPTOR*)buf;
        if (d->SerialNumberOffset && d->SerialNumberOffset < sizeof(buf)) {
            const char* s = (const char*)(buf + d->SerialNumberOffset);
            _snprintf_s(out, cap, _TRUNCATE, "%s", s);
            ok = out[0] != 0;
        }
    }
    CloseHandle(h);
    return ok;
}

void MachineId(char* out, int cap) {
    if (!out || cap < 4) return;
    char guid[128];
    char uuid[64];
    char disk[128];
    guid[0] = uuid[0] = disk[0] = 0;
    DWORD vol = 0;
    ReadMachineGuid(guid, sizeof(guid));
    ReadSmbiosUuid(uuid, sizeof(uuid));
    ReadDiskSerial(disk, sizeof(disk));
    GetVolumeInformationA("C:\\", nullptr, 0, &vol, nullptr, nullptr, nullptr, 0);

    char raw[512];
    _snprintf_s(raw, sizeof(raw), _TRUNCATE, "%s|%s|%s|%08X", guid, uuid, disk, vol);

        BYTE digest[32];
    memset(digest, 0, sizeof(digest));
    DWORD len = sizeof(digest);
    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    if (CryptAcquireContextA(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        if (CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
            CryptHashData(hash, (BYTE*)raw, (DWORD)strlen(raw), 0);
            CryptGetHashParam(hash, HP_HASHVAL, digest, &len, 0);
            CryptDestroyHash(hash);
        }
        CryptReleaseContext(prov, 0);
    }
    _snprintf_s(out, cap, _TRUNCATE, "%02X%02X%02X%02X%02X%02X%02X%02X",
                digest[0], digest[1], digest[2], digest[3],
                digest[4], digest[5], digest[6], digest[7]);
}

} // namespace hwid

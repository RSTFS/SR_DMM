// fingerprint.cpp - 打印本机设备指纹（与客户端一致）
#include <stdio.h>
#include "../src/core/dm_hwid.h"

int main() {
    char id[32] = { 0 };
    hwid::MachineId(id, sizeof(id));
    printf("%s\n", id);
    printf("\n请把上面的 16 位指纹发给应商\n");
    return 0;
}

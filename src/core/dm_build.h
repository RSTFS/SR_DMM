#pragma once
// 构建标识：日志首行、界面顶栏都带上，维护时一眼看出跑的是哪次编译的产物。
// 只用于显示，不参与共享内存指纹（指纹用 DMM_SHM_VER，语义变更才动它）。

#define DMM_VERSION_STR  "v3.4"
#define DMM_BUILD_TIME   __DATE__ " " __TIME__

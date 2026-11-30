#pragma once
#include <windows.h>

// 位置驱动的移动实现：不再改任何"速度配置字段"。
// 思路：每个主线程心跳读当前位置，与上一帧比较得到位移增量，
// 再按倍率写出更远的位置 -> 实际移动速度提升。
namespace move {

bool  Init(DWORD pcObject);            // 解析 Transform/Vector3 相关方法
bool  Ready();
bool  GetPos(float* xyz);              // 当前位置
bool  SetPos(float x, float y, float z);
// 返回本帧是否推进了位置；factor=100 表示原速
bool  Tick(float factorPercent);
void  Reset();                         // 关闭功能时清空历史位置
}

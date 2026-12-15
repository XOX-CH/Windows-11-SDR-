#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <map>
#include <vector>

// MCCS 能力串中 vcp(...) 段的解析（纯函数，便于单测）。
namespace sdr::ddc
{
    // 解析形如 "vcp(10 12 14(05 08 0B) 16 ...)" 的能力串。
    // 返回码 -> 可选值列表（连续型控制项的列表为空）。
    bool ParseCapabilities(const char* caps, std::map<BYTE, std::vector<DWORD>>& declared);
}

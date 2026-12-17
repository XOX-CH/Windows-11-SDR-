#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <string>
#include <vector>

struct SdrDisplay
{
    std::wstring friendlyName;
    std::wstring devicePath;
    std::wstring gdiName;
    LUID adapterId{};
    UINT32 targetId = 0;
    int displayNumber = 0;
    bool isPrimary = false;
    bool hdr = false;
};

class SdrDisplayService
{
public:
    std::vector<SdrDisplay> GetHdrDisplays() const;
    // 所有活动显示器（不要求 HDR），供 DDC 控制面板使用。
    std::vector<SdrDisplay> GetAllDisplays() const;
    std::vector<std::wstring> GetActiveGdiNames() const;
    bool ReadPercent(const SdrDisplay& display, int& percent, UINT32& whiteLevel) const;
    // readBack：写入后回读实际白点；finalValue：0 = 仅更新系统缓存/持久化值（轻量，无合成卡顿），
    // 1 = 同时强制 DWM 立即重算（实测会造成约 300ms 全局画面停顿，仅在没有实时 Boost 时使用）。
    bool SetPercent(const SdrDisplay& display, int percent, int& appliedPercent, UINT32& appliedWhiteLevel, bool readBack = true, BYTE finalValue = 1) const;

    static int WhiteLevelToPercent(UINT32 whiteLevel);
    static UINT32 PercentToWhiteLevel(int percent);
    static double WhiteLevelToNits(UINT32 whiteLevel);
    static int PercentToNits(int percent);
};

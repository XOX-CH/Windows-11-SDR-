#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

// 护眼模式的色温与 Gamma Ramp 计算（纯函数，不依赖全局状态，便于单测）。
namespace sdr::color
{
    double SrgbToLinear(double value);
    double LinearToSrgb(double value);

    // 黑体色温的 CIE 1931 色度坐标（Kim et al. 拟合，覆盖 1667K-25000K）。
    void PlanckianChromaticity(double kelvin, double& x, double& y);

    // 线性光下的通道增益，以 6500K 为基准（6500K = 1,1,1），最大通道归一化为 1。
    void KelvinLinearGains(double kelvin, double gains[3]);

    // 滑块 0-100 -> 6500K..3400K。用 mired 线性插值，冷暖变化更均匀。
    double KelvinForLevel(double level);

    // 根据基线 Ramp 生成暖色 Ramp；base 为空时使用线性默认 Ramp。
    // dither 控制是否启用 1D 误差扩散，避免渐变里的色带。
    void BuildWarmRamp(const WORD* base, double level, bool dither, WORD ramp[3][256]);
}

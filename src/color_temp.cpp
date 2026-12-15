#include "color_temp.h"

#include <algorithm>
#include <cmath>

namespace sdr::color
{
    double SrgbToLinear(double value)
    {
        return value <= 0.04045 ? value / 12.92
                                : std::pow((value + 0.055) / 1.055, 2.4);
    }

    double LinearToSrgb(double value)
    {
        value = std::clamp(value, 0.0, 1.0);
        return value <= 0.0031308 ? value * 12.92
                                  : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
    }

    void PlanckianChromaticity(double kelvin, double& x, double& y)
    {
        const double t2 = kelvin * kelvin;
        const double t3 = t2 * kelvin;
        if (kelvin <= 4000.0)
        {
            x = -0.2661239e9 / t3 - 0.2343589e6 / t2 + 0.8776956e3 / kelvin + 0.179910;
        }
        else
        {
            x = -3.0258469e9 / t3 + 2.1070379e6 / t2 + 0.2226347e3 / kelvin + 0.240390;
        }

        const double x2 = x * x;
        const double x3 = x2 * x;
        if (kelvin <= 2222.0)
        {
            y = -1.1063814 * x3 - 1.34811020 * x2 + 2.18555832 * x - 0.20219683;
        }
        else if (kelvin <= 4000.0)
        {
            y = -0.9549476 * x3 - 1.37418593 * x2 + 2.09137015 * x - 0.16748867;
        }
        else
        {
            y = 3.0817580 * x3 - 5.87338670 * x2 + 3.75112997 * x - 0.37001483;
        }
    }

    void KelvinLinearGains(double kelvin, double gains[3])
    {
        auto toRgb = [](double x, double y, double rgb[3])
        {
            const double X = x / y;
            const double Z = (1.0 - x - y) / y;
            rgb[0] = 3.2404542 * X - 1.5371385 - 0.4985314 * Z;
            rgb[1] = -0.9692660 * X + 1.8760108 + 0.0415560 * Z;
            rgb[2] = 0.0556434 * X - 0.2040259 + 1.0572252 * Z;
        };

        double targetX = 0.0;
        double targetY = 0.0;
        double baseX = 0.0;
        double baseY = 0.0;
        PlanckianChromaticity(kelvin, targetX, targetY);
        PlanckianChromaticity(6500.0, baseX, baseY);

        double target[3]{};
        double base[3]{};
        toRgb(targetX, targetY, target);
        toRgb(baseX, baseY, base);

        for (int channel = 0; channel < 3; ++channel)
        {
            gains[channel] = base[channel] > 0.0 ? target[channel] / base[channel] : 1.0;
        }
        const double maximum = std::max({gains[0], gains[1], gains[2]});
        if (maximum > 0.0)
        {
            for (int channel = 0; channel < 3; ++channel)
            {
                gains[channel] /= maximum;
            }
        }
    }

    // 更暖的色温（3000K 以下）会被 SetDeviceGammaRamp 的单通道上限拒绝，这是 API 硬限制。
    double KelvinForLevel(double level)
    {
        const double t = std::clamp(level, 0.0, 100.0) / 100.0;
        const double startMired = 1.0e6 / 6500.0;
        const double endMired = 1.0e6 / 3400.0;
        return 1.0e6 / (startMired + (endMired - startMired) * t);
    }

    void BuildWarmRamp(const WORD* base, double level, bool dither, WORD ramp[3][256])
    {
        double gains[3] = {1.0, 1.0, 1.0};
        if (level > 0.0)
        {
            KelvinLinearGains(KelvinForLevel(level), gains);
        }

        for (int channel = 0; channel < 3; ++channel)
        {
            double carry = 0.0;
            WORD previous = 0;
            for (int i = 0; i < 256; ++i)
            {
                const double source = base ? base[channel * 256 + i] / 65535.0 : i / 255.0;
                // 在 sRGB 线性域缩放，再编码回去，色相随亮度保持稳定。
                const double linear = SrgbToLinear(source);
                const double scaled = std::clamp(linear * gains[channel], 0.0, 1.0);
                // 1D 误差扩散：把 16 位量化误差摊给下一个节点，减少长平台段
                // （映射到 8 位输出时就是渐变里的色带）。可在右键菜单里关闭。
                const double ideal = LinearToSrgb(scaled) * 65535.0 + carry;
                const double clamped = std::clamp(ideal, 0.0, 65535.0);
                WORD value = static_cast<WORD>(std::lround(clamped));
                carry = dither ? clamped - value : 0.0;
                if (value < previous)
                {
                    value = previous;
                }
                previous = value;
                ramp[channel][i] = value;
            }
        }
    }
}

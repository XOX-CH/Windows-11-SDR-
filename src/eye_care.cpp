// 护眼模式：色温 Gamma Ramp、夜间模式联动与淡入淡出。
#include "app_internal.h"

namespace sdr::app
{

    bool DisableSystemNightLight()
    {
        std::vector<BYTE> data;
        if (!ReadBinary(kNightLightStateKey, L"Data", data) || data.size() < 20)
        {
            return false;
        }

        std::vector<BYTE> output;
        if (!sdr::night_light::BuildDisabledState(
                data,
                static_cast<uint64_t>(std::time(nullptr)),
                output))
        {
            return false;
        }
        return WriteBinary(kNightLightStateKey, L"Data", output);
    }


    // 护眼模式的色温与 Ramp 计算在 color_temp.h/.cpp；这里只负责接入当前的全局设置。
    void BuildWarmRamp(const WORD* base, double level, WORD ramp[3][256])
    {
        sdr::color::BuildWarmRamp(base, level, g.lutDither, ramp);
    }


    void RestoreGammaRamps()
    {
        for (const GammaBase& base : g.gammaBases)
        {
            if (!base.valid)
            {
                continue;
            }
            HDC dc = CreateDCW(nullptr, base.device.c_str(), nullptr, nullptr);
            if (dc)
            {
                SetDeviceGammaRamp(dc, const_cast<WORD*>(&base.ramp[0][0]));
                DeleteDC(dc);
            }
        }
    }


    void ApplyEyeCareRamp(float levelOverride)
    {
        const double level = levelOverride >= 0.0f
            ? std::clamp(static_cast<double>(levelOverride), 0.0, 100.0)
            : (g.eyeCare
                   ? std::clamp(static_cast<double>(g.eyeCareLevel), 0.0, 100.0)
                   : 0.0);

        std::vector<AppliedRamp> previous;
        {
            std::lock_guard<std::mutex> lock(g.rampMutex);
            previous = g.appliedRamps;
        }

        std::vector<AppliedRamp> snapshot;
        snapshot.reserve(g.gammaBases.size());

        for (const GammaBase& base : g.gammaBases)
        {
            AppliedRamp applied;
            applied.device = base.device;

            if (level <= 0.0)
            {
                if (base.valid)
                {
                    std::memcpy(applied.ramp, base.ramp, sizeof(applied.ramp));
                }
                else
                {
                    for (int channel = 0; channel < 3; ++channel)
                    {
                        for (int i = 0; i < 256; ++i)
                        {
                            applied.ramp[channel][i] = static_cast<WORD>(i * 257);
                        }
                    }
                }
            }
            else
            {
                BuildWarmRamp(base.valid ? &base.ramp[0][0] : nullptr, level, applied.ramp);
            }

            // 档位未变（淡变取整、滑块在同一像素内抖动）时跳过 GDI 写入。
            bool unchanged = false;
            for (const AppliedRamp& old : previous)
            {
                if (old.device == applied.device &&
                    std::memcmp(old.ramp, applied.ramp, sizeof(applied.ramp)) == 0)
                {
                    unchanged = true;
                    break;
                }
            }

            if (!unchanged)
            {
                HDC dc = CreateDCW(nullptr, applied.device.c_str(), nullptr, nullptr);
                if (dc)
                {
                    SetDeviceGammaRamp(dc, &applied.ramp[0][0]);
                    DeleteDC(dc);
                }
            }
            snapshot.push_back(std::move(applied));
        }

        std::lock_guard<std::mutex> lock(g.rampMutex);
        g.appliedRamps = std::move(snapshot);
    }


    void EyeFadeThreadLoop()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);

        for (;;)
        {
            EyeFadeJob job;
            {
                std::unique_lock<std::mutex> lock(g.eyeFadeMutex);
                g.eyeFadeCv.wait(lock, [] { return g.eyeFadeStop || g.eyeFadePending; });
                if (g.eyeFadeStop)
                {
                    return;
                }
                job = g.eyeFadeJob;
                g.eyeFadePending = false;
            }

            LARGE_INTEGER started{};
            QueryPerformanceCounter(&started);
            for (;;)
            {
                if (g.eyeFadeGeneration.load() != job.generation)
                {
                    break;
                }

                LARGE_INTEGER now{};
                QueryPerformanceCounter(&now);
                const double elapsedMs =
                    static_cast<double>(now.QuadPart - started.QuadPart) * 1000.0 /
                    static_cast<double>(frequency.QuadPart);
                const double t = job.durationMs > 0
                                     ? std::min(
                                           1.0,
                                           elapsedMs / static_cast<double>(job.durationMs))
                                     : 1.0;
                const double eased = t * t * (3.0 - 2.0 * t);
                const float level = job.from + (job.to - job.from) * static_cast<float>(eased);

                g.eyeFadeLevel10.store(static_cast<int>(std::lround(level * 10.0f)));
                if (!g.eyeFadeFramePosted.exchange(true))
                {
                    PostMessageW(job.window, kEyeCareFadeFrameMessage, job.generation, 0);
                }

                if (t >= 1.0)
                {
                    PostMessageW(job.window, kEyeCareFadeDoneMessage, job.generation, 0);
                    break;
                }

                // 跟随合成帧，实际帧率等于显示器刷新率。
                DwmFlush();
            }
        }
    }


    void StartEyeCareFadeThread()
    {
        if (g.eyeFadeThread.joinable())
        {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(g.eyeFadeMutex);
            g.eyeFadeStop = false;
            g.eyeFadePending = false;
        }
        g.eyeFadeThread = std::thread(EyeFadeThreadLoop);
    }


    void StopEyeCareFadeThread()
    {
        if (!g.eyeFadeThread.joinable())
        {
            return;
        }
        ++g.eyeFadeGeneration;
        {
            std::lock_guard<std::mutex> lock(g.eyeFadeMutex);
            g.eyeFadeStop = true;
            g.eyeFadePending = false;
        }
        g.eyeFadeCv.notify_all();
        g.eyeFadeThread.join();
    }


    // 启动/开关时缓慢变暖，按显示器刷新率逐帧过渡。
    void StartEyeCareFade(float from, float to, int durationMs)
    {
        g.eyeCareApplyPending = false;
        if (!g.window || durationMs <= 0)
        {
            ApplyEyeCareRamp(to);
            return;
        }

        StartEyeCareFadeThread();

        g.eyeCareFading = true;
        g.eyeCareFadeStart = GetTickCount64();
        g.eyeCareFadeFrom = from;
        g.eyeCareFadeTo = to;
        ApplyEyeCareRamp(from);

        const unsigned generation = ++g.eyeFadeGeneration;
        g.eyeFadeFramePosted.store(false);
        {
            std::lock_guard<std::mutex> lock(g.eyeFadeMutex);
            g.eyeFadeJob = EyeFadeJob{g.window, from, to, durationMs, generation};
            g.eyeFadePending = true;
        }
        g.eyeFadeCv.notify_one();
    }


    void CancelEyeCareFade()
    {
        if (!g.eyeCareFading)
        {
            return;
        }
        g.eyeCareFading = false;
        // 让正在跑的淡变线程在下一次循环时自行退出。
        ++g.eyeFadeGeneration;
    }


    // 当前实际应用的暖色档位（淡入/淡出过程中取插值）。
    float CurrentEyeCareLevel()
    {
        if (!g.eyeCareFading)
        {
            return g.eyeCare ? static_cast<float>(g.eyeCareLevel) : 0.0f;
        }

        const ULONGLONG elapsed = GetTickCount64() - g.eyeCareFadeStart;
        const float t = std::clamp(
            static_cast<float>(elapsed) / static_cast<float>(kEyeCareFadeMs),
            0.0f,
            1.0f);
        const float eased = t * t * (3.0f - 2.0f * t);
        return g.eyeCareFadeFrom + (g.eyeCareFadeTo - g.eyeCareFadeFrom) * eased;
    }


    // 亮度写入后 Windows 可能在短时间内把 Gamma 重置回默认。这里先紧贴检查修复，
    // 再以稀疏间隔做短暂守护。注意每次 GetDeviceGammaRamp 实测约 0.35ms 且走内核
    // GDI，密集轮询会持续抢占合成器导致松手后整屏掉帧，所以窗口和频率都要克制。
    void GuardAppliedRamp()
    {
        if (!g.eyeCare || g.eyeCareLevel <= 0)
        {
            return;
        }

        struct Target
        {
            HDC dc = nullptr;
            WORD ramp[3][256]{};
            // 写入后的实际回读值：显示驱动常把 16 位 LUT 量化到 10/12 位，
            // 直接用目标值与回读比较会永远“不相等”，导致每轮都重复写 LUT。
            WORD expected[3][256]{};
            bool readFailed = false;
        };

        std::vector<Target> targets;
        {
            std::lock_guard<std::mutex> lock(g.rampMutex);
            for (const AppliedRamp& applied : g.appliedRamps)
            {
                HDC dc = CreateDCW(nullptr, applied.device.c_str(), nullptr, nullptr);
                if (!dc)
                {
                    continue;
                }
                Target target;
                target.dc = dc;
                std::memcpy(target.ramp, applied.ramp, sizeof(target.ramp));
                std::memcpy(target.expected, applied.ramp, sizeof(target.expected));
                targets.push_back(target);
            }
        }

        const ULONGLONG started = GetTickCount64();
        const ULONGLONG deadline = started + 100;
        ULONGLONG repairedAt = 0;
        while (GetTickCount64() < deadline)
        {
            if (!g.eyeCare)
            {
                break;
            }

            {
                std::lock_guard<std::mutex> lock(g.writerMutex);
                if (g.writerStop || g.writerHasWork || g.writerGuard)
                {
                    break;
                }
            }

            bool repaired = false;
            for (Target& target : targets)
            {
                WORD current[3][256]{};
                if (!GetDeviceGammaRamp(target.dc, &current[0][0]))
                {
                    // 驱动读不到 LUT 时只尝试补写一次，避免每轮盲目重写。
                    if (!target.readFailed)
                    {
                        target.readFailed = true;
                        SetDeviceGammaRamp(
                            target.dc, const_cast<WORD*>(&target.ramp[0][0]));
                        repaired = true;
                    }
                    continue;
                }
                if (std::memcmp(current, target.expected, sizeof(current)) != 0)
                {
                    SetDeviceGammaRamp(
                        target.dc, const_cast<WORD*>(&target.ramp[0][0]));
                    // 写回后以实际回读值为基线，避免因驱动量化造成反复重写。
                    WORD actual[3][256]{};
                    if (GetDeviceGammaRamp(target.dc, &actual[0][0]))
                    {
                        std::memcpy(target.expected, actual, sizeof(target.expected));
                    }
                    else
                    {
                        std::memcpy(target.expected, target.ramp, sizeof(target.expected));
                    }
                    repaired = true;
                }
            }

            const ULONGLONG now = GetTickCount64();
            if (repaired)
            {
                repairedAt = now;
            }
            else if (repairedAt != 0 && now - repairedAt > 20)
            {
                // 写回后确认 20ms 未被再次重置就退出守护。
                break;
            }

            // 前 8ms 连续确认保证低延迟修复；之后按 4ms 间隔稀疏轮询，总窗口 100ms。
            if (now - started < 8 && (repairedAt == 0 || now - repairedAt < 4))
            {
                SwitchToThread();
            }
            else
            {
                Sleep(4);
            }
        }

        for (const Target& target : targets)
        {
            DeleteDC(target.dc);
        }
    }


    void CaptureGammaDevices()
    {
        g.gammaBases.clear();

        for (const std::wstring& name : g.displayService.GetActiveGdiNames())
        {
            GammaBase base;
            base.device = name;
            HDC dc = CreateDCW(nullptr, name.c_str(), nullptr, nullptr);
            if (dc)
            {
                base.valid = GetDeviceGammaRamp(dc, &base.ramp[0][0]) != FALSE;
                DeleteDC(dc);
            }
            g.gammaBases.push_back(std::move(base));
        }
    }


    void RefreshGammaDevices()
    {
        // 刷新前先把已改过的 Gamma 还原，避免把暖色当成本底叠加。
        RestoreGammaRamps();
        CaptureGammaDevices();
    }


    // 退出时保留暖色 Ramp，下次启动捕获到的“本底”其实已经偏暖。
    // 这里用当前档位的增益反解出原始 Ramp 存回 gammaBases（不写屏幕），
    // 这样屏幕保持上次的暖色，后续调整也不会越叠越暖。
    bool AdoptLeftoverWarmBases()
    {
        if (!g.eyeCare || g.eyeCareLevel <= 0)
        {
            return false;
        }

        double gains[3] = {1.0, 1.0, 1.0};
        sdr::color::KelvinLinearGains(sdr::color::KelvinForLevel(g.eyeCareLevel), gains);

        bool adopted = false;
        for (GammaBase& base : g.gammaBases)
        {
            if (!base.valid || base.ramp[0][255] <= base.ramp[2][255] + 512)
            {
                continue;
            }

            adopted = true;
            for (int channel = 0; channel < 3; ++channel)
            {
                for (int i = 0; i < 256; ++i)
                {
                    // 反向：先线性化当前暖色 Ramp，除以增益，再编码回去。
                    const double warmLinear = sdr::color::SrgbToLinear(base.ramp[channel][i] / 65535.0);
                    const double baseLinear = std::clamp(
                        warmLinear / std::max(0.05, gains[channel]), 0.0, 1.0);
                    const double baseEncoded = sdr::color::LinearToSrgb(baseLinear);
                    base.ramp[channel][i] = static_cast<WORD>(
                        std::clamp<long>(std::lround(baseEncoded * 65535.0), 0, 65535));
                }
            }
        }
        return adopted;
    }


    // 打开护眼时先关掉系统夜间模式，等它撤掉自己的 Gamma 后再采样本底。
    void ActivateEyeCare(bool fadeIn, float fadeFrom)
    {
        if (DisableSystemNightLight())
        {
            sdr::log::Info(L"已关闭系统夜间模式，避免与护眼模式叠加");
            Sleep(90);
            CaptureGammaDevices();
        }

        if (fadeIn && g.eyeCare && g.eyeCareLevel > 0)
        {
            StartEyeCareFade(fadeFrom, static_cast<float>(g.eyeCareLevel), kEyeCareFadeMs);
        }
        else
        {
            ApplyEyeCareRamp();
        }
    }


    void SaveEyeCareSettings()
    {
        WriteDword(L"Software\\SdrBrightnessTray", L"EyeCare", g.eyeCare ? 1u : 0u);
        WriteDword(
            L"Software\\SdrBrightnessTray",
            L"EyeCareLevel",
            static_cast<DWORD>(std::clamp(g.eyeCareLevel, 0, 100)));
    }


    void LoadEyeCareSettings()
    {
        g.eyeCare = ReadDword(L"Software\\SdrBrightnessTray", L"EyeCare", 0) != 0;
        g.eyeCareLevel = std::clamp<int>(
            static_cast<int>(ReadDword(L"Software\\SdrBrightnessTray", L"EyeCareLevel", 50)),
            0,
            100);
        g.eyeCareVisualLevel = static_cast<float>(g.eyeCareLevel);
        g.eyeSwitchVisual = g.eyeCare ? 1.0f : 0.0f;
    }


    // 启动时应用护眼：若上次退出保留了暖色，直接沿用，不再做一次变暖过渡。
    void ApplyEyeCareOnLaunch()
    {
        if (!g.eyeCare)
        {
            ApplyEyeCareRamp();
            return;
        }

        if (AdoptLeftoverWarmBases())
        {
            ApplyEyeCareRamp();
        }
        else
        {
            // 暖色已被显示驱动重置（例如重启后），按设置重新渐入。
            ActivateEyeCare(true);
        }
    }


    void AnimateEyeSwitch()
    {
        const float target = g.eyeCare ? 1.0f : 0.0f;
        g.eyeSwitchAnimFrom = g.eyeSwitchVisual;
        g.eyeSwitchAnimTo = target;

        if (!SystemAnimationsEnabled() ||
            std::abs(g.eyeSwitchVisual - target) < 0.001f)
        {
            g.eyeSwitchVisual = target;
            g.eyeSwitchAnimating = false;
            KickUiAnimations();
            InvalidateUi();
            return;
        }

        g.eyeSwitchAnimStart = NowSeconds();
        g.eyeSwitchAnimating = true;
        KickUiAnimations();
        InvalidateUi();
    }


    void ToggleEyeCare()
    {
        const float from = CurrentEyeCareLevel();
        g.eyeCareApplyPending = false;
        CancelEyeCareFade();
        g.eyeCare = !g.eyeCare;
        g.eyeCareLevelDirty = false;
        SaveEyeCareSettings();
        sdr::log::Info(L"护眼模式：%ls（强度 %d%%）", g.eyeCare ? L"开启" : L"关闭", g.eyeCareLevel);
        if (g.eyeCare)
        {
            ActivateEyeCare(true, from);
        }
        else
        {
            // 关闭时也缓慢淡出，避免整屏色彩突然跳回中性。
            StartEyeCareFade(from, 0.0f, kEyeCareFadeMs);
        }
        UpdateTrayTooltip();
        AnimateEyeSwitch();
        InvalidateUi();
    }


    void SetEyeCareLevel(int percent)
    {
        percent = std::clamp(percent, 0, 100);
        if (percent == g.eyeCareLevel)
        {
            return;
        }

        g.eyeCareLevel = percent;
        g.eyeCareLevelDirty = true;
        CancelEyeCareFade();
        if (g.dragging)
        {
            // 拖动期间只登记目标档位，由 UI 帧线程按显示帧合并写 Ramp，
            // 避免高频鼠标消息在 UI 线程反复重建并同步写 Gamma。
            g.eyeCareApplyPending = true;
            KickUiAnimations();
        }
        else
        {
            g.eyeCareApplyPending = false;
            g.eyeCareVisualLevel = static_cast<float>(percent);
            ApplyEyeCareRamp();
            g.eyeCareLevelDirty = false;
            SaveEyeCareSettings();
            // 拖动期间不逐条刷新托盘提示（同步 Shell IPC），松手时统一更新。
            UpdateTrayTooltip();
        }
        InvalidateUi();
    }


    // 松手/隐藏/退出时落定尚未写入的档位与设置（只做一次 Ramp 写入，无循环等待）。
    void CommitPendingEyeCare()
    {
        if (g.eyeCareApplyPending)
        {
            g.eyeCareApplyPending = false;
            if (g.eyeCare)
            {
                ApplyEyeCareRamp();
            }
        }
        if (g.eyeCareLevelDirty)
        {
            g.eyeCareLevelDirty = false;
            SaveEyeCareSettings();
        }
    }


    void SetWarmthFromMouse(int mouseX)
    {
        if (!g.eyeCare)
        {
            return;
        }

        const Layout layout = BuildLayout();
        const int width = layout.warmTrack.right - layout.warmTrack.left;
        if (width <= 0)
        {
            return;
        }

        const int x = std::clamp(
            mouseX,
            static_cast<int>(layout.warmTrack.left),
            static_cast<int>(layout.warmTrack.right));
        // 圆球按连续浮点进度定位（与亮度滑块一致），整数百分比只用于实际色温与读数。
        g.eyeCareVisualLevel = std::clamp(
            static_cast<float>(x - layout.warmTrack.left) * 100.0f /
                static_cast<float>(width),
            0.0f,
            100.0f);
        const int percent = std::clamp(
            static_cast<int>(std::lround(g.eyeCareVisualLevel)), 0, 100);
        SetEyeCareLevel(percent);
        // 整数档位未变时 SetEyeCareLevel 会提前返回，这里仍需重绘圆球位置。
        InvalidateUi();
    }
}

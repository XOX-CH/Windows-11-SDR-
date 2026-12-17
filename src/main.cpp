#include "app_internal.h"

namespace sdr::app
{

    AppState g;


    MenuState menu;


    MonitorPanelState monitorPanel;


    bool ReadSelectedDisplayKey(std::wstring& key)
    {
        key = ReadString(L"Software\\SdrBrightnessTray", L"LastDisplay");
        return !key.empty();
    }


    void SaveSelectedDisplayKey(const std::wstring& key)
    {
        if (key.empty())
        {
            return;
        }

        HKEY keyHandle = nullptr;
        if (RegCreateKeyExW(
                HKEY_CURRENT_USER,
                L"Software\\SdrBrightnessTray",
                0,
                nullptr,
                0,
                KEY_SET_VALUE,
                nullptr,
                &keyHandle,
                nullptr) != ERROR_SUCCESS)
        {
            return;
        }

        RegSetValueExW(
            keyHandle,
            L"LastDisplay",
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(key.c_str()),
            static_cast<DWORD>((key.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(keyHandle);
    }


    BOOL CALLBACK FindMonitorCallback(HMONITOR monitor, HDC, LPRECT, LPARAM context)
    {
        auto* match = reinterpret_cast<MonitorMatch*>(context);
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info) && _wcsicmp(info.szDevice, match->gdiName->c_str()) == 0)
        {
            match->monitor = monitor;
            return FALSE;
        }
        return TRUE;
    }


    HMONITOR FindDisplayMonitor(const std::wstring& gdiName)
    {
        if (gdiName.empty())
        {
            return nullptr;
        }

        MonitorMatch match{&gdiName, nullptr};
        EnumDisplayMonitors(nullptr, nullptr, FindMonitorCallback, reinterpret_cast<LPARAM>(&match));
        return match.monitor;
    }


    void UpdateCurrentMonitor()
    {
        g.currentMonitor = nullptr;
        if (g.hasHdr && g.currentDisplay >= 0 &&
            static_cast<size_t>(g.currentDisplay) < g.displays.size())
        {
            g.currentMonitor = FindDisplayMonitor(g.displays[g.currentDisplay].gdiName);
        }
    }


    bool ApplyLiveBoost(float visualPercent)
    {
        if (!g.dwmBoost || !g.currentMonitor)
        {
            return false;
        }

        const double boost = 1.0 + std::clamp(visualPercent, 0.0f, 100.0f) * 0.05;
        if (FAILED(g.dwmBoost(g.currentMonitor, boost)))
        {
            g.dwmBoost = nullptr;
            return false;
        }
        return true;
    }


    // 实时画面已由 DwmpSDRToHdrBoost 呈现时，落盘只需 finalValue=0（仅更新系统值，无卡顿）；
    // 没有可用 Boost 的机器才需要 finalValue=1 让系统真正应用亮度。
    BYTE InteractiveCommitFinalValue()
    {
        return (g.dwmBoost && g.currentMonitor) ? 0 : 1;
    }


    void InitializeLiveBoost()
    {
        HMODULE dwmapi = GetModuleHandleW(L"dwmapi.dll");
        if (!dwmapi)
        {
            dwmapi = LoadLibraryW(L"dwmapi.dll");
        }
        if (dwmapi)
        {
            g.dwmBoost = reinterpret_cast<DwmBoostFn>(
                GetProcAddress(dwmapi, MAKEINTRESOURCEA(171)));
        }
    }


    void RefreshDisplays()
    {
        // 打开面板刷新显示器列表时，若亮度渐变仍在进行，保留动画进度和目标值，
        // 避免把系统里正在过渡的中间白点误当成最终档位。
        const bool keepFade = g.brightnessFadeActive;
        const int fadeTarget = g.brightnessFadeTargetPercent;
        const UINT32 fadeWhiteLevel = g.whiteLevel;

        std::wstring preferred = ReadString(L"Software\\SdrBrightnessTray", L"LastDisplay");
        if (preferred.empty() && g.currentDisplay >= 0 &&
            static_cast<size_t>(g.currentDisplay) < g.displays.size())
        {
            preferred = g.displays[g.currentDisplay].devicePath;
        }

        g.displays = g.displayService.GetHdrDisplays();
        g.hasHdr = !g.displays.empty();
        g.settingError = false;

        if (!g.hasHdr)
        {
            g.currentDisplay = -1;
            g.percent = 0;
            g.whiteLevel = 1000;
            g.sliderVisualPercent = 0.0f;
            g.brightnessVisualPercent = 0.0f;
            g.currentMonitor = nullptr;
            g.brightnessFadeActive = false;
            g.brightnessFadeFromDrag = false;
            UpdateTrayTooltip();
            return;
        }

        int selected = -1;
        if (!preferred.empty())
        {
            for (size_t i = 0; i < g.displays.size(); ++i)
            {
                if (_wcsicmp(g.displays[i].devicePath.c_str(), preferred.c_str()) == 0)
                {
                    selected = static_cast<int>(i);
                    break;
                }
            }
        }

        if (selected < 0)
        {
            for (size_t i = 0; i < g.displays.size(); ++i)
            {
                if (g.displays[i].isPrimary)
                {
                    selected = static_cast<int>(i);
                    break;
                }
            }
        }
        if (selected < 0)
        {
            selected = 0;
        }

        g.currentDisplay = selected;
        UINT32 whiteLevel = 1000;
        int percent = 0;
        if (g.displayService.ReadPercent(g.displays[selected], percent, whiteLevel))
        {
            g.percent = percent;
            g.whiteLevel = whiteLevel;
        }
        else
        {
            g.percent = 0;
            g.whiteLevel = 1000;
            g.settingError = true;
        }
        if (keepFade)
        {
            g.brightnessFadeActive = true;
            g.brightnessFadeTargetPercent = std::clamp(fadeTarget, 0, 100);
            g.percent = g.brightnessFadeTargetPercent;
            g.whiteLevel = fadeWhiteLevel;
        }
        else
        {
            g.sliderVisualPercent = static_cast<float>(g.percent);
            g.brightnessVisualPercent = static_cast<float>(g.percent);
        }
        UpdateCurrentMonitor();
        ApplyLiveBoost(g.brightnessVisualPercent);

        SaveSelectedDisplayKey(g.displays[selected].devicePath);
        UpdateTrayTooltip();
    }


    void QueueBrightnessWrite(int percent, BYTE finalValue)
    {
        percent = std::clamp(percent, 0, 100);
        QueueBrightnessLevelWrite(
            percent,
            SdrDisplayService::PercentToWhiteLevel(percent),
            finalValue);
    }


    // 按任意白点值入队（亮度渐变时逐帧写入中间白点，HDR 内容也能同步平滑变化）。
    void QueueBrightnessLevelWrite(int percent, UINT32 whiteLevel, BYTE finalValue)
    {
        if (!g.hasHdr || g.currentDisplay < 0 ||
            static_cast<size_t>(g.currentDisplay) >= g.displays.size())
        {
            return;
        }

        const SdrDisplay display = g.displays[g.currentDisplay];
        {
            std::lock_guard<std::mutex> lock(g.writerMutex);
            g.writerDisplay = display;
            g.writerPercent = std::clamp(percent, 0, 100);
            g.writerLastQueuedPercent = g.writerPercent;
            g.writerWhiteLevel = std::clamp<UINT32>(whiteLevel, 1000, 6000);
            g.writerFinalValue = finalValue;
            g.writerHasWork = true;
        }
        g.writerCv.notify_one();
    }


    // 亮度渐变：按显示器刷新率（DwmFlush 驱动的 UI 帧线程）对浮点视觉进度做指数收敛，
    // 位置连续、单调且无过冲；同时以 1 单位精度更新系统白点（约 0.08 nit），
    // 全程不写 Gamma/LUT，避免色带与闪烁。
    constexpr double kBrightnessFadeTauSeconds = 0.070;
    constexpr float kBrightnessFadeSettleEpsilon = 0.02f;
    constexpr double kBrightnessFadeMaxFrameSeconds = 0.05;


    void CompleteBrightnessFade()
    {
        if (!g.brightnessFadeActive)
        {
            return;
        }
        g.brightnessFadeActive = false;
        const bool fromDrag = g.brightnessFadeFromDrag;
        g.brightnessFadeFromDrag = false;
        const int target = std::clamp(g.brightnessFadeTargetPercent, 0, 100);
        g.brightnessVisualPercent = static_cast<float>(target);
        // 拖拽结束后的落定保持圆球停在鼠标位置，不让圆球回跳再滑到整数档位。
        if (!fromDrag)
        {
            g.sliderVisualPercent = static_cast<float>(target);
        }
        g.percent = target;
        g.whiteLevel = SdrDisplayService::PercentToWhiteLevel(target);
        const bool liveBoosted = ApplyLiveBoost(g.brightnessVisualPercent);
        QueueBrightnessWrite(target, liveBoosted ? 0 : 1);
        UpdateTrayTooltip();
        InvalidateUi();
    }


    void CancelBrightnessFade()
    {
        if (g.brightnessFadeActive)
        {
            CompleteBrightnessFade();
        }
    }


    void SetBrightnessFade(bool enabled)
    {
        if (g.brightnessFade == enabled)
        {
            return;
        }
        g.brightnessFade = enabled;
        WriteDword(
            L"Software\\SdrBrightnessTray",
            L"BrightnessFade",
            enabled ? 1u : 0u);
        if (!enabled)
        {
            // 关闭开关时立即落定当前动画到目标值。
            CancelBrightnessFade();
        }
    }


    void StepBrightnessFade(double now)
    {
        if (!g.brightnessFadeActive)
        {
            return;
        }
        double dt = now - g.brightnessFadeLastTime;
        g.brightnessFadeLastTime = now;
        if (!(dt > 0.0))
        {
            dt = 0.0;
        }
        // 长时间卡顿后不跨大步，宁可变慢也不让亮度出现可见跳变。
        dt = std::min(dt, kBrightnessFadeMaxFrameSeconds);

        const float target = static_cast<float>(
            std::clamp(g.brightnessFadeTargetPercent, 0, 100));
        const float current = std::clamp(g.brightnessVisualPercent, 0.0f, 100.0f);
        const float remaining = target - current;
        if (std::fabs(remaining) <= kBrightnessFadeSettleEpsilon)
        {
            CompleteBrightnessFade();
            return;
        }

        const double factor = std::exp(-dt / kBrightnessFadeTauSeconds);
        const float next = static_cast<float>(target - remaining * factor);
        if (std::fabs(target - next) <= kBrightnessFadeSettleEpsilon)
        {
            CompleteBrightnessFade();
            return;
        }

        g.brightnessVisualPercent = std::clamp(next, 0.0f, 100.0f);
        // 非拖拽触发时圆球跟着亮度一起平滑滑动；拖拽时圆球始终跟手。
        if (!g.brightnessFadeFromDrag)
        {
            g.sliderVisualPercent = g.brightnessVisualPercent;
        }
        if (!ApplyLiveBoost(g.brightnessVisualPercent))
        {
            // 运行时 Boost 失效：退回一次性系统写入，保证亮度最终正确。
            g.brightnessFadeActive = false;
            const bool fromDrag = g.brightnessFadeFromDrag;
            g.brightnessFadeFromDrag = false;
            const int targetPercent = std::clamp(g.brightnessFadeTargetPercent, 0, 100);
            g.brightnessVisualPercent = static_cast<float>(targetPercent);
            if (!fromDrag)
            {
                g.sliderVisualPercent = static_cast<float>(targetPercent);
            }
            g.percent = targetPercent;
            g.whiteLevel = SdrDisplayService::PercentToWhiteLevel(targetPercent);
            QueueBrightnessWrite(targetPercent, 1);
            UpdateTrayTooltip();
            InvalidateUi();
            return;
        }

        const UINT32 whiteLevel = static_cast<UINT32>(std::clamp<long>(
            std::lround(1000.0 + static_cast<double>(g.brightnessVisualPercent) * 50.0),
            1000,
            6000));
        g.whiteLevel = whiteLevel;
        QueueBrightnessLevelWrite(
            std::clamp<int>(
                static_cast<int>(std::lround(g.brightnessVisualPercent)), 0, 100),
            whiteLevel,
            0);
        InvalidateUi();
    }


    void SetInteractivePercent(int percent, bool updateTooltip)
    {
        if (!g.hasHdr)
        {
            return;
        }

        percent = std::clamp(percent, 0, 100);
        if (percent == g.percent)
        {
            if (!g.brightnessFadeActive)
            {
                if (updateTooltip)
                {
                    UpdateTrayTooltip();
                }
                InvalidateUi();
            }
            return;
        }

        if (g.brightnessFade && g.dwmBoost && g.currentMonitor)
        {
            if (!g.brightnessFadeActive)
            {
                g.brightnessFadeActive = true;
                g.brightnessFadeFromDrag = false;
                g.brightnessFadeLastTime = NowSeconds();
                // 由滚轮/快捷键触发时，圆球与画面亮度一起从当前实际亮度平滑滑动。
                g.sliderVisualPercent = g.brightnessVisualPercent;
            }
            g.brightnessFadeTargetPercent = percent;
            g.percent = percent;
            g.settingError = false;
            KickUiAnimations();
            InvalidateUi();
            return;
        }

        // 开关关闭或环境没有实时 Boost：保持原有即时切换。
        g.brightnessFadeActive = false;
        g.brightnessFadeFromDrag = false;
        g.sliderVisualPercent = static_cast<float>(percent);
        g.brightnessVisualPercent = static_cast<float>(percent);
        g.whiteLevel = SdrDisplayService::PercentToWhiteLevel(percent);
        const bool liveBoosted = ApplyLiveBoost(g.brightnessVisualPercent);
        g.percent = percent;
        g.settingError = false;
        QueueBrightnessWrite(percent, liveBoosted ? 0 : 1);

        if (updateTooltip)
        {
            UpdateTrayTooltip();
        }
        InvalidateUi();
    }


    void BrightnessWriterLoop()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        int lastFailedPercent = -1;
        for (;;)
        {
            SdrDisplay display;
            int percent = 0;
            UINT32 whiteLevel = 1000;
            BYTE finalValue = 1;
            bool guardOnly = false;
            {
                std::unique_lock<std::mutex> lock(g.writerMutex);
                g.writerCv.wait(lock, []
                {
                    return g.writerStop || g.writerHasWork || g.writerGuard;
                });

                if (g.writerStop && !g.writerHasWork && !g.writerGuard)
                {
                    return;
                }

                if (g.writerHasWork)
                {
                    display = g.writerDisplay;
                    percent = g.writerPercent;
                    whiteLevel = g.writerWhiteLevel;
                    finalValue = g.writerFinalValue;
                    g.writerHasWork = false;
                }
                else
                {
                    g.writerGuard = false;
                    guardOnly = true;
                }
            }

            if (guardOnly)
            {
                GuardAppliedRamp();
                continue;
            }

            UINT32 appliedWhiteLevel = whiteLevel;
            const bool applied = g.displayService.SetWhiteLevel(
                display,
                whiteLevel,
                appliedWhiteLevel,
                finalValue);

            if (g.window && !applied)
            {
                PostMessageW(
                    g.window,
                    kWriteResultMessage,
                    0,
                    static_cast<LPARAM>(percent));
            }
            if (!applied)
            {
                if (percent != lastFailedPercent)
                {
                    sdr::log::Warn(
                        L"亮度写入失败：显示器=%ls 目标=%d%%",
                        display.friendlyName.c_str(),
                        percent);
                    lastFailedPercent = percent;
                }
            }
            else
            {
                lastFailedPercent = -1;
            }

            // 写 SDR 白点（finalValue=1 完整应用路径）可能顺带把显示器 Gamma 重置成
            // 系统默认，护眼暖色因此丢失；finalValue=0 仅更新系统值，不触碰合成管线。
            if (applied && g.eyeCare && finalValue != 0)
            {
                GuardAppliedRamp();
            }
        }
    }


    void StartBrightnessWriter()
    {
        if (g.writerThread.joinable())
        {
            return;
        }

        {
            std::lock_guard<std::mutex> lock(g.writerMutex);
            g.writerStop = false;
        }
        g.writerThread = std::thread(BrightnessWriterLoop);
    }


    void StopBrightnessWriter()
    {
        if (!g.writerThread.joinable())
        {
            return;
        }

        {
            std::lock_guard<std::mutex> lock(g.writerMutex);
            g.writerStop = true;
        }
        g.writerCv.notify_all();
        g.writerThread.join();
    }


    void SyncAllDisplays()
    {
        if (!g.hasHdr)
        {
            return;
        }
        // 同步前先落定正在进行的渐变，避免把动画中途的中间值同步给其它显示器。
        CancelBrightnessFade();

        bool failed = false;
        for (size_t i = 0; i < g.displays.size(); ++i)
        {
            const SdrDisplay& display = g.displays[i];
            int appliedPercent = g.percent;
            UINT32 appliedLevel = g.whiteLevel;

            // 每块屏先套用轻量实时 Boost 呈现画面，再以 finalValue=0 持久化，
            // 避免 finalValue=1 触发的全局 ~300ms 合成停顿。
            HMONITOR monitor = (static_cast<int>(i) == g.currentDisplay)
                ? g.currentMonitor
                : FindDisplayMonitor(display.gdiName);
            bool boosted = false;
            if (g.dwmBoost && monitor)
            {
                const double boost = 1.0 + std::clamp(g.percent, 0, 100) * 0.05;
                boosted = SUCCEEDED(g.dwmBoost(monitor, boost));
            }
            if (!g.displayService.SetPercent(
                    display,
                    g.percent,
                    appliedPercent,
                    appliedLevel,
                    false,
                    boosted ? 0 : 1))
            {
                failed = true;
            }
        }

        g.settingError = failed;
        if (failed)
        {
            ShowSettingToast();
        }
        UpdateTrayTooltip();
        InvalidateUi();
        if (g.eyeCare)
        {
            {
                std::lock_guard<std::mutex> lock(g.writerMutex);
                g.writerGuard = true;
            }
            g.writerCv.notify_one();
        }
    }


    void SelectDisplay(int index)
    {
        if (index < 0 || static_cast<size_t>(index) >= g.displays.size())
        {
            return;
        }

        g.brightnessFadeActive = false;
        g.brightnessFadeFromDrag = false;
        g.currentDisplay = index;
        UINT32 whiteLevel = 1000;
        int percent = 0;
        if (g.displayService.ReadPercent(g.displays[index], percent, whiteLevel))
        {
            g.percent = percent;
            g.whiteLevel = whiteLevel;
            g.settingError = false;
        }
        else
        {
            g.percent = 0;
            g.whiteLevel = 1000;
            g.settingError = true;
        }
        g.sliderVisualPercent = static_cast<float>(g.percent);
        g.brightnessVisualPercent = static_cast<float>(g.percent);
        UpdateCurrentMonitor();
        ApplyLiveBoost(g.brightnessVisualPercent);

        SaveSelectedDisplayKey(g.displays[index].devicePath);
        UpdateTrayTooltip();
        InvalidateUi();
    }


    void OpenDisplaySettings()
    {
        HideWindowForSettings();
        ShellExecuteW(nullptr, L"open", L"ms-settings:display", nullptr, nullptr, SW_SHOWNORMAL);
    }


    bool IsBackgroundLaunch()
    {
        int argumentCount = 0;
        LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
        if (!arguments)
        {
            return false;
        }

        bool background = false;
        for (int i = 1; i < argumentCount; ++i)
        {
            if (_wcsicmp(arguments[i], L"--background") == 0)
            {
                background = true;
                break;
            }
        }
        LocalFree(arguments);
        return background;
    }


    bool ActivateExistingInstance()
    {
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            HWND existing = FindWindowW(kWindowClass, nullptr);
            if (existing)
            {
                PostMessageW(existing, kShowMessage, 0, 0);
                return true;
            }
            Sleep(50);
        }
        return false;
    }


    bool RegisterWindowClass()
    {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = WindowProc;
        windowClass.hInstance = g.instance;
        windowClass.hIcon = LoadIconW(g.instance, MAKEINTRESOURCEW(IDI_APP));
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.hbrBackground = nullptr;
        windowClass.lpszClassName = kWindowClass;
        windowClass.hIconSm = windowClass.hIcon;
        return RegisterClassExW(&windowClass) != 0;
    }
}

using namespace sdr::app;


int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    g.instance = instance;
    sdr::log::Info(L"启动 SdrTray（pid=%lu）", GetCurrentProcessId());
    Gdiplus::GdiplusStartupInput gdiplusInput;
    ULONG_PTR gdiplusToken = 0;
    g.gdiplusReady =
        Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusInput, nullptr) == Gdiplus::Ok;
    g.panelTone = std::clamp<int>(
        static_cast<int>(ReadDword(
            L"Software\\SdrBrightnessTray",
            L"PanelTone",
            0)),
        0,
        2);
    LoadTheme();
    InitializeDirectWrite();
    g.transparency = std::clamp<int>(
        static_cast<int>(ReadDword(
            L"Software\\SdrBrightnessTray",
            L"Transparency",
            kDefaultTransparency)),
        0,
        100);
    g.transparencyVisual = static_cast<float>(g.transparency);
    g.lutDither = ReadDword(
        L"Software\\SdrBrightnessTray",
        L"LutDither",
        1) != 0;
    g.brightnessFade = ReadDword(
        L"Software\\SdrBrightnessTray",
        L"BrightnessFade",
        1) != 0;

    HANDLE singleInstance = CreateMutexW(nullptr, FALSE, kMutexName);
    if (singleInstance && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        // 自启可能同时命中计划任务和 Run 键：后来的后台实例直接退出，不弹面板。
        sdr::log::Info(L"已有实例在运行，本次启动退出（pid=%lu）", GetCurrentProcessId());
        if (!IsBackgroundLaunch())
        {
            ActivateExistingInstance();
        }
        CloseHandle(singleInstance);
        return 0;
    }

    // 首次运行：默认写入开机启动项，并把托盘图标固定到任务栏。
    if (!SettingsKeyExists())
    {
        SetStartupEnabled(true);
        WriteDword(L"Software\\SdrBrightnessTray", L"Initialized", 1);
        g.promoteTrayOnStart = true;
    }
    else if (LegacyStartupEntryExists() && !StartupTaskExists())
    {
        // 旧版本用 Run 键自启，迁移到登录计划任务以获得更早的启动时机。
        if (CreateStartupTask())
        {
            DeleteStartupRunEntry();
        }
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    g.taskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarCreated");

    if (!RegisterWindowClass())
    {
        sdr::log::Error(L"注册窗口类失败（GetLastError=%lu）", GetLastError());
        if (singleInstance)
        {
            CloseHandle(singleInstance);
        }
        return 1;
    }

    g.window = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        kWindowClass,
        kWindowTitle,
        WS_POPUP | WS_THICKFRAME,
        0,
        0,
        Px(kWindowWidthDip),
        Px(kWindowHeightDip),
        nullptr,
        nullptr,
        instance,
        nullptr);

    if (!g.window)
    {
        sdr::log::Error(L"创建主窗口失败（GetLastError=%lu）", GetLastError());
        if (singleInstance)
        {
            CloseHandle(singleInstance);
        }
        return 1;
    }

    {
        const UINT windowDpi = GetDpiForWindow(g.window);
        if (windowDpi >= 96)
        {
            g.dpi = static_cast<int>(windowDpi);
        }
    }

    ApplyWindowAttributes();
    g.ddcService.Start(g.window, kMonitorDdcResultMessage);
    // 启动后立即写回上次保存的显示器设置，不再等待定时器。
    g.ddcService.ApplySavedProfiles();
    InitializeLiveBoost();
    StartUiFrameThread();
    StartBrightnessWriter();
    RefreshDisplays();
    LoadEyeCareSettings();
    sdr::log::Info(
        L"初始化完成：显示器 %llu 个，护眼=%ls（强度 %d%%）",
        static_cast<unsigned long long>(g.displays.size()),
        g.eyeCare ? L"开" : L"关",
        g.eyeCareLevel);
    // 直接捕获当前 Ramp（可能已是上次退出保留的暖色），再按需校正本底并沿用。
    CaptureGammaDevices();
    ApplyEyeCareOnLaunch();
    if (g.eyeCare)
    {
        // 开机自启时可能早于显示驱动就绪，几秒后补写一次暖色 Ramp。
        SetTimer(g.window, kEyeCareRefreshTimerId, 4000, nullptr);
    }
    UpdateTrayTooltip();
    AddTrayIcon();
    RegisterHotkeys();

    if (!IsBackgroundLaunch())
    {
        ShowFlyout();
    }
    else
    {
        SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    }

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    UnregisterHotkeys();
    StopAnimThread();
    StopEyeCareFadeThread();
    StopBrightnessWriter();
    StopUiFrameThread();
    g.ddcService.Stop();
    RemoveTrayIcon();
    DestroyFonts();
    DestroyBackBuffer();
    DestroyBackdrop();

    if (singleInstance)
    {
        CloseHandle(singleInstance);
    }

    ShutdownDirectWrite();

    if (gdiplusToken)
    {
        Gdiplus::GdiplusShutdown(gdiplusToken);
    }

    sdr::log::Info(L"退出 SdrTray");
    return static_cast<int>(message.wParam);
}

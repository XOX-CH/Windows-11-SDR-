// 主面板：布局、绘制、动画、托盘图标、热键与主窗口过程。
#include "app_internal.h"

namespace sdr::app
{

    std::wstring DisplayLabel(const SdrDisplay& display)
    {
        return display.friendlyName + L"  ·  显示器 " + std::to_wstring(display.displayNumber);
    }


    Layout BuildLayout()
    {
        Layout layout{};
        const int width = g.renderWidth > 0 ? g.renderWidth : Px(kWindowWidthDip);
        const int pad = Px(16);
        layout.padX = pad;

        // 栅格：外框 16，图标列 16..40（24 宽），正文列 48，右边界 304。
        // 显示器 10..38、护眼开关 46..74、暖色 82..106、亮度 114..142、说明 150..166。
        const int textX = pad + Px(32);
        layout.textX = textX;

        layout.displayRow = {pad, Px(10), width - pad, Px(38)};
        layout.eyeRow = {pad, Px(46), width - pad, Px(74)};
        // 「护眼模式」四字约 56 DIP，开关紧跟文字右侧，留 10 DIP 间距
        layout.eyeSwitch = {textX + Px(66), Px(52), textX + Px(98), Px(68)};

        layout.warmRow = {pad, Px(82), width - pad, Px(106)};
        // 数值列与亮度滑条同宽同右边界，保证两条滑轨等长
        layout.warmPercent = {width - pad - Px(72), Px(82), width - pad, Px(106)};
        layout.warmTrack = {textX, Px(91), layout.warmPercent.left - Px(12), Px(95)};
        layout.warmHit = {textX - Px(10), Px(82), layout.warmPercent.left, Px(106)};

        // 亮度行加高到 36 DIP，容纳 26 DIP 的主数值与 % 单位
        layout.sliderRow = {pad, Px(112), width - pad, Px(148)};
        layout.percent = {width - pad - Px(72), Px(112), width - pad, Px(148)};
        const int trackRight = layout.percent.left - Px(12);
        const int trackCenter = Px(130);
        layout.track = {textX, trackCenter - Px(2), trackRight, trackCenter + Px(2)};
        layout.sliderHit = {textX - Px(10), Px(112), trackRight + Px(10), Px(148)};

        layout.caption = {textX, Px(158), width - pad, Px(174)};

        // 「同步全部」放在说明行右端，和其他内容同一行
        layout.sync = {width - pad - Px(56), Px(154), width - pad, Px(174)};
        layout.emptyCircle = {width / 2 - Px(16), Px(38), width / 2 + Px(16), Px(70)};
        layout.emptyButton = {
            (width - Px(108)) / 2,
            Px(122),
            (width + Px(108)) / 2,
            Px(146)};
        return layout;
    }


    Part HitTest(POINT point)
    {
        // 缩放动画期间窗口小于渲染面，先把客户区坐标映射回渲染坐标。
        RECT client{};
        GetClientRect(g.window, &client);
        if (client.right > 0 && client.bottom > 0 &&
            g.renderWidth > 0 && g.renderHeight > 0 &&
            (client.right != g.renderWidth || client.bottom != g.renderHeight))
        {
            point.x = MulDiv(point.x, g.renderWidth, client.right);
            point.y = MulDiv(point.y, g.renderHeight, client.bottom);
        }

        const Layout layout = BuildLayout();
        if (g.hasHdr)
        {
            if (g.displays.size() > 1 && PtInRect(&layout.displayRow, point))
            {
                return PartDisplay;
            }
            if (PtInRect(&layout.sliderHit, point))
            {
                return PartSlider;
            }
            RECT eyeHit = layout.eyeSwitch;
            InflateRect(&eyeHit, Px(4), Px(4));
            if (PtInRect(&eyeHit, point))
            {
                return PartEye;
            }
            if (g.eyeCare && PtInRect(&layout.warmHit, point))
            {
                return PartWarmth;
            }
            if (g.displays.size() > 1 && PtInRect(&layout.sync, point))
            {
                return PartSync;
            }
        }
        else if (PtInRect(&layout.emptyButton, point))
        {
            return PartEmptySettings;
        }

        return PartNone;
    }


    void DrawFocusOutline(HDC dc, const RECT& rect, int part, int radius)
    {
        if (!g.keyboardFocusVisible || g.focusPart != part || GetFocus() != g.window)
        {
            return;
        }

        RECT focus = rect;
        InflateRect(&focus, -Px(2), -Px(2));
        RoundStroke(dc, focus, radius, g.accent);
    }


    COLORREF UiColor(COLORREF color, bool maskMode)
    {
        return maskMode ? RGB(255, 255, 255) : color;
    }


    float PartTarget(int part)
    {
        if (part == PartNone)
        {
            return 0.0f;
        }
        if (g.hoverPart == part)
        {
            return 1.0f;
        }
        if (g.dragging && g.dragPart == part)
        {
            return 1.0f;
        }
        if (g.keyboardFocusVisible && g.focusPart == part && GetFocus() == g.window)
        {
            return 0.85f;
        }
        return 0.0f;
    }


    double NowSeconds()
    {
        static const double ticksToSeconds = []()
        {
            LARGE_INTEGER frequency{};
            QueryPerformanceFrequency(&frequency);
            return frequency.QuadPart > 0 ? 1.0 / static_cast<double>(frequency.QuadPart) : 0.0;
        }();
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        return static_cast<double>(counter.QuadPart) * ticksToSeconds;
    }


    bool HasActiveUiAnimations()
    {
        if (menu.draggingSlider)
        {
            return true;
        }
        for (int part = 1; part <= PartWarmth; ++part)
        {
            if (std::fabs(g.partVisual[part] - PartTarget(part)) > 0.0008f)
            {
                return true;
            }
        }
        if (g.toastVisible || g.toastVisual > 0.001f)
        {
            return true;
        }
        if (g.transparencyRepaintPending)
        {
            return true;
        }
        if (g.eyeCareApplyPending)
        {
            return true;
        }
        if (g.brightnessFadeActive)
        {
            return true;
        }
        if (g.eyeSwitchAnimating)
        {
            return true;
        }
        if (menu.sliding)
        {
            return true;
        }
        if (monitorPanel.window && monitorPanel.shown &&
            (monitorPanel.sliding || monitorPanel.reading))
        {
            return true;
        }
        return false;
    }


    void KickUiAnimations()
    {
        if (!g.window)
        {
            return;
        }
        const bool active = HasActiveUiAnimations();
        const bool wasActive = g.uiFrameActive.exchange(active);
        if (active && !wasActive)
        {
            g.uiFrameLastTime = 0.0;
        }
        if (active && g.uiFrameWake)
        {
            SetEvent(g.uiFrameWake);
        }
    }


    void UpdatePartAnimations()
    {
        KickUiAnimations();
    }


    void StepUiAnimations()
    {
        const double now = NowSeconds();
        double dt = g.uiFrameLastTime > 0.0 ? now - g.uiFrameLastTime : 0.016;
        dt = std::clamp(dt, 0.001, 0.04);
        g.uiFrameLastTime = now;

        bool mainDirty = false;

        // 透明度变化：同一帧内强制重绘所有可见表面，保证主面板 / 菜单 / DDC 面板同步且无排队延迟。
        if (g.transparencyRepaintPending)
        {
            g.transparencyRepaintPending = false;
            if (g.window && IsWindowVisible(g.window))
            {
                g.transparencyOnlyDirty = true;
                InvalidateRect(g.window, nullptr, FALSE);
                UpdateWindow(g.window);
            }
            if (menu.window && IsWindowVisible(menu.window))
            {
                menu.transparencyOnlyDirty = true;
                InvalidateRect(menu.window, nullptr, FALSE);
                UpdateWindow(menu.window);
            }
            if (monitorPanel.window && IsWindowVisible(monitorPanel.window))
            {
                monitorPanel.transparencyOnlyDirty = true;
                InvalidateRect(monitorPanel.window, nullptr, FALSE);
                UpdateWindow(monitorPanel.window);
            }
        }

        // 悬停/按压过渡：线性 120ms，与刷新率无关（160Hz 下约 19 帧）。
        const float hoverStep = static_cast<float>(dt / 0.12);
        for (int part = 1; part <= PartWarmth; ++part)
        {
            const float target = PartTarget(part);
            float& value = g.partVisual[part];
            const float difference = target - value;
            if (std::fabs(difference) > 0.0005f)
            {
                if (std::fabs(difference) <= hoverStep)
                {
                    value = target;
                }
                else
                {
                    value += difference > 0.0f ? hoverStep : -hoverStep;
                }
                mainDirty = true;
            }
            else
            {
                value = target;
            }
        }

        // 护眼开关：160ms ease-out cubic。
        if (g.eyeSwitchAnimating)
        {
            const double elapsedMs = (now - g.eyeSwitchAnimStart) * 1000.0;
            const double t = std::min(1.0, elapsedMs / kSwitchAnimMs);
            const double eased = 1.0 - std::pow(1.0 - t, 3.0);
            g.eyeSwitchVisual = static_cast<float>(
                g.eyeSwitchAnimFrom + (g.eyeSwitchAnimTo - g.eyeSwitchAnimFrom) * eased);
            if (t >= 1.0)
            {
                g.eyeSwitchVisual = g.eyeSwitchAnimTo;
                g.eyeSwitchAnimating = false;
            }
            mainDirty = true;
        }

        // Toast：160ms 上滑淡入 / 2.6s 停留 / 180ms 淡出。
        if (g.toastVisible)
        {
            const double elapsed = now - g.toastShownAt;
            const double appear = std::clamp(elapsed / 0.16, 0.0, 1.0);
            const double appearEased = 1.0 - std::pow(1.0 - appear, 3.0);
            const double fade = std::clamp(
                (elapsed - static_cast<double>(kToastVisibleMs) / 1000.0) / 0.18, 0.0, 1.0);
            g.toastVisual = static_cast<float>(appearEased * (1.0 - fade));
            if (fade >= 1.0)
            {
                g.toastVisible = false;
                g.toastVisual = 0.0f;
            }
            mainDirty = true;
        }

        // 菜单滑入：140ms ease-out cubic。
        if (menu.sliding && menu.window)
        {
            if (!IsWindowVisible(menu.window))
            {
                menu.sliding = false;
            }
            else
            {
                const double elapsedMs = (now - menu.slideStart) * 1000.0;
                const double t = std::min(1.0, elapsedMs / kMenuSlideMs);
                const double eased = 1.0 - std::pow(1.0 - t, 3.0);
                const int offset = static_cast<int>(
                    std::lround(menu.slideFrom * (1.0 - eased)));
                SetWindowPos(
                    menu.window,
                    nullptr,
                    menu.target.left,
                    menu.target.top + offset,
                    menu.target.right - menu.target.left,
                    menu.target.bottom - menu.target.top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
                if (t >= 1.0)
                {
                    menu.sliding = false;
                }
            }
        }

        // DDC 面板滑入 + 读取转圈。
        if (monitorPanel.window && monitorPanel.shown)
        {
            if (monitorPanel.sliding)
            {
                const double elapsedMs = (now - monitorPanel.slideStart) * 1000.0;
                const double t = std::min(1.0, elapsedMs / kMonitorOpenAnimMs);
                const double eased = 1.0 - std::pow(1.0 - t, 3.0);
                const int offset = static_cast<int>(
                    std::lround(
                        (1.0 - eased) * monitorPanel.slideFromOffset *
                        monitorPanel.slideSign));
                SetWindowPos(
                    monitorPanel.window,
                    HWND_TOPMOST,
                    monitorPanel.slideTarget.left,
                    monitorPanel.slideTarget.top + offset,
                    monitorPanel.slideTarget.right - monitorPanel.slideTarget.left,
                    monitorPanel.slideTarget.bottom - monitorPanel.slideTarget.top,
                    SWP_NOACTIVATE);
                if (t >= 1.0)
                {
                    monitorPanel.sliding = false;
                }
            }
            if (monitorPanel.reading)
            {
                monitorPanel.sceneDirty = true;
                InvalidateRect(monitorPanel.window, nullptr, FALSE);
            }
        }

        if (mainDirty)
        {
            InvalidateUi();
        }

        // 拖动色温滑块时每帧最多写一次 Gamma Ramp（160Hz 下约 6ms 一次），
        // 替代过去每个 WM_MOUSEMOVE 都同步重建并写 LUT 的做法。
        if (g.eyeCareApplyPending)
        {
            g.eyeCareApplyPending = false;
            if (g.eyeCare)
            {
                ApplyEyeCareRamp();
            }
        }

        // 亮度渐变与显示刷新率同步逐帧推进。
        StepBrightnessFade(now);

        g.uiFrameActive.store(HasActiveUiAnimations());
    }


    void UiFrameThreadLoop()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        HANDLE wake = g.uiFrameWake;
        for (;;)
        {
            WaitForSingleObject(wake, INFINITE);
            if (g.uiFrameStop.load())
            {
                break;
            }
            while (g.uiFrameActive.load() && !g.uiFrameStop.load())
            {
                if (g.window && !g.uiFramePosted.exchange(true))
                {
                    PostMessageW(g.window, kUiFrameMessage, 0, 0);
                }
                // 等下一个合成帧：帧率等于显示器刷新率（本机实测 160Hz / 6.25ms）。
                DwmFlush();
            }
        }
    }


    void StartUiFrameThread()
    {
        if (g.uiFrameThread.joinable())
        {
            return;
        }
        if (!g.uiFrameWake)
        {
            g.uiFrameWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        }
        g.uiFrameStop.store(false);
        g.uiFrameActive.store(false);
        g.uiFramePosted.store(false);
        g.uiFrameLastTime = 0.0;
        g.uiFrameThread = std::thread(UiFrameThreadLoop);
    }


    void StopUiFrameThread()
    {
        if (!g.uiFrameThread.joinable())
        {
            return;
        }
        g.uiFrameStop.store(true);
        g.uiFrameActive.store(false);
        if (g.uiFrameWake)
        {
            SetEvent(g.uiFrameWake);
        }
        g.uiFrameThread.join();
        if (g.uiFrameWake)
        {
            CloseHandle(g.uiFrameWake);
            g.uiFrameWake = nullptr;
        }
        g.uiFramePosted.store(false);
    }


    void ShowSettingToast()
    {
        g.toastVisible = true;
        g.toastShownAt = NowSeconds();
        g.toastVisual = 0.0f;
        KickUiAnimations();
    }


    void DrawSwitch(HDC dc, const RECT& rect, float progress, float hover, bool maskMode)
    {
        const float t = std::clamp(progress, 0.0f, 1.0f);
        const int tPercent = static_cast<int>(std::lround(t * 100.0f));
        const int radius = (rect.bottom - rect.top) / 2;

        const COLORREF offTrack = BlendColor(g.card, g.track, 55);
        COLORREF trackColor = BlendColor(offTrack, g.accent, tPercent);
        if (hover > 0.01f)
        {
            const bool on = t > 0.5f;
            trackColor = BlendColor(
                trackColor,
                on ? g.accentHover : (g.lightTheme ? RGB(0, 0, 0) : RGB(255, 255, 255)),
                static_cast<int>(std::lround((on ? 45.0f : 10.0f) * std::clamp(hover, 0.0f, 1.0f))));
        }
        const COLORREF borderColor = t > 0.001f
            ? BlendColor(g.border, g.accent, tPercent)
            : g.border;

        RoundFillAA(
            dc,
            rect,
            radius,
            UiColor(trackColor, maskMode),
            UiColor(borderColor, maskMode));

        const int knobRadius = std::max(1, Px(4));
        const int centerY = (rect.top + rect.bottom) / 2;
        const int offCenter = rect.left + Px(4) + knobRadius;
        const int onCenter = rect.right - Px(4) - knobRadius;
        const int centerX = offCenter + static_cast<int>(
            std::lround(static_cast<float>(onCenter - offCenter) * t));

        const COLORREF offKnob = BlendColor(g.textPrimary, g.surface, 35);
        // 白色 / 浅灰强调色上白色圆点会与轨道融在一起，按对比度自动改用深色圆点。
        const COLORREF onKnob = ColorContrast(RGB(255, 255, 255), trackColor) >= 2.2
            ? RGB(255, 255, 255)
            : RGB(24, 24, 24);
        const COLORREF knobColor = BlendColor(offKnob, onKnob, tPercent);
        CircleFillAA(dc, centerX, centerY, knobRadius, UiColor(knobColor, maskMode));
    }


    void DrawUi(HDC dc, bool maskMode)
    {
        g.textMaskMode = maskMode;
        g.textCmds.clear();
        const int width = g.renderWidth > 0 ? g.renderWidth : Px(kWindowWidthDip);
        const int height = g.renderHeight > 0 ? g.renderHeight : Px(kWindowHeightDip);
        const Layout layout = BuildLayout();

        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
        const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
        SetBkMode(dc, TRANSPARENT);

        if (!maskMode && !g.liveAcrylic)
        {
            if (g.backdropReady && g.backdropDc)
            {
                BitBlt(dc, 0, 0, width, height, g.backdropDc, 0, 0, SRCCOPY);
            }
            else
            {
                constexpr int gradientBands = 32;
                for (int i = 0; i < gradientBands; ++i)
                {
                    const int top = height * i / gradientBands;
                    const int bottom = height * (i + 1) / gradientBands;
                    RECT band{0, top, width, bottom};
                    FillSolid(dc, band, BlendColor(g.surfaceTop, g.surfaceBottom, i * 100 / (gradientBands - 1)));
                }
            }
        }
        RECT highlight{0, 1, width, 2};
        FillSolid(dc, highlight, UiColor(g.surfaceHighlight, maskMode));
        RoundStroke(dc, RECT{0, 0, width, height}, Px(8), UiColor(g.border, maskMode));

        if (!g.hasHdr)
        {
            const int centerX = (layout.emptyCircle.left + layout.emptyCircle.right) / 2;
            const int circleRadius = (layout.emptyCircle.right - layout.emptyCircle.left) / 2;
            const int circleCenterY = (layout.emptyCircle.top + layout.emptyCircle.bottom) / 2;
            CircleFill(dc, centerX, circleCenterY, circleRadius, UiColor(g.card, maskMode));
            CircleStroke(dc, centerX, circleCenterY, circleRadius, UiColor(g.cardBorder, maskMode));
            RECT emptySun{centerX - Px(16), circleCenterY - Px(16), centerX + Px(16), circleCenterY + Px(16)};
            DrawTextIn(dc, emptySun, g.iconEmpty, UiColor(g.textSecondary, maskMode), L"\xE706", DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            RECT emptyTitle{layout.padX, Px(74), width - layout.padX, Px(94)};
            DrawTextIn(dc, emptyTitle, g.fontTitle, UiColor(g.textPrimary, maskMode), L"未检测到 HDR 显示器", DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            RECT emptyDescription{width / 2 - Px(140), Px(96), width / 2 + Px(140), Px(112)};
            DrawTextIn(
                dc,
                emptyDescription,
                g.fontCaption,
                UiColor(g.textSecondary, maskMode),
                L"请先在 Windows 设置中为显示器开启 HDR",
                DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

            const float emptyHover = std::clamp(g.partVisual[PartEmptySettings], 0.0f, 1.0f);
            const COLORREF buttonFill = BlendColor(g.card, g.cardHover, static_cast<int>(std::lround(emptyHover * 100.0f)));
            RoundFill(dc, layout.emptyButton, Px(5), UiColor(buttonFill, maskMode), UiColor(g.cardBorder, maskMode));
            RECT emptyButtonText = layout.emptyButton;
            DrawTextIn(dc, emptyButtonText, g.fontBody, UiColor(g.textPrimary, maskMode), L"打开显示设置", DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            DrawFocusOutline(dc, layout.emptyButton, PartEmptySettings, Px(5));

            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            FlushUiText(dc, width, height, maskMode);
            return;
        }

        SdrDisplay* display = nullptr;
        if (g.currentDisplay >= 0 && static_cast<size_t>(g.currentDisplay) < g.displays.size())
        {
            display = &g.displays[g.currentDisplay];
        }

        const bool multiple = g.displays.size() > 1;
        const float displayHover = multiple ? std::clamp(g.partVisual[PartDisplay], 0.0f, 1.0f) : 0.0f;

        // 不再给这一行套边框卡片：它只是一行信息，悬停时才出现底色（多屏时可点）。
        if (displayHover > 0.01f)
        {
            RECT hover = layout.displayRow;
            InflateRect(&hover, Px(4), 0);
            const COLORREF hoverFill = BlendColor(g.surface, g.hoverBackground, static_cast<int>(std::lround(displayHover * 100.0f)));
            RoundFill(dc, hover, Px(4), UiColor(hoverFill, maskMode), UiColor(hoverFill, maskMode));
        }

        RECT monitorIcon{layout.padX, layout.displayRow.top, layout.padX + Px(24), layout.displayRow.bottom};
        DrawTextIn(dc, monitorIcon, g.iconSmall, UiColor(g.textSecondary, maskMode), L"\xE7F4", DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        const wchar_t* hdrText = L"HDR";
        const int hdrTextWidth = TextWidth(dc, g.fontBadge, hdrText);
        const int badgeWidth = Px(8) + Px(5) + Px(3) + hdrTextWidth + Px(7);
        const int badgeRight = layout.displayRow.right - (multiple ? Px(20) : 0);
        const int badgeTop = (layout.displayRow.top + layout.displayRow.bottom - Px(20)) / 2;
        RECT badge{badgeRight - badgeWidth, badgeTop, badgeRight, badgeTop + Px(20)};
        RoundFill(dc, badge, Px(4), UiColor(g.badgeBackground, maskMode), UiColor(g.badgeBorder, maskMode));
        const int dotRadius = Px(3);
        CircleFill(dc, badge.left + Px(8) + dotRadius, (badge.top + badge.bottom) / 2, dotRadius, UiColor(g.hdrDot, maskMode));
        RECT badgeText{badge.left + Px(17), badge.top, badge.right - Px(5), badge.bottom};
        DrawTextIn(dc, badgeText, g.fontBadge, UiColor(g.textSecondary, maskMode), hdrText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        if (multiple)
        {
            RECT chevron{badge.right + Px(2), layout.displayRow.top, layout.displayRow.right, layout.displayRow.bottom};
            DrawTextIn(dc, chevron, g.iconChevron, UiColor(g.textSecondary, maskMode), L"\xE70D", DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        if (display)
        {
            std::wstring label = DisplayLabel(*display);
            RECT name{
                layout.textX,
                layout.displayRow.top,
                badge.left - Px(8),
                layout.displayRow.bottom};
            DrawTextIn(
                dc,
                name,
                g.fontBody,
                UiColor(g.textPrimary, maskMode),
                label.c_str(),
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }

        DrawFocusOutline(dc, layout.displayRow, PartDisplay, Px(4));

        RECT brightnessIcon{layout.padX, layout.sliderRow.top, layout.padX + Px(24), layout.sliderRow.bottom};
        DrawTextIn(dc, brightnessIcon, g.iconBrightness, UiColor(g.textSecondary, maskMode), L"\xE706", DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        RoundFill(dc, layout.track, Px(2), UiColor(g.sliderTrack, maskMode), UiColor(g.sliderTrack, maskMode));

        const int trackWidth = layout.track.right - layout.track.left;
        const float visualPercent = std::clamp(g.sliderVisualPercent, 0.0f, 100.0f);
        const int thumbCenterX =
            layout.track.left + static_cast<int>(std::lround(trackWidth * visualPercent / 100.0));
        const int thumbCenterY = (layout.track.top + layout.track.bottom) / 2;

        if (visualPercent > 0.0f)
        {
            const int saved = SaveDC(dc);
            IntersectClipRect(dc, layout.track.left - Px(4), layout.track.top - Px(4), thumbCenterX, layout.track.bottom + Px(4));
            RoundFill(dc, layout.track, Px(2), UiColor(g.accentSoft, maskMode), UiColor(g.accentSoft, maskMode));
            RestoreDC(dc, saved);
        }

        const float sliderHover = std::clamp(g.partVisual[PartSlider], 0.0f, 1.0f);
        const int thumbRadius = Px(8) + static_cast<int>(std::lround(sliderHover * Px(1))) +
            ((g.dragging && g.dragPart == PartSlider) ? Px(1) : 0);
        if (sliderHover > 0.02f)
        {
            const COLORREF halo = BlendColor(g.surface, g.accent, static_cast<int>(std::lround(16.0f * sliderHover)));
            CircleFillAA(dc, thumbCenterX, thumbCenterY, thumbRadius + Px(4), UiColor(halo, maskMode));
        }
        // 圆球纯强调色单色，和填充轨（accentSoft）形成对比。
        CircleFillAA(dc, thumbCenterX, thumbCenterY, thumbRadius, UiColor(g.accent, maskMode));

        if (g.keyboardFocusVisible && g.focusPart == PartSlider && GetFocus() == g.window)
        {
            CircleStroke(dc, thumbCenterX, thumbCenterY, thumbRadius + Px(3), UiColor(g.accent, maskMode));
        }

        wchar_t percentText[16]{};
        // 读数跟随圆球视觉进度平滑跳字；无渐变时与 g.percent 完全一致。
        const int shownPercent = std::clamp(
            static_cast<int>(std::lround(visualPercent)), 0, 100);
        swprintf_s(percentText, L"%d", shownPercent);
        const int unitWidth = TextWidth(dc, g.fontCaption, L"%");
        RECT percentValueRect = layout.percent;
        percentValueRect.right -= unitWidth + Px(3);
        DrawTextIn(
            dc,
            percentValueRect,
            g.fontPercent,
            UiColor(g.textPrimary, maskMode),
            percentText,
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        RECT percentUnitRect{
            layout.percent.right - unitWidth,
            layout.percent.top + Px(8),
            layout.percent.right,
            layout.percent.bottom};
        DrawTextIn(
            dc,
            percentUnitRect,
            g.fontCaption,
            UiColor(g.textSecondary, maskMode),
            L"%",
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // 护眼模式：只有右侧开关本身可点、可悬停，整行不参与交互

        RECT eyeLabel{
            layout.textX,
            layout.eyeRow.top,
            layout.eyeSwitch.left - Px(8),
            layout.eyeRow.bottom};
        DrawTextIn(
            dc,
            eyeLabel,
            g.fontBody,
            UiColor(g.textPrimary, maskMode),
            L"护眼模式",
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        DrawSwitch(dc, layout.eyeSwitch, g.eyeSwitchVisual, g.partVisual[PartEye], maskMode);
        DrawFocusOutline(dc, layout.eyeSwitch, PartEye, Px(8));

        // 护眼图标与暖色滑块同排对齐（和亮度滑块的太阳图标同一栅格）
        RECT eyeIcon{
            layout.padX,
            layout.warmRow.top,
            layout.padX + Px(24),
            layout.warmRow.bottom};
        DrawTextIn(
            dc,
            eyeIcon,
            g.iconBrightness,
            UiColor(g.eyeCare ? g.textSecondary : g.textTertiary, maskMode),
            L"\xE890",
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // 暖色强度：关闭时整行降级，且不响应鼠标
        const COLORREF warmTrackColor = g.eyeCare
            ? g.sliderTrack
            : BlendColor(g.sliderTrack, g.surface, 55);
        RoundFill(
            dc,
            layout.warmTrack,
            Px(2),
            UiColor(warmTrackColor, maskMode),
            UiColor(warmTrackColor, maskMode));

        const int warmTrackWidth = layout.warmTrack.right - layout.warmTrack.left;
        const int warmLevel = std::clamp(g.eyeCareLevel, 0, 100);
        const float warmVisual = std::clamp(g.eyeCareVisualLevel, 0.0f, 100.0f);
        const int warmThumbX = layout.warmTrack.left +
            static_cast<int>(std::lround(warmTrackWidth * warmVisual / 100.0));
        const int warmCenterY = (layout.warmTrack.top + layout.warmTrack.bottom) / 2;

        if (g.eyeCare && warmVisual > 0.0f)
        {
            const int saved = SaveDC(dc);
            IntersectClipRect(
                dc,
                layout.warmTrack.left - Px(4),
                layout.warmTrack.top - Px(4),
                warmThumbX,
                layout.warmTrack.bottom + Px(4));
            RoundFill(
                dc,
                layout.warmTrack,
                Px(2),
                UiColor(g.accentSoft, maskMode),
                UiColor(g.accentSoft, maskMode));
            RestoreDC(dc, saved);
        }

        const float warmHover = g.eyeCare ? std::clamp(g.partVisual[PartWarmth], 0.0f, 1.0f) : 0.0f;
        const int warmThumbRadius = g.eyeCare
            ? Px(7) + static_cast<int>(std::lround(warmHover * Px(1))) +
                  ((g.dragging && g.dragPart == PartWarmth) ? Px(1) : 0)
            : Px(6);
        if (warmHover > 0.02f)
        {
            const COLORREF halo = BlendColor(g.surface, g.accent, static_cast<int>(std::lround(14.0f * warmHover)));
            CircleFillAA(dc, warmThumbX, warmCenterY, warmThumbRadius + Px(3), UiColor(halo, maskMode));
        }
        // 圆球纯强调色单色，和填充轨（accentSoft）形成对比。
        CircleFillAA(
            dc,
            warmThumbX,
            warmCenterY,
            warmThumbRadius,
            UiColor(g.eyeCare ? g.accent : g.textTertiary, maskMode));

        if (g.keyboardFocusVisible && g.focusPart == PartWarmth && GetFocus() == g.window)
        {
            CircleStroke(
                dc,
                warmThumbX,
                warmCenterY,
                warmThumbRadius + Px(3),
                UiColor(g.accent, maskMode));
        }

        wchar_t warmText[16]{};
        const int kelvin = static_cast<int>(std::lround(sdr::color::KelvinForLevel(warmLevel)));
        swprintf_s(warmText, L"%dK", ((kelvin + 5) / 10) * 10);
        DrawTextIn(
            dc,
            layout.warmPercent,
            g.fontCaption,
            UiColor(g.eyeCare ? g.textSecondary : g.textTertiary, maskMode),
            warmText,
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // 护眼与亮度之间的分组分隔线
        RECT divider{layout.padX, Px(108), width - layout.padX, Px(109)};
        FillSolid(dc, divider, UiColor(g.border, maskMode));

        RECT captionRect = layout.caption;
        if (multiple)
        {
            captionRect.right = layout.sync.left - Px(8);
        }

        // Toast 显示期间隐藏说明行，避免文字在形状之后统一刷出时叠在一起。
        if (g.toastVisual <= 0.01f)
        {
            const int nits = static_cast<int>(std::lround(SdrDisplayService::WhiteLevelToNits(g.whiteLevel)));
            const wchar_t* captionLabel = L"SDR 白点";
            wchar_t captionValue[48]{};
            swprintf_s(captionValue, L"  ·  %d 尼特", nits);

            RECT labelRect = captionRect;
            DrawTextIn(dc, labelRect, g.fontCaption, UiColor(g.textTertiary, maskMode), captionLabel,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

            RECT valueRect = captionRect;
            valueRect.left += TextWidth(dc, g.fontCaption, captionLabel);
            DrawTextIn(dc, valueRect, g.fontCaption, UiColor(g.textSecondary, maskMode), captionValue,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }

        // 写入失败用内嵌 Toast 提示，不再挤占说明行。
        if (g.toastVisual > 0.01f)
        {
            const float toast = std::clamp(g.toastVisual, 0.0f, 1.0f);
            const int slide = static_cast<int>(std::lround((1.0f - toast) * Px(6)));
            RECT pill{captionRect.left - Px(6), Px(153) + slide, captionRect.right + Px(6), Px(177) + slide};
            const COLORREF pillFill = BlendColor(g.surface, g.error, static_cast<int>(std::lround(12.0f * toast)));
            const COLORREF pillBorder = BlendColor(g.surface, g.error, static_cast<int>(std::lround(42.0f * toast)));
            RoundFill(dc, pill, Px(6), UiColor(pillFill, maskMode), UiColor(pillBorder, maskMode));
            RECT iconRect{pill.left + Px(8), pill.top, pill.left + Px(24), pill.bottom};
            DrawTextIn(
                dc,
                iconRect,
                g.iconSmall,
                UiColor(g.error, maskMode),
                L"\xE7BA",
                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            RECT toastTextRect{pill.left + Px(26), pill.top, pill.right - Px(8), pill.bottom};
            DrawTextIn(
                dc,
                toastTextRect,
                g.fontCaption,
                UiColor(g.error, maskMode),
                L"调整失败，请确认 HDR 仍已开启",
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }


        if (multiple)
        {
            const float syncHover = std::clamp(g.partVisual[PartSync], 0.0f, 1.0f);
            RECT syncRect = layout.sync;
            InflateRect(&syncRect, Px(4), 0);
            if (syncHover > 0.01f)
            {
                const COLORREF fill = BlendColor(g.surface, g.hoverBackground, static_cast<int>(std::lround(syncHover * 100.0f)));
                RoundFill(dc, syncRect, Px(4), UiColor(fill, maskMode), UiColor(fill, maskMode));
            }
            DrawTextIn(dc, layout.sync, g.fontCaption, UiColor(g.accent, maskMode), L"同步全部",
                       DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            DrawFocusOutline(dc, layout.sync, PartSync, Px(4));
        }

        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        FlushUiText(dc, width, height, maskMode);
    }


    void InvalidateUi()
    {
        g.sceneDirty = true;
        if (g.isOpen)
        {
            InvalidateRect(g.window, nullptr, FALSE);
        }
    }


    void FlushTrayTooltip()
    {
        if (!g.trayAdded)
        {
            return;
        }
        wcsncpy_s(g.notifyData.szTip, g.trayTooltip.c_str(), _TRUNCATE);
        g.notifyData.uFlags = NIF_TIP | NIF_SHOWTIP;
        Shell_NotifyIconW(NIM_MODIFY, &g.notifyData);
    }


    void UpdateTrayTooltip()
    {
        if (g.hasHdr && g.currentDisplay >= 0 &&
            static_cast<size_t>(g.currentDisplay) < g.displays.size())
        {
            const int nits = static_cast<int>(
                std::lround(SdrDisplayService::WhiteLevelToNits(g.whiteLevel)));
            wchar_t buffer[160]{};
            if (g.eyeCare)
            {
                swprintf_s(
                    buffer,
                    L"SDR 亮度  %d%%  ·  %d 尼特  ·  护眼 %d%%  ·  %s",
                    g.percent,
                    nits,
                    g.eyeCareLevel,
                    DisplayLabel(g.displays[g.currentDisplay]).c_str());
            }
            else
            {
                swprintf_s(
                    buffer,
                    L"SDR 亮度  %d%%  ·  %d 尼特  ·  %s",
                    g.percent,
                    nits,
                    DisplayLabel(g.displays[g.currentDisplay]).c_str());
            }
            g.trayTooltip = buffer;
        }
        else
        {
            g.trayTooltip = L"SDR 内容亮度";
        }

        if (g.trayTooltip.size() > 120)
        {
            g.trayTooltip.resize(120);
            g.trayTooltip += L"…";
        }

        if (g.trayAdded && g.window)
        {
            // Shell_NotifyIconW 是同步 Shell IPC，可能阻塞数十毫秒；合并到定时器里更新，
            // 避免松手瞬间的提示刷新拖住 UI 线程和滑动动画。
            if (wcscmp(g.notifyData.szTip, g.trayTooltip.c_str()) != 0)
            {
                SetTimer(g.window, kTooltipTimerId, kTooltipDelayMs, nullptr);
            }
        }
    }


    void RegisterHotkeys()
    {
        if (!g.window)
        {
            return;
        }

        g.hotkeyToggle = RegisterHotKey(g.window, kHotkeyToggle, kHotkeyModifiers, 'B') != FALSE;
        g.hotkeyUp = RegisterHotKey(g.window, kHotkeyUp, kHotkeyModifiers, VK_UP) != FALSE;
        g.hotkeyDown = RegisterHotKey(g.window, kHotkeyDown, kHotkeyModifiers, VK_DOWN) != FALSE;
        if (!g.hotkeyToggle)
        {
            sdr::log::Warn(L"全局热键 Ctrl+Alt+B 注册失败（可能已被其他程序占用）");
        }
        if (!g.hotkeyUp || !g.hotkeyDown)
        {
            sdr::log::Warn(L"全局热键 Ctrl+Alt+↑/↓ 注册失败（可能已被其他程序占用）");
        }
    }


    void UnregisterHotkeys()
    {
        if (!g.window)
        {
            return;
        }

        if (g.hotkeyToggle)
        {
            UnregisterHotKey(g.window, kHotkeyToggle);
            g.hotkeyToggle = false;
        }
        if (g.hotkeyUp)
        {
            UnregisterHotKey(g.window, kHotkeyUp);
            g.hotkeyUp = false;
        }
        if (g.hotkeyDown)
        {
            UnregisterHotKey(g.window, kHotkeyDown);
            g.hotkeyDown = false;
        }
    }


    HICON LoadTrayIcon()
    {
        const int resourceId = g.lightTaskbar ? IDI_TRAY_ON_LIGHT : IDI_TRAY_ON_DARK;
        // 托盘图标由任务栏按“任务栏所在显示器”的 DPI 渲染。启动时 g.dpi 还是默认的
        // 96，会加载 16px 图标，任务栏在 200% 下把它放大到 32px —— 这就是"资源管理器
        // 里清楚、任务栏里糊"的原因。这里直接问任务栏要它的 DPI。
        UINT dpi = static_cast<UINT>(g.dpi > 0 ? g.dpi : 96);
        if (HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr))
        {
            const UINT taskbarDpi = GetDpiForWindow(taskbar);
            if (taskbarDpi >= 96)
            {
                dpi = taskbarDpi;
            }
        }
        else
        {
            const UINT systemDpi = GetDpiForSystem();
            if (systemDpi >= 96)
            {
                dpi = systemDpi;
            }
        }
        const int size = GetSystemMetricsForDpi(SM_CXSMICON, dpi);
        HICON icon = static_cast<HICON>(LoadImageW(
            g.instance,
            MAKEINTRESOURCEW(resourceId),
            IMAGE_ICON,
            size,
            size,
            0));
        if (!icon)
        {
            icon = LoadIconW(g.instance, MAKEINTRESOURCEW(IDI_APP));
        }
        return icon;
    }


    // Windows 11 没有公开接口把托盘图标固定到任务栏，只能写 shell 的
    // NotifyIconSettings（IsPromoted=1），再重新注册一次让 shell 读取。
    bool PromoteTrayIconInRegistry()
    {
        wchar_t executable[MAX_PATH]{};
        if (!GetModuleFileNameW(nullptr, executable, MAX_PATH))
        {
            return false;
        }

        HKEY root = nullptr;
        if (RegOpenKeyExW(
                HKEY_CURRENT_USER,
                L"Control Panel\\NotifyIconSettings",
                0,
                KEY_READ | KEY_WRITE,
                &root) != ERROR_SUCCESS)
        {
            return false;
        }

        bool updated = false;
        for (DWORD index = 0;; ++index)
        {
            wchar_t name[128]{};
            DWORD nameLength = 128;
            if (RegEnumKeyExW(
                    root,
                    index,
                    name,
                    &nameLength,
                    nullptr,
                    nullptr,
                    nullptr,
                    nullptr) != ERROR_SUCCESS)
            {
                break;
            }

            HKEY item = nullptr;
            if (RegOpenKeyExW(root, name, 0, KEY_READ | KEY_SET_VALUE, &item) != ERROR_SUCCESS)
            {
                continue;
            }

            wchar_t path[1024]{};
            DWORD pathSize = sizeof(path);
            DWORD type = 0;
            if (RegQueryValueExW(
                    item,
                    L"ExecutablePath",
                    nullptr,
                    &type,
                    reinterpret_cast<BYTE*>(path),
                    &pathSize) == ERROR_SUCCESS &&
                type == REG_SZ &&
                _wcsicmp(path, executable) == 0)
            {
                DWORD promoted = 0;
                DWORD promotedSize = sizeof(promoted);
                if (RegQueryValueExW(
                        item,
                        L"IsPromoted",
                        nullptr,
                        nullptr,
                        reinterpret_cast<BYTE*>(&promoted),
                        &promotedSize) != ERROR_SUCCESS ||
                    promoted == 0)
                {
                    const DWORD value = 1;
                    updated =
                        RegSetValueExW(
                            item,
                            L"IsPromoted",
                            0,
                            REG_DWORD,
                            reinterpret_cast<const BYTE*>(&value),
                            sizeof(value)) == ERROR_SUCCESS;
                }
                RegCloseKey(item);
                break;
            }
            RegCloseKey(item);
        }

        RegCloseKey(root);
        return updated;
    }


    bool AddTrayIcon()
    {
        if (g.trayAdded)
        {
            return true;
        }

        if (!g.trayIcon)
        {
            g.trayIcon = LoadTrayIcon();
        }

        g.notifyData = {};
        g.notifyData.cbSize = sizeof(g.notifyData);
        g.notifyData.hWnd = g.window;
        g.notifyData.uID = kTrayIconId;
        g.notifyData.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        g.notifyData.uCallbackMessage = kTrayMessage;
        g.notifyData.hIcon = g.trayIcon;
        wcsncpy_s(g.notifyData.szTip, g.trayTooltip.c_str(), _TRUNCATE);

        if (!Shell_NotifyIconW(NIM_ADD, &g.notifyData))
        {
            return false;
        }

        g.notifyData.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &g.notifyData);

        g.trayAdded = true;

        // 首次运行稍后再把图标固定到任务栏（shell 的注册表项是异步创建的）。
        if (g.promoteTrayOnStart)
        {
            SetTimer(g.window, kTrayPromoteTimerId, 600, nullptr);
        }
        return true;
    }


    void RefreshTrayTheme()
    {
        HICON oldIcon = g.trayIcon;
        g.trayIcon = LoadTrayIcon();
        if (!g.trayIcon)
        {
            g.trayIcon = oldIcon;
            return;
        }

        if (g.trayAdded)
        {
            g.notifyData.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP;
            g.notifyData.hIcon = g.trayIcon;
            wcscpy_s(g.notifyData.szTip, g.trayTooltip.c_str());
            Shell_NotifyIconW(NIM_MODIFY, &g.notifyData);
        }

        if (oldIcon)
        {
            DestroyIcon(oldIcon);
        }
    }


    void RemoveTrayIcon()
    {
        if (g.trayAdded)
        {
            NOTIFYICONDATAW data{};
            data.cbSize = sizeof(data);
            data.hWnd = g.window;
            data.uID = kTrayIconId;
            Shell_NotifyIconW(NIM_DELETE, &data);
            g.trayAdded = false;
        }

        if (g.trayIcon)
        {
            DestroyIcon(g.trayIcon);
            g.trayIcon = nullptr;
        }
    }


    void StartHideTimer()
    {
        if (g.isOpen && !g.menuOpen)
        {
            SetTimer(g.window, kHideTimerId, kHideDelayMs, nullptr);
        }
    }



    void RefreshHoverFromCursor()
    {
        POINT cursor{};
        if (!GetCursorPos(&cursor))
        {
            return;
        }
        ScreenToClient(g.window, &cursor);

        RECT client{};
        GetClientRect(g.window, &client);

        Part hover = PtInRect(&client, cursor) ? HitTest(cursor) : PartNone;
        if (hover == PartSlider && !g.hasHdr)
        {
            hover = PartNone;
        }
        g.hoverPart = hover;
    }


    void PerformAction(Part part)
    {
        switch (part)
        {
        case PartDisplay:
            ShowDisplayMenu();
            break;
        case PartEye:
            ToggleEyeCare();
            break;
        case PartSync:
            SyncAllDisplays();
            break;
        case PartEmptySettings:
            OpenDisplaySettings();
            break;
        default:
            break;
        }
    }



    double BezierComponent(double t, double control1, double control2)
    {
        const double inverse = 1.0 - t;
        return 3.0 * inverse * inverse * t * control1 +
               3.0 * inverse * t * t * control2 +
               t * t * t;
    }


    double SolveBezier(double x1, double y1, double x2, double y2, double x)
    {
        double low = 0.0;
        double high = 1.0;
        double t = x;
        for (int i = 0; i < 10; ++i)
        {
            const double current = BezierComponent(t, x1, x2);
            if (std::abs(current - x) < 1e-4)
            {
                break;
            }
            if (current < x)
            {
                low = t;
            }
            else
            {
                high = t;
            }
            t = (low + high) * 0.5;
        }
        return BezierComponent(t, y1, y2);
    }


    // 与右键菜单完全一致的 ease-out cubic
    float EaseEnter(float t)
    {
        const float clamped = std::clamp(t, 0.0f, 1.0f);
        const float inverse = 1.0f - clamped;
        return 1.0f - inverse * inverse * inverse;
    }


    // 出场 cubic-bezier(0.3, 0, 1, 1)：Material standard accelerate / 华为 EaseIn
    float EaseExit(float t)
    {
        return static_cast<float>(SolveBezier(0.3, 0.0, 1.0, 1.0, t));
    }


    bool SystemAnimationsEnabled()
    {
        BOOL enabled = TRUE;
        if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
        {
            return true;
        }
        return enabled != FALSE;
    }


    void ApplyFlyoutFrame(const RECT& target, int offset)
    {
        const int width = target.right - target.left;
        const int height = target.bottom - target.top;

        // 沿任务栏所在边的法线方向滑入/滑出（底/顶为纵向，左/右为横向）。
        const int x = target.left + g.flyoutSlide.x * offset;
        const int y = target.top + g.flyoutSlide.y * offset;
        SetWindowPos(
            g.window,
            nullptr,
            x,
            y,
            width,
            height,
            SWP_NOZORDER | SWP_NOACTIVATE);

        // 立刻同步重画。WM_PAINT 是队列里优先级最低的消息，动画期间每 6ms 就有
        // 一帧 WM_APP+4 投进来，它会被一直压到最后，表现就是「动画全程空白、
        // 结束时内容才突然出现」。这里强制把这一帧画完再走下一帧。
        if (IsWindowVisible(g.window))
        {
            UpdateWindow(g.window);
        }
    }


    void MoveFlyoutTo(const RECT& target, int offset)
    {
        ApplyFlyoutFrame(target, offset);
    }


    void AnimThreadLoop()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);
        const double ticksToMs = 1000.0 / static_cast<double>(frequency.QuadPart);

        for (;;)
        {
            AnimJob job;
            {
                std::unique_lock<std::mutex> lock(g.animMutex);
                g.animCv.wait(lock, []
                {
                    return g.animStop || g.animPending;
                });
                if (g.animStop)
                {
                    return;
                }
                job = g.animJob;
                g.animPending = false;
            }

            LARGE_INTEGER started{};
            QueryPerformanceCounter(&started);
            for (;;)
            {
                if (g.animGeneration.load() != job.generation)
                {
                    break;
                }

                LARGE_INTEGER now{};
                QueryPerformanceCounter(&now);
                const double elapsedMs =
                    static_cast<double>(now.QuadPart - started.QuadPart) * ticksToMs;
                const double t = job.duration > 0
                                     ? std::min(1.0, elapsedMs / static_cast<double>(job.duration))
                                     : 1.0;
                const double eased = job.opening
                                         ? static_cast<double>(EaseEnter(static_cast<float>(t)))
                                         : static_cast<double>(EaseExit(static_cast<float>(t)));
                const int offset = static_cast<int>(
                    std::lround(job.from + (job.to - job.from) * eased));

                g.animLatestOffset.store(offset);
                if (!g.animFramePosted.exchange(true))
                {
                    PostMessageW(job.window, kAnimFrameMessage, job.generation, 0);
                }

                if (t >= 1.0)
                {
                    break;
                }

                // 等到下一个合成帧，动画自然跟随显示器刷新率。
                LARGE_INTEGER before{};
                QueryPerformanceCounter(&before);
                DwmFlush();
                LARGE_INTEGER after{};
                QueryPerformanceCounter(&after);
                const double frameMs =
                    static_cast<double>(after.QuadPart - before.QuadPart) * ticksToMs;
                if (frameMs < 1.0)
                {
                    Sleep(2);
                }
            }

            PostMessageW(job.window, kAnimDoneMessage, job.generation, 0);
        }
    }


    void StartAnimThread()
    {
        if (g.animThread.joinable())
        {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(g.animMutex);
            g.animStop = false;
            g.animPending = false;
        }
        g.animThread = std::thread(AnimThreadLoop);
    }


    void StopAnimThread()
    {
        if (!g.animThread.joinable())
        {
            return;
        }
        ++g.animGeneration;
        {
            std::lock_guard<std::mutex> lock(g.animMutex);
            g.animStop = true;
            g.animPending = false;
        }
        g.animCv.notify_all();
        g.animThread.join();
    }


    void StartFlyoutAnimation(bool opening, const RECT& target, int fromOffset)
    {
        StartAnimThread();

        const int slide = Px(kOpenSlideDip);
        const int from = std::clamp(fromOffset, 0, slide);
        const int to = opening ? 0 : Px(kCloseSlideDip);
        const int duration = opening ? kOpenAnimMs : kCloseAnimMs;
        const unsigned generation = ++g.animGeneration;

        g.animTarget = target;
        g.animating = true;
        g.animatingIn = opening;
        g.animFramePosted.store(false);

        {
            std::lock_guard<std::mutex> lock(g.animMutex);
            g.animJob = AnimJob{};
            g.animJob.window = g.window;
            g.animJob.target = target;
            g.animJob.from = from;
            g.animJob.to = to;
            g.animJob.duration = duration;
            g.animJob.opening = opening;
            g.animJob.generation = generation;
            g.animPending = true;
        }
        g.animCv.notify_one();

        ApplyFlyoutFrame(target, from);
    }


    void SettleFlyoutEntrance()
    {
        if (!g.animating || !g.animatingIn)
        {
            return;
        }
        ++g.animGeneration;
        g.animating = false;
        g.animFramePosted.store(false);
        MoveFlyoutTo(g.animTarget, 0);
    }


    void CancelFlyoutClose()
    {
        if (!g.closing)
        {
            return;
        }
        ++g.animGeneration;
        g.animating = false;
        g.closing = false;
        g.animFramePosted.store(false);
        MoveFlyoutTo(g.animTarget, 0);
    }


    enum class TaskbarEdge
    {
        Bottom,
        Top,
        Left,
        Right
    };


    // 判断任务栏所在边：优先用工作区相对显示器矩形的内缩量，自动隐藏等无内缩
    // 情况退回托盘图标位置离哪条屏幕边最近。
    TaskbarEdge DetectTaskbarEdge(HMONITOR monitor)
    {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info))
        {
            return TaskbarEdge::Bottom;
        }

        const int bottomInset = info.rcMonitor.bottom - info.rcWork.bottom;
        const int topInset = info.rcWork.top - info.rcMonitor.top;
        const int leftInset = info.rcWork.left - info.rcMonitor.left;
        const int rightInset = info.rcMonitor.right - info.rcWork.right;
        int bestInset = bottomInset;
        TaskbarEdge edge = TaskbarEdge::Bottom;
        if (topInset > bestInset)
        {
            bestInset = topInset;
            edge = TaskbarEdge::Top;
        }
        if (leftInset > bestInset)
        {
            bestInset = leftInset;
            edge = TaskbarEdge::Left;
        }
        if (rightInset > bestInset)
        {
            bestInset = rightInset;
            edge = TaskbarEdge::Right;
        }
        if (bestInset >= 2)
        {
            return edge;
        }

        const RECT tray = GetTrayIconRect();
        const int cx = (tray.left + tray.right) / 2;
        const int cy = (tray.top + tray.bottom) / 2;
        if (!PtInRect(&info.rcMonitor, POINT{cx, cy}))
        {
            return TaskbarEdge::Bottom;
        }
        const int distances[4] = {
            static_cast<int>(info.rcMonitor.bottom) - cy, // bottom
            cy - static_cast<int>(info.rcMonitor.top),    // top
            cx - static_cast<int>(info.rcMonitor.left),   // left
            static_cast<int>(info.rcMonitor.right) - cx   // right
        };
        int nearest = 0;
        for (int i = 1; i < 4; ++i)
        {
            if (distances[i] < distances[nearest])
            {
                nearest = i;
            }
        }
        static constexpr TaskbarEdge kEdges[4] = {
            TaskbarEdge::Bottom,
            TaskbarEdge::Top,
            TaskbarEdge::Left,
            TaskbarEdge::Right};
        return kEdges[nearest];
    }


    bool PrepareFlyout(bool refreshDisplays)
    {
        if (g.exitRequested)
        {
            return false;
        }

        POINT cursor{};
        if (GetCursorPos(&cursor))
        {
            g.showAnchor = cursor;
        }

        HMONITOR monitor = MonitorFromPoint(g.showAnchor, MONITOR_DEFAULTTONEAREST);
        MONITORINFO monitorInfo{};
        monitorInfo.cbSize = sizeof(monitorInfo);
        if (!GetMonitorInfoW(monitor, &monitorInfo))
        {
            monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
            GetMonitorInfoW(monitor, &monitorInfo);
        }

        UINT dpiX = 96;
        UINT dpiY = 96;
        if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
        {
            dpiX = 96;
        }

        if (g.dpi != static_cast<int>(dpiX))
        {
            g.dpi = static_cast<int>(dpiX);
            DestroyFonts();
            DestroyBackBuffer();
        }

        if (refreshDisplays)
        {
            RefreshDisplays();
        }
        CreateFonts();

        const int width = Px(kWindowWidthDip);
        const int height = Px(kWindowHeightDip);
        const int margin = Px(12);
        const int gap = Px(8);

        // 按任务栏所在边把面板停靠到工作区对应角落，并让滑入方向与任务栏边缘垂直。
        const TaskbarEdge edge = DetectTaskbarEdge(monitor);
        const RECT trayRect = GetTrayIconRect();
        const bool trayOnMonitor =
            MonitorFromRect(&trayRect, MONITOR_DEFAULTTONEAREST) == monitor;
        const int trayCenterX = (trayRect.left + trayRect.right) / 2;
        const int trayCenterY = (trayRect.top + trayRect.bottom) / 2;
        const int monitorCenterX =
            (monitorInfo.rcMonitor.left + monitorInfo.rcMonitor.right) / 2;
        const int monitorCenterY =
            (monitorInfo.rcMonitor.top + monitorInfo.rcMonitor.bottom) / 2;

        int x = 0;
        int y = 0;
        POINT slide{0, 1};
        switch (edge)
        {
        case TaskbarEdge::Top:
            x = (trayOnMonitor && trayCenterX < monitorCenterX)
                    ? monitorInfo.rcWork.left + margin
                    : monitorInfo.rcWork.right - width - margin;
            y = monitorInfo.rcWork.top + gap;
            slide = POINT{0, -1};
            break;
        case TaskbarEdge::Left:
            x = monitorInfo.rcWork.left + gap;
            y = (trayOnMonitor && trayCenterY < monitorCenterY)
                    ? monitorInfo.rcWork.top + margin
                    : monitorInfo.rcWork.bottom - height - margin;
            slide = POINT{-1, 0};
            break;
        case TaskbarEdge::Right:
            x = monitorInfo.rcWork.right - width - gap;
            y = (trayOnMonitor && trayCenterY < monitorCenterY)
                    ? monitorInfo.rcWork.top + margin
                    : monitorInfo.rcWork.bottom - height - margin;
            slide = POINT{1, 0};
            break;
        case TaskbarEdge::Bottom:
        default:
            x = (trayOnMonitor && trayCenterX < monitorCenterX)
                    ? monitorInfo.rcWork.left + margin
                    : monitorInfo.rcWork.right - width - margin;
            y = monitorInfo.rcWork.bottom - height - gap;
            slide = POINT{0, 1};
            break;
        }

        const int minX = monitorInfo.rcWork.left + gap;
        const int maxX = std::max(minX, static_cast<int>(monitorInfo.rcWork.right) - width - gap);
        x = std::clamp(x, minX, maxX);
        const int minY = monitorInfo.rcWork.top + gap;
        const int maxY = std::max(minY, static_cast<int>(monitorInfo.rcWork.bottom) - height - gap);
        y = std::clamp(y, minY, maxY);
        g.flyoutSlide = slide;

        const bool wasVisible = IsWindowVisible(g.window) != FALSE;
        SetWindowPos(
            g.window,
            HWND_TOPMOST,
            x,
            y,
            width,
            height,
            SWP_NOACTIVATE);

        if (g.liveAcrylic)
        {
            ApplyAcrylicEffect(true);
        }

        if (!wasVisible)
        {
            if (g.liveAcrylic || SuppressVisualEffects())
            {
                DestroyBackdrop();
                g.backdropReady = false;
            }
            else
            {
                CaptureBackdrop(x, y, width, height);
            }
        }

        g.flyoutRect = RECT{x, y, x + width, y + height};

        g.isOpen = true;
        g.hoverPart = PartNone;
        g.focusPart = g.hasHdr ? PartSlider : PartEmptySettings;
        g.keyboardFocusVisible = false;
        g.dragging = false;
        g.settingError = false;
        std::fill(std::begin(g.partVisual), std::end(g.partVisual), 0.0f);
        g.toastVisible = false;
        g.toastVisual = 0.0f;
        g.uiFrameLastTime = 0.0;
        KickUiAnimations();
        return true;
    }


    void ShowFlyout()
    {
        RECT before{};
        GetWindowRect(g.window, &before);
        const bool wasVisible = IsWindowVisible(g.window) != FALSE;

        if (!PrepareFlyout(true))
        {
            return;
        }

        g.flashing = false;
        g.closing = false;

        RECT target{};
        GetWindowRect(g.window, &target);

        // 系统关闭了「动画效果」时直接落位，尊重无障碍设置。
        const bool animate = SystemAnimationsEnabled();
        const int slide = Px(kOpenSlideDip);
        int from = slide;
        if (wasVisible)
        {
            // 收起动画中途被打断：从当前位置沿滑入方向续上，别跳回起点。
            const int distance =
                static_cast<int>(before.left - target.left) * g.flyoutSlide.x +
                static_cast<int>(before.top - target.top) * g.flyoutSlide.y;
            from = std::clamp(distance, 0, slide);
        }
        if (!animate)
        {
            from = 0;
        }

        // 首帧就放在起点，避免先在终点闪一下。
        ApplyFlyoutFrame(target, from);

        ShowWindow(g.window, SW_SHOW);
        SetForegroundWindow(g.window);
        SetFocus(g.window);
        UpdateWindow(g.window);
        if (animate)
        {
            // 等一帧合成：新窗口（尤其带亚克力背板）第一次上屏要几十毫秒，
            // 不等的话动画已经跑了一半窗口才出现，开头会"跳"一下。
            DwmFlush();
            StartFlyoutAnimation(true, target, from);
        }
        g.sceneDirty = true;
        InvalidateRect(g.window, nullptr, FALSE);
        UpdateTrayTooltip();
    }


    void FlashFlyout()
    {
        if (g.isOpen)
        {
            SetTimer(g.window, kHideTimerId, kFlashHideMs, nullptr);
            InvalidateUi();
            return;
        }

        if (!PrepareFlyout(false))
        {
            return;
        }

        g.flashing = true;
        g.closing = false;

        RECT target{};
        GetWindowRect(g.window, &target);

        const bool animate = SystemAnimationsEnabled();
        const int from = animate ? Px(kOpenSlideDip) : 0;
        ApplyFlyoutFrame(target, from);

        ShowWindow(g.window, SW_SHOWNOACTIVATE);
        UpdateWindow(g.window);
        if (animate)
        {
            DwmFlush();
            StartFlyoutAnimation(true, target, from);
        }
        SetTimer(g.window, kHideTimerId, kFlashHideMs, nullptr);
        g.sceneDirty = true;
        InvalidateRect(g.window, nullptr, FALSE);
        UpdateTrayTooltip();
    }


    void HideFlyoutImmediate()
    {
        ++g.animGeneration;
        g.animFramePosted.store(false);
        g.animating = false;
        g.closing = false;
        KillTimer(g.window, kHideTimerId);
        g.eyeSwitchAnimating = false;
        g.eyeSwitchVisual = g.eyeCare ? 1.0f : 0.0f;
        if (g.dragging)
        {
            const bool brightnessDrag = g.dragPart == PartSlider;
            ReleaseCapture();
            g.dragging = false;
            g.dragPart = PartNone;
            if (brightnessDrag)
            {
                if (!g.brightnessFadeActive &&
                    g.writerLastQueuedPercent != g.percent)
                {
                    QueueBrightnessWrite(g.percent, InteractiveCommitFinalValue());
                }
            }
            else
            {
                CommitPendingEyeCare();
            }
        }

        g.isOpen = false;
        g.flashing = false;
        g.hoverPart = PartNone;
        g.menuOpen = false;
        UpdateTrayTooltip();
        ShowWindow(g.window, SW_HIDE);
        DestroyFonts();
        DestroyBackBuffer();
        DestroyBackdrop();
        SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    }


    void HideFlyout()
    {
        if (g.exitRequested || !g.isOpen || g.closing || !IsWindowVisible(g.window) ||
            !SystemAnimationsEnabled())
        {
            HideFlyoutImmediate();
            return;
        }

        const RECT target = g.flyoutRect;
        g.closing = true;
        g.flashing = false;
        StartFlyoutAnimation(false, target, 0);
    }


    void PostHideIfInactive()
    {
        if (!g.isOpen || g.menuOpen || g.animating || g.closing)
        {
            return;
        }

        HWND foreground = GetForegroundWindow();
        DWORD processId = 0;
        if (foreground)
        {
            GetWindowThreadProcessId(foreground, &processId);
        }

        if (processId != GetCurrentProcessId())
        {
            HideFlyout();
        }
    }


    void HideWindowForSettings()
    {
        if (g.isOpen)
        {
            HideFlyout();
        }
    }


    void ExitApplication()
    {
        if (g.exitRequested)
        {
            return;
        }

        g.exitRequested = true;
        ++g.animGeneration;
        KillTimer(g.window, kHideTimerId);
        g.ddcService.CancelPendingWrites();
        CloseMonitorPanel();
        if (g.dragging)
        {
            ReleaseCapture();
            g.dragging = false;
            g.dragPart = PartNone;
        }
        CommitPendingEyeCare();
        g.brightnessFadeActive = false;
        g.brightnessFadeFromDrag = false;
        if (g.hasHdr)
        {
            QueueBrightnessWrite(g.percent, InteractiveCommitFinalValue());
        }
        UnregisterHotkeys();
        RemoveTrayIcon();
        // 护眼开启时保留已写入的暖色 Ramp，退出后效果继续生效。
        DestroyFonts();
        DestroyBackBuffer();
        DestroyBackdrop();
        DestroyWindow(g.window);
    }


    void ToggleFlyout()
    {
        // 收起动画进行中再次触发，应当理解为“重新打开”，而不是立刻隐藏。
        if (g.isOpen && !g.flashing && !g.closing)
        {
            HideFlyout();
        }
        else
        {
            ShowFlyout();
        }
    }


    void OnHotkey(int id)
    {
        if (g.exitRequested)
        {
            return;
        }

        if (id == kHotkeyToggle)
        {
            ToggleFlyout();
            return;
        }

        if (id != kHotkeyUp && id != kHotkeyDown)
        {
            return;
        }

        if (!g.hasHdr)
        {
            FlashFlyout();
            return;
        }

        SetInteractivePercent(g.percent + (id == kHotkeyUp ? kHotkeyStep : -kHotkeyStep), true);
        FlashFlyout();
    }


    void SetSliderFromMouse(int mouseX)
    {
        if (!g.hasHdr)
        {
            return;
        }

        const Layout layout = BuildLayout();
        const int width = layout.track.right - layout.track.left;
        if (width <= 0)
        {
            return;
        }

        const int x = std::clamp(mouseX, static_cast<int>(layout.track.left), static_cast<int>(layout.track.right));
        const float visualPercent =
            static_cast<float>(x - layout.track.left) * 100.0f / static_cast<float>(width);
        const int percent = std::clamp(static_cast<int>(std::lround(visualPercent)), 0, 100);

        const bool useFade = g.brightnessFade && g.dwmBoost && g.currentMonitor;
        if (!useFade)
        {
            // 渐变关闭或无实时 Boost 能力：圆球与亮度都即时跟手。
            if (g.brightnessFadeActive)
            {
                CancelBrightnessFade();
            }
            g.brightnessFadeFromDrag = false;
            g.sliderVisualPercent = visualPercent;
            g.brightnessVisualPercent = visualPercent;
            const bool liveBoosted = ApplyLiveBoost(visualPercent);
            if (percent != g.percent)
            {
                g.percent = percent;
                g.whiteLevel = SdrDisplayService::PercentToWhiteLevel(percent);
                g.settingError = false;
                QueueBrightnessWrite(percent, liveBoosted ? 0 : 1);
            }
            InvalidateUi();
            return;
        }

        // 渐变开启：圆球直接跟手，画面亮度则交给同一平滑引擎缓慢追赶拖动目标，
        // 拖动过程不再直接跳变亮度。
        g.sliderVisualPercent = visualPercent;
        if (percent != g.percent)
        {
            if (!g.brightnessFadeActive)
            {
                g.brightnessFadeActive = true;
                g.brightnessFadeLastTime = NowSeconds();
            }
            g.brightnessFadeFromDrag = true;
            g.brightnessFadeTargetPercent = percent;
            g.percent = percent;
            g.settingError = false;
            KickUiAnimations();
        }
        else if (g.brightnessFadeActive && g.dragging && g.dragPart == PartSlider)
        {
            // 已有渐变在跑时点在同一档位：也标记为拖拽态，避免圆球被渐变的浮点值拉走。
            g.brightnessFadeFromDrag = true;
        }

        InvalidateUi();
    }


    void OnMouseMove(POINT point)
    {
        if (g.dragging)
        {
            if (g.dragPart == PartWarmth)
            {
                SetWarmthFromMouse(point.x);
            }
            else
            {
                SetSliderFromMouse(point.x);
            }
            return;
        }

        Part hover = HitTest(point);
        if (hover == PartSlider && !g.hasHdr)
        {
            hover = PartNone;
        }

        if (hover != g.hoverPart)
        {
            g.hoverPart = hover;
            UpdatePartAnimations();
            InvalidateUi();
        }

        if (!g.trackingMouse)
        {
            TRACKMOUSEEVENT track{};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE;
            track.hwndTrack = g.window;
            TrackMouseEvent(&track);
            g.trackingMouse = true;
        }
    }


    void OnTrayMessage(LPARAM lParam)
    {
        const UINT event = LOWORD(static_cast<DWORD_PTR>(lParam));
        if (event != NIN_SELECT &&
            event != NIN_KEYSELECT &&
            event != WM_LBUTTONUP &&
            event != WM_MBUTTONUP &&
            event != WM_RBUTTONUP &&
            event != WM_CONTEXTMENU)
        {
            return;
        }

        const ULONGLONG now = GetTickCount64();
        if (now - g.lastTrayActivation < 250)
        {
            return;
        }
        // 菜单刚刚被任务栏点击关掉时，同一次点击产生的托盘消息不应再把它弹回来。
        if (menu.lastClosed != 0 && now - menu.lastClosed < 300)
        {
            return;
        }
        g.lastTrayActivation = now;

        POINT cursor{};
        GetCursorPos(&cursor);
        g.showAnchor = cursor;

        if (event == WM_MBUTTONUP)
        {
            if (!g.hasHdr)
            {
                return;
            }
            // 中键在 25 / 50 / 75 / 100 四档间循环，并轻弹面板确认。
            static constexpr int kSteps[] = {25, 50, 75, 100};
            int next = kSteps[0];
            for (int step : kSteps)
            {
                if (step > g.percent)
                {
                    next = step;
                    break;
                }
            }
            SetInteractivePercent(next, true);
            FlashFlyout();
            return;
        }

        if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU)
        {
            ShowMainMenu(true);
        }
        else
        {
            ToggleFlyout();
        }
    }


    void MoveFocus(bool forward)
    {
        std::vector<Part> parts;
        if (g.hasHdr)
        {
            if (g.displays.size() > 1)
            {
                parts.push_back(PartDisplay);
            }
            parts.push_back(PartEye);
            if (g.eyeCare)
            {
                parts.push_back(PartWarmth);
            }
            parts.push_back(PartSlider);
            if (g.displays.size() > 1)
            {
                parts.push_back(PartSync);
            }
        }
        else
        {
            parts.push_back(PartEmptySettings);
        }

        auto iterator = std::find(parts.begin(), parts.end(), static_cast<Part>(g.focusPart));
        int index = iterator == parts.end() ? 0 : static_cast<int>(iterator - parts.begin());
        if (forward)
        {
            index = (index + 1) % static_cast<int>(parts.size());
        }
        else
        {
            index = (index - 1 + static_cast<int>(parts.size())) % static_cast<int>(parts.size());
        }

        g.focusPart = parts[index];
        g.keyboardFocusVisible = true;
        UpdatePartAnimations();
        InvalidateUi();
    }


    void OnKeyDown(WPARAM key)
    {
        if (key == VK_ESCAPE)
        {
            HideFlyout();
            return;
        }

        if (key == VK_TAB)
        {
            MoveFocus((GetKeyState(VK_SHIFT) & 0x8000) == 0);
            return;
        }

        if (key == VK_APPS || (key == VK_F10 && (GetKeyState(VK_SHIFT) & 0x8000) != 0))
        {
            PostMessageW(g.window, kDeferredMenuMessage, 0, 0);
            return;
        }

        if (key == VK_RETURN || key == VK_SPACE)
        {
            if (g.focusPart != PartSlider)
            {
                PerformAction(static_cast<Part>(g.focusPart));
            }
            return;
        }

        if (!g.hasHdr)
        {
            return;
        }

        if (g.focusPart == PartWarmth)
        {
            if (!g.eyeCare)
            {
                return;
            }

            switch (key)
            {
            case VK_LEFT:
            case VK_DOWN:
                SetEyeCareLevel(g.eyeCareLevel - ((GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1));
                return;
            case VK_RIGHT:
            case VK_UP:
                SetEyeCareLevel(g.eyeCareLevel + ((GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1));
                return;
            case VK_PRIOR:
                SetEyeCareLevel(g.eyeCareLevel + 10);
                return;
            case VK_NEXT:
                SetEyeCareLevel(g.eyeCareLevel - 10);
                return;
            case VK_HOME:
                SetEyeCareLevel(0);
                return;
            case VK_END:
                SetEyeCareLevel(100);
                return;
            default:
                return;
            }
        }

        if (g.focusPart != PartSlider)
        {
            return;
        }

        int delta = 0;
        switch (key)
        {
        case VK_LEFT:
        case VK_DOWN:
            delta = (GetKeyState(VK_SHIFT) & 0x8000) ? -10 : -1;
            break;
        case VK_RIGHT:
        case VK_UP:
            delta = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
            break;
        case VK_PRIOR:
            delta = 10;
            break;
        case VK_NEXT:
            delta = -10;
            break;
        case VK_HOME:
            SetInteractivePercent(0, true);
            return;
        case VK_END:
            SetInteractivePercent(100, true);
            return;
        default:
            return;
        }

        if (delta != 0)
        {
            SetInteractivePercent(g.percent + delta, true);
        }
    }


    void OnLeftButtonDown(POINT point)
    {
        SettleFlyoutEntrance();
        SetFocus(g.window);
        const Part part = HitTest(point);
        if (part == PartNone)
        {
            return;
        }

        g.keyboardFocusVisible = false;
        g.focusPart = part;
        if (part == PartSlider || part == PartWarmth)
        {
            g.dragging = true;
            g.dragPart = part;
            SetCapture(g.window);
            if (part == PartSlider)
            {
                SetSliderFromMouse(point.x);
            }
            else
            {
                SetWarmthFromMouse(point.x);
            }
        }
        else
        {
            PerformAction(part);
        }

        UpdatePartAnimations();
        InvalidateUi();
    }


    void OnLeftButtonUp()
    {
        if (!g.dragging)
        {
            return;
        }

        const int dragPart = g.dragPart;
        g.dragging = false;
        g.dragPart = PartNone;
        ReleaseCapture();

        if (dragPart == PartSlider)
        {
            // 渐变进行中由动画落定并提交精确目标；否则只在最终档位未排队时补写，
            // 避免与拖动中的实时写入重复触发白点重置。
            if (!g.brightnessFadeActive &&
                g.writerLastQueuedPercent != g.percent)
            {
                QueueBrightnessWrite(g.percent, InteractiveCommitFinalValue());
            }
        }
        else if (dragPart == PartWarmth)
        {
            // 色温拖动不写 SDR 白点：写入会重置显示器 Gamma，触发守护线程修复，
            // 正是松手后卡顿/闪烁的来源。这里只落定最后一次档位并保存设置。
            CommitPendingEyeCare();
        }

        UpdateTrayTooltip();
        UpdatePartAnimations();
        InvalidateUi();
    }


    void OnMouseWheel(int delta)
    {
        if (!g.hasHdr || delta == 0)
        {
            return;
        }

        int steps = delta / WHEEL_DELTA;
        if (steps == 0)
        {
            steps = delta > 0 ? 1 : -1;
        }
        const bool fine = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

        // 悬停在暖色滑条上时，滚轮调暖色而不是亮度。
        POINT cursor{};
        if (g.eyeCare && GetCursorPos(&cursor))
        {
            ScreenToClient(g.window, &cursor);
            if (HitTest(cursor) == PartWarmth)
            {
                SetEyeCareLevel(g.eyeCareLevel + (fine ? 1 : 5) * steps);
                return;
            }
        }

        const int step = (fine ? 1 : kWheelStep) * steps;
        SetInteractivePercent(g.percent + step, true);
    }


    LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_NCCALCSIZE:
            if (wParam)
            {
                return 0;
            }
            break;

        case WM_NCHITTEST:
            return HTCLIENT;

        case WM_NCACTIVATE:
            return TRUE;

        case WM_NCPAINT:
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
        {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(window, &paint);
            EnsureBackBuffer(dc);
            if (g.bufferDc)
            {
                // 缩放动画只改窗口尺寸，画面内容没变；重画一次几百 KB 的
                // 双份 UI（live 亚克力还要合成）纯属浪费，直接复用后缓冲。
                const bool live =
                    g.liveAcrylic &&
                    EnsurePaintBuffer(dc) &&
                    EnsureMaskBuffer(dc) &&
                    g.paintBits &&
                    g.maskBits;
                if (g.sceneDirty || (g.transparencyOnlyDirty && !(live && g.layersValid)))
                {
                    if (live)
                    {
                        const size_t bytes =
                            static_cast<size_t>((g.bufferWidth * 3 + 3) & ~3) * g.bufferHeight;
                        std::memset(g.paintBits, 0, bytes);
                        std::memset(g.maskBits, 0, bytes);
                        DrawUi(g.paintDc, false);
                        DrawUi(g.maskDc, true);
                        CompositeLiveSurface(g.paintBits, g.maskBits, g.bufferBits, g.bufferWidth, g.bufferHeight);
                    }
                    else
                    {
                        if (g.liveAcrylic)
                        {
                            g.liveAcrylic = false;
                            ApplyAcrylicEffect(false);
                        }
                        DrawUi(g.bufferDc, false);
                        MakeSurfaceOpaque();
                    }
                    g.layersValid = live;
                    g.sceneDirty = false;
                    g.transparencyOnlyDirty = false;
                }
                else if (g.transparencyOnlyDirty)
                {
                    // 只有透明度变化：复用已经渲染好的 paint/mask 图层，仅按新 alpha 重新合成。
                    CompositeLiveSurface(
                        g.paintBits, g.maskBits, g.bufferBits, g.bufferWidth, g.bufferHeight);
                    g.transparencyOnlyDirty = false;
                }
                RECT client{};
                GetClientRect(window, &client);
                const int clientWidth = client.right - client.left;
                const int clientHeight = client.bottom - client.top;
                if (clientWidth == g.bufferWidth && clientHeight == g.bufferHeight)
                {
                    BitBlt(dc, 0, 0, g.bufferWidth, g.bufferHeight, g.bufferDc, 0, 0, SRCCOPY);
                }
                else if (clientWidth > 0 && clientHeight > 0 && EnsurePresentBuffer(dc))
                {
                    // 按面积加权重采样到当前窗口尺寸（颜色与 alpha 一起），再 1:1 贴到窗口。
                    ScaleSurfaceToPresent(clientWidth, clientHeight);
                    BitBlt(dc, 0, 0, clientWidth, clientHeight, g.presentDc, 0, 0, SRCCOPY);
                }
            }
            EndPaint(window, &paint);
            return 0;
        }

        case WM_SIZE:
            // 渲染面尺寸固定，窗口尺寸变化（缩放动画）不需要重建缓冲。
            InvalidateRect(window, nullptr, FALSE);
            return 0;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE)
            {
                StartHideTimer();
            }
            else
            {
                KillTimer(window, kHideTimerId);
                CancelFlyoutClose();
            }
            UpdatePartAnimations();
            return 0;

        case WM_HOTKEY:
            OnHotkey(static_cast<int>(wParam));
            return 0;

        case WM_TIMER:
            if (wParam == kHideTimerId)
            {
                KillTimer(window, kHideTimerId);
                PostHideIfInactive();
            }
            else if (wParam == kEyeCareRefreshTimerId)
            {
                KillTimer(window, kEyeCareRefreshTimerId);
                // 自启可能早于显示驱动/色彩配置就绪，稍后再写一次，防止暖色被重置。
                if (g.eyeCare)
                {
                    ApplyEyeCareRamp();
                }
            }
            else if (wParam == kProfileApplyTimerId)
            {
                KillTimer(window, kProfileApplyTimerId);
                // 显示器断电后会重置 DDC 设置，开机/重新连接后把用户配置写回去。
                g.ddcService.ApplySavedProfiles();
            }
            else if (wParam == kTooltipTimerId)
            {
                KillTimer(window, kTooltipTimerId);
                FlushTrayTooltip();
            }
            else if (wParam == kTrayPromoteTimerId)
            {
                KillTimer(window, kTrayPromoteTimerId);
                if (PromoteTrayIconInRegistry())
                {
                    // 重新注册一次，让 shell 按 IsPromoted 把图标放到任务栏托盘。
                    g.notifyData.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
                    Shell_NotifyIconW(NIM_DELETE, &g.notifyData);
                    if (Shell_NotifyIconW(NIM_ADD, &g.notifyData))
                    {
                        g.notifyData.uVersion = NOTIFYICON_VERSION_4;
                        Shell_NotifyIconW(NIM_SETVERSION, &g.notifyData);
                    }
                    g.promoteTrayOnStart = false;
                }
                else if (g.promoteTrayOnStart && ++g.trayPromoteAttempts < 4)
                {
                    SetTimer(window, kTrayPromoteTimerId, 400, nullptr);
                }
                else
                {
                    g.promoteTrayOnStart = false;
                }
            }
            return 0;

        case kEyeCareFadeFrameMessage:
            g.eyeFadeFramePosted.store(false);
            if (static_cast<unsigned>(wParam) == g.eyeFadeGeneration.load() &&
                g.eyeCareFading)
            {
                ApplyEyeCareRamp(static_cast<float>(g.eyeFadeLevel10.load()) / 10.0f);
            }
            return 0;

        case kEyeCareFadeDoneMessage:
            if (static_cast<unsigned>(wParam) == g.eyeFadeGeneration.load())
            {
                g.eyeCareFading = false;
                ApplyEyeCareRamp(static_cast<float>(g.eyeFadeLevel10.load()) / 10.0f);
            }
            return 0;

        case kUiFrameMessage:
            g.uiFramePosted.store(false);
            StepUiAnimations();
            return 0;

        case kAnimFrameMessage:
            g.animFramePosted.store(false);
            if (static_cast<unsigned>(wParam) == g.animGeneration.load())
            {
                ApplyFlyoutFrame(g.animTarget, g.animLatestOffset.load());
            }
            return 0;

        case kAnimDoneMessage:
            if (static_cast<unsigned>(wParam) == g.animGeneration.load())
            {
                g.animating = false;
                if (!g.animatingIn)
                {
                    g.closing = false;
                    HideFlyoutImmediate();
                }
            }
            return 0;

        case WM_MOUSEMOVE:
            OnMouseMove(POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
            return 0;

        case WM_MOUSELEAVE:
            g.trackingMouse = false;
            if (!g.dragging && g.hoverPart != PartNone)
            {
                g.hoverPart = PartNone;
                UpdatePartAnimations();
                InvalidateUi();
            }
            return 0;

        case WM_RBUTTONUP:
            // 延后一拍再弹菜单：避免在按键处理里直接进入模态消息循环，
            // 也避免残留的右键状态影响菜单的激活。
            PostMessageW(window, kDeferredMenuMessage, 1, 0);
            return 0;

        case kDeferredMenuMessage:
            ShowMainMenu(wParam != 0);
            return 0;

        case WM_LBUTTONDOWN:
            OnLeftButtonDown(POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
            return 0;

        case WM_LBUTTONUP:
            OnLeftButtonUp();
            return 0;

        case WM_MOUSEWHEEL:
            OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam));
            return 0;

        case WM_SETCURSOR:
        {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(window, &point);
            const Part part = HitTest(point);
            LPCWSTR cursorName = IDC_ARROW;
            if (part == PartDisplay || part == PartSync || part == PartEye ||
                part == PartEmptySettings)
            {
                cursorName = IDC_HAND;
            }
            SetCursor(LoadCursorW(nullptr, cursorName));
            return TRUE;
        }

        case WM_KEYDOWN:
            OnKeyDown(wParam);
            return 0;

        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTTAB | DLGC_WANTCHARS;

        // 系统强调色变化时即时重新匹配（DWM 着色变化与设置变更走同一处理）。
        case WM_DWMCOLORIZATIONCOLORCHANGED:
        case WM_SETTINGCHANGE:
        {
            const bool oldLightTaskbar = g.lightTaskbar;
            const bool wasLive = g.liveAcrylic;
            // 灰阶底色固定，只重新读取系统强调色与任务栏明暗。
            LoadTheme();
            ApplyWindowAttributes();
            if (wasLive != g.liveAcrylic)
            {
                DestroyMaskBuffer();
                DestroyBackdrop();
                g.backdropReady = false;
            }
            if (oldLightTaskbar != g.lightTaskbar)
            {
                RefreshTrayTheme();
            }
            if (monitorPanel.window)
            {
                ApplyMonitorWindowAttributes();
                if (monitorPanel.shown)
                {
                    monitorPanel.liveAcrylic =
                        ApplyAcrylicEffect(true, monitorPanel.window);
                    monitorPanel.sceneDirty = true;
                    InvalidateRect(monitorPanel.window, nullptr, FALSE);
                }
            }
            InvalidateUi();
            return 0;
        }

        case WM_DWMCOMPOSITIONCHANGED:
            ApplyWindowAttributes();
            InvalidateUi();
            return 0;

        case WM_DISPLAYCHANGE:
            CloseMonitorPanel();
            g.ddcService.InvalidateSession();
            g.brightnessFadeActive = false;
            SetTimer(g.window, kProfileApplyTimerId, 3000, nullptr);
            RefreshDisplays();
            RefreshGammaDevices();
            if (g.eyeCare)
            {
                CancelEyeCareFade();
                ApplyEyeCareRamp();
            }
            if (g.isOpen)
            {
                InvalidateUi();
            }
            return 0;

        case WM_DPICHANGED:
            g.dpi = HIWORD(wParam);
            DestroyFonts();
            DestroyBackBuffer();
            RefreshTrayTheme();
            if (g.isOpen)
            {
                ShowFlyout();
            }
            return 0;

        case WM_CLOSE:
            if (g.exitRequested)
            {
                return DefWindowProcW(window, message, wParam, lParam);
            }
            HideFlyout();
            return 0;

        case WM_ENDSESSION:
            if (wParam)
            {
                ExitApplication();
            }
            return 0;

        case WM_DESTROY:
            RemoveTrayIcon();
            // 不还原 Gamma：护眼效果在退出后保持，下次启动直接沿用。
            if (monitorPanel.window)
            {
                DestroyWindow(monitorPanel.window);
                monitorPanel.window = nullptr;
            }
            DestroyMonitorBuffers();
            DestroyMonitorFonts();
            if (menu.window)
            {
                menu.sliding = false;
                DestroyWindow(menu.window);
                menu.window = nullptr;
            }
            DestroyMenuBuffers();
            DestroyMenuFonts();
            DestroyFonts();
            DestroyBackBuffer();
            DestroyBackdrop();
            PostQuitMessage(0);
            return 0;

        default:
            break;
        }

        if (message == g.taskbarCreatedMessage && g.taskbarCreatedMessage != 0)
        {
            g.trayAdded = false;
            AddTrayIcon();
            return 0;
        }

        if (message == kTrayMessage)
        {
            OnTrayMessage(lParam);
            return 0;
        }

        if (message == kWriteResultMessage)
        {
            const bool failed = wParam == 0;
            const int percent = static_cast<int>(lParam);
            if (g.hasHdr && percent == g.percent && failed != g.settingError)
            {
                g.settingError = failed;
                if (failed)
                {
                    ShowSettingToast();
                }
                InvalidateUi();
            }
            if (!g.isOpen)
            {
                SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
            }
            return 0;
        }

        if (message == kMonitorDdcResultMessage)
        {
            DdcResult result;
            while (g.ddcService.TakeResult(result))
            {
                ApplyDdcResult(result);
            }
            return 0;
        }

        if (message == kShowMessage)
        {
            ShowFlyout();
            return 0;
        }

        return DefWindowProcW(window, message, wParam, lParam);
    }
}

// 自绘弹出菜单。
#include "app_internal.h"

namespace sdr::app
{

    // 面板背景：0 深色 / 1 浅色 / 2 跟随系统。
    bool IsToneMenuId(int id)
    {
        return id == kMenuToneAuto || id == kMenuToneDark || id == kMenuToneLight;
    }


    int ToneForMenuId(int id)
    {
        if (id == kMenuToneDark)
        {
            return 0;
        }
        if (id == kMenuToneLight)
        {
            return 1;
        }
        return 2;
    }


    // ---------------------------------------------------------------------
    // 自绘弹出菜单：与主面板共用配色、字体和亚克力合成管线
    // ---------------------------------------------------------------------

    int MenuDpi(int dip)
    {
        return MulDiv(dip, menu.dpi > 0 ? menu.dpi : 96, 96);
    }


    // 拖动透明度时每个像素都改一次 DWM 亚克力参数，调用过密会造成闪烁；
    // 这里限制到约 20Hz，松手时再强制应用最终值。
    void UpdateAcrylicForTransparency(bool force)
    {
        (void)force;
        // 透明度现在完全由内容层 alpha 决定，DWM 亚克力染色是固定值，不再需要重复调用
        // SetWindowCompositionAttribute（调用过密会触发合成重置、造成主面板反馈延迟）。
        // 这里只登记一次同步重绘请求，由统一 UI 帧驱动在同一帧重绘所有可见界面。
        g.transparencyRepaintPending = true;
        KickUiAnimations();
    }


    void SaveTransparency()
    {
        WriteDword(
            L"Software\\SdrBrightnessTray",
            L"Transparency",
            static_cast<DWORD>(std::clamp(g.transparency, 0, 100)));
        UpdateAcrylicForTransparency(true);
    }


    void SetTransparency(int percent, bool persist)
    {
        percent = std::clamp(percent, 0, 100);
        g.transparencyVisual = static_cast<float>(percent);
        if (percent == g.transparency)
        {
            if (persist)
            {
                SaveTransparency();
            }
            return;
        }

        g.transparency = percent;
        if (menu.shown)
        {
            if (menu.sliderIndex >= 0 &&
                menu.sliderIndex < static_cast<int>(menu.items.size()))
            {
                menu.items[menu.sliderIndex].sliderValue = percent;
            }
        }

        if (persist)
        {
            SaveTransparency();
        }
        else
        {
            UpdateAcrylicForTransparency(false);
        }
    }


    // 透明度拖动：圆球按连续浮点进度定位（与亮度/色温滑块一致），
    // 整数百分比仅用于实际透明度与读数，避免 2px 一档的阶梯顿挫。
    void SetTransparencyFromMouse(int mouseX)
    {
        const int width = menu.sliderTrack.right - menu.sliderTrack.left;
        if (width <= 0)
        {
            return;
        }
        const int x = std::clamp(
            mouseX,
            static_cast<int>(menu.sliderTrack.left),
            static_cast<int>(menu.sliderTrack.right));
        const float visual = std::clamp(
            static_cast<float>(x - menu.sliderTrack.left) * 100.0f /
                static_cast<float>(width),
            0.0f,
            100.0f);
        if (visual == g.transparencyVisual)
        {
            return;
        }
        g.transparencyVisual = visual;

        const int percent = std::clamp(
            static_cast<int>(std::lround(visual)), 0, 100);
        if (percent != g.transparency)
        {
            g.transparency = percent;
            if (menu.shown && menu.sliderIndex >= 0 &&
                menu.sliderIndex < static_cast<int>(menu.items.size()))
            {
                menu.items[menu.sliderIndex].sliderValue = percent;
            }
        }
        // 即使整数档位未变也要请求下一帧重绘圆球位置。
        UpdateAcrylicForTransparency(false);
    }


    void SetPanelTone(int tone)
    {
        tone = std::clamp(tone, 0, 2);
        if (tone == g.panelTone)
        {
            return;
        }

        g.panelTone = tone;
        WriteDword(
            L"Software\\SdrBrightnessTray",
            L"PanelTone",
            static_cast<DWORD>(tone));
        LoadTheme();
        ApplyWindowAttributes();

        if (g.isOpen)
        {
            g.sceneDirty = true;
            InvalidateRect(g.window, nullptr, FALSE);
        }
        if (menu.shown)
        {
            ApplyMenuWindowAttributes();
            menu.liveAcrylic = ApplyAcrylicEffect(true, menu.window);
            menu.sceneDirty = true;
            InvalidateRect(menu.window, nullptr, FALSE);
        }
        if (monitorPanel.window && monitorPanel.shown)
        {
            ApplyMonitorWindowAttributes();
            monitorPanel.liveAcrylic = ApplyAcrylicEffect(true, monitorPanel.window);
            monitorPanel.sceneDirty = true;
            InvalidateRect(monitorPanel.window, nullptr, FALSE);
        }
    }


    int MenuSliderValueFromX(int x)
    {
        const int width = menu.sliderTrack.right - menu.sliderTrack.left;
        if (width <= 0)
        {
            return g.transparency;
        }
        const int clamped = std::clamp(
            x,
            static_cast<int>(menu.sliderTrack.left),
            static_cast<int>(menu.sliderTrack.right));
        const float visual =
            static_cast<float>(clamped - static_cast<int>(menu.sliderTrack.left)) *
            100.0f / static_cast<float>(width);
        return std::clamp(
            static_cast<int>(std::lround(std::clamp(visual, 0.0f, 100.0f))),
            0,
            100);
    }


    void DestroyMenuLayers()
    {
        menu.layersValid = false;
        menu.transparencyOnlyDirty = false;
        if (menu.paintDc)
        {
            if (menu.oldPaintBitmap)
            {
                SelectObject(menu.paintDc, menu.oldPaintBitmap);
                menu.oldPaintBitmap = nullptr;
            }
            DeleteDC(menu.paintDc);
            menu.paintDc = nullptr;
        }
        if (menu.paintBitmap)
        {
            DeleteObject(menu.paintBitmap);
            menu.paintBitmap = nullptr;
        }
        menu.paintBits = nullptr;

        if (menu.maskDc)
        {
            if (menu.oldMaskBitmap)
            {
                SelectObject(menu.maskDc, menu.oldMaskBitmap);
                menu.oldMaskBitmap = nullptr;
            }
            DeleteDC(menu.maskDc);
            menu.maskDc = nullptr;
        }
        if (menu.maskBitmap)
        {
            DeleteObject(menu.maskBitmap);
            menu.maskBitmap = nullptr;
        }
        menu.maskBits = nullptr;
    }


    void DestroyMenuBuffers()
    {
        menu.layersValid = false;
        menu.transparencyOnlyDirty = false;
        if (menu.bufferDc)
        {
            if (menu.oldBufferBitmap)
            {
                SelectObject(menu.bufferDc, menu.oldBufferBitmap);
                menu.oldBufferBitmap = nullptr;
            }
            DeleteDC(menu.bufferDc);
            menu.bufferDc = nullptr;
        }
        if (menu.bufferBitmap)
        {
            DeleteObject(menu.bufferBitmap);
            menu.bufferBitmap = nullptr;
        }
        menu.bufferBits = nullptr;
        menu.bufferWidth = 0;
        menu.bufferHeight = 0;
        DestroyMenuLayers();
    }


    void DestroyMenuFonts()
    {
        ReleaseDWriteFormats();

        HFONT* fonts[] = {&menu.fonts.body, &menu.fonts.caption, &menu.fonts.icon};
        for (HFONT* font : fonts)
        {
            if (*font)
            {
                DeleteObject(*font);
                *font = nullptr;
            }
        }

        Gdiplus::Font** gdiFonts[] = {
            &menu.fonts.gdipBody,
            &menu.fonts.gdipCaption,
            &menu.fonts.gdipIcon};
        for (Gdiplus::Font** font : gdiFonts)
        {
            delete *font;
            *font = nullptr;
        }

        menu.fonts.dpi = 0;
    }


    void EnsureMenuFonts(int dpi)
    {
        if (menu.fonts.dpi == dpi &&
            menu.fonts.body && menu.fonts.caption && menu.fonts.icon)
        {
            return;
        }

        DestroyMenuFonts();
        menu.fonts.dpi = dpi;

        const wchar_t* uiFace = PickFace(
            {L"Microsoft YaHei UI", L"Microsoft YaHei"}, L"Microsoft YaHei UI");
        const wchar_t* iconFace = PickFace(
            {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}, L"Segoe MDL2 Assets");

        menu.fonts.body = CreateUiFont(14, FW_NORMAL, uiFace, dpi);
        menu.fonts.caption = CreateUiFont(12, FW_NORMAL, uiFace, dpi);
        menu.fonts.icon = CreateUiFont(14, FW_NORMAL, iconFace, dpi);
        menu.fonts.gdipBody = CreateGdiplusFont(menu.fonts.body);
        menu.fonts.gdipCaption = CreateGdiplusFont(menu.fonts.caption);
        menu.fonts.gdipIcon = CreateGdiplusFont(menu.fonts.icon);
    }


    void EnsureMenuBuffers(HDC referenceDc)
    {
        const int width = menu.width;
        const int height = menu.height;
        if (width <= 0 || height <= 0)
        {
            return;
        }
        if (menu.bufferDc && menu.bufferBitmap && menu.bufferBits &&
            menu.bufferWidth == width && menu.bufferHeight == height)
        {
            return;
        }

        DestroyMenuBuffers();

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        menu.bufferDc = CreateCompatibleDC(referenceDc);
        menu.bufferBitmap = CreateDIBSection(
            referenceDc, &info, DIB_RGB_COLORS, &menu.bufferBits, nullptr, 0);
        if (!menu.bufferDc || !menu.bufferBitmap || !menu.bufferBits)
        {
            DestroyMenuBuffers();
            return;
        }
        menu.oldBufferBitmap = SelectObject(menu.bufferDc, menu.bufferBitmap);
        menu.bufferWidth = width;
        menu.bufferHeight = height;
        menu.sceneDirty = true;

        if (!menu.liveAcrylic)
        {
            return;
        }

        BITMAPINFO layer{};
        layer.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        layer.bmiHeader.biWidth = width;
        layer.bmiHeader.biHeight = -height;
        layer.bmiHeader.biPlanes = 1;
        layer.bmiHeader.biBitCount = 24;
        layer.bmiHeader.biCompression = BI_RGB;

        menu.paintDc = CreateCompatibleDC(referenceDc);
        menu.paintBitmap = CreateDIBSection(
            referenceDc, &layer, DIB_RGB_COLORS, &menu.paintBits, nullptr, 0);
        menu.maskDc = CreateCompatibleDC(referenceDc);
        menu.maskBitmap = CreateDIBSection(
            referenceDc, &layer, DIB_RGB_COLORS, &menu.maskBits, nullptr, 0);
        if (!menu.paintDc || !menu.paintBitmap || !menu.paintBits ||
            !menu.maskDc || !menu.maskBitmap || !menu.maskBits)
        {
            menu.liveAcrylic = false;
            DestroyMenuLayers();
            return;
        }

        menu.oldPaintBitmap = SelectObject(menu.paintDc, menu.paintBitmap);
        menu.oldMaskBitmap = SelectObject(menu.maskDc, menu.maskBitmap);
    }


    void MeasureMenu(HDC dc)
    {
        const int padX = MenuDpi(kMenuPadXDip);
        const int iconColumn = MenuDpi(kMenuIconColumnDip);
        const int itemHeight = MenuDpi(kMenuItemHeightDip);
        const int infoHeight = MenuDpi(kMenuInfoHeightDip);
        const int separatorHeight = MenuDpi(kMenuSeparatorHeightDip);
        const int rightPad = MenuDpi(18);

        int contentWidth = 0;
        int totalHeight = MenuDpi(kMenuPadYDip) * 2;
        menu.rows.clear();
        menu.rows.reserve(menu.items.size());

        for (const MenuItem& item : menu.items)
        {
            int height = itemHeight;
            if (item.kind == MenuItem::Kind::Separator)
            {
                height = separatorHeight;
            }
            else if (item.kind == MenuItem::Kind::Info)
            {
                height = infoHeight;
                contentWidth = std::max(
                    contentWidth,
                    TextWidth(dc, menu.fonts.caption, item.text.c_str()) + iconColumn);
            }
            else if (item.kind == MenuItem::Kind::Slider)
            {
                height = MenuDpi(48);
                contentWidth = std::max(
                    contentWidth,
                    TextWidth(dc, menu.fonts.body, item.text.c_str()) + iconColumn + MenuDpi(96));
            }
            else
            {
                contentWidth = std::max(
                    contentWidth,
                    TextWidth(dc, menu.fonts.body, item.text.c_str()) + iconColumn);
            }

            menu.rows.push_back(RECT{0, totalHeight, 0, totalHeight + height});
            totalHeight += height;
        }

        const int width = std::max(padX * 2 + contentWidth + rightPad, MenuDpi(216));
        menu.width = width;
        menu.height = totalHeight;
        menu.padX = padX;
        menu.iconX = padX + MenuDpi(2);
        menu.textX = padX + iconColumn;
        for (RECT& row : menu.rows)
        {
            row.right = width;
        }

        menu.sliderIndex = -1;
        for (size_t i = 0; i < menu.items.size(); ++i)
        {
            if (menu.items[i].kind != MenuItem::Kind::Slider)
            {
                continue;
            }

            const RECT row = menu.rows[i];
            menu.sliderIndex = static_cast<int>(i);
            menu.sliderTrack = RECT{
                menu.textX,
                row.top + MenuDpi(31),
                width - menu.padX - MenuDpi(4),
                row.top + MenuDpi(34)};
            menu.sliderHit = RECT{
                menu.textX - MenuDpi(6),
                row.top + MenuDpi(22),
                width - menu.padX,
                row.top + MenuDpi(44)};
            break;
        }
    }


    void DrawMenuSliderRow(HDC dc, size_t index, bool maskMode)
    {
        const MenuItem& item = menu.items[index];
        const RECT row = menu.rows[index];
        const int width = menu.width;

        RECT labelRect{
            menu.textX,
            row.top + MenuDpi(2),
            width - menu.padX - MenuDpi(4),
            row.top + MenuDpi(22)};
        DrawTextCore(
            dc,
            labelRect,
            menu.fonts.body,
            menu.fonts.gdipBody,
            UiColor(g.textPrimary, maskMode),
            item.text.c_str(),
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        wchar_t valueText[16]{};
        swprintf_s(valueText, L"%d%%", std::clamp(item.sliderValue, 0, 100));
        RECT valueRect = labelRect;
        DrawTextCore(
            dc,
            valueRect,
            menu.fonts.body,
            menu.fonts.gdipBody,
            UiColor(g.textSecondary, maskMode),
            valueText,
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        RoundFill(
            dc,
            menu.sliderTrack,
            MenuDpi(2),
            UiColor(g.sliderTrack, maskMode),
            UiColor(g.sliderTrack, maskMode));

        const int trackWidth = menu.sliderTrack.right - menu.sliderTrack.left;
        const float visual = std::clamp(g.transparencyVisual, 0.0f, 100.0f);
        const int thumbX = menu.sliderTrack.left +
            static_cast<int>(std::lround(trackWidth * visual / 100.0));
        const int centerY = (menu.sliderTrack.top + menu.sliderTrack.bottom) / 2;

        if (visual > 0.0f)
        {
            const int saved = SaveDC(dc);
            IntersectClipRect(
                dc,
                menu.sliderTrack.left - MenuDpi(4),
                menu.sliderTrack.top - MenuDpi(4),
                thumbX,
                menu.sliderTrack.bottom + MenuDpi(4));
            RoundFill(
                dc,
                menu.sliderTrack,
                MenuDpi(2),
                UiColor(g.accentSoft, maskMode),
                UiColor(g.accentSoft, maskMode));
            RestoreDC(dc, saved);
        }

        const bool active = menu.draggingSlider ||
                            menu.hover == static_cast<int>(index);
        const int thumbRadius = active ? MenuDpi(6) : MenuDpi(5);
        // 圆球纯强调色单色，与填充轨形成对比。
        CircleFill(dc, thumbX, centerY, thumbRadius, UiColor(g.accent, maskMode));
    }


    void DrawMenu(HDC dc, bool maskMode)
    {
        g.textMaskMode = maskMode;
        g.textCmds.clear();
        const int width = menu.width;
        const int height = menu.height;
        if (width <= 0 || height <= 0)
        {
            return;
        }

        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
        const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
        SetBkMode(dc, TRANSPARENT);

        // 没有实时亚克力时退回不透明surface渐变，避免出现系统原生菜单的灰底。
        if (!maskMode && !menu.liveAcrylic)
        {
            constexpr int gradientBands = 28;
            for (int i = 0; i < gradientBands; ++i)
            {
                RECT band{0, height * i / gradientBands, width, height * (i + 1) / gradientBands};
                FillSolid(
                    dc,
                    band,
                    BlendColor(g.surfaceTop, g.surfaceBottom, i * 100 / (gradientBands - 1)));
            }
        }

        RECT highlight{0, 1, width, 2};
        FillSolid(dc, highlight, UiColor(g.surfaceHighlight, maskMode));
        RoundStroke(dc, RECT{0, 0, width, height}, MenuDpi(8), UiColor(g.border, maskMode));

        for (size_t i = 0; i < menu.items.size(); ++i)
        {
            const MenuItem& item = menu.items[i];
            const RECT row = menu.rows[i];

            if (item.kind == MenuItem::Kind::Separator)
            {
                const int y = (row.top + row.bottom) / 2;
                RECT line{menu.padX + MenuDpi(10), y, width - menu.padX - MenuDpi(10), y + 1};
                FillSolid(dc, line, UiColor(g.border, maskMode));
                continue;
            }

            if (item.kind == MenuItem::Kind::Info)
            {
                RECT textRect{
                    menu.textX,
                    row.top,
                    width - menu.padX - MenuDpi(4),
                    row.bottom};
                DrawTextCore(
                    dc,
                    textRect,
                    menu.fonts.caption,
                    menu.fonts.gdipCaption,
                    UiColor(g.textTertiary, maskMode),
                    item.text.c_str(),
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                continue;
            }

            if (item.kind == MenuItem::Kind::Slider)
            {
                DrawMenuSliderRow(dc, i, maskMode);
                continue;
            }

            const bool hot = item.enabled &&
                             (menu.hover == static_cast<int>(i) ||
                              menu.pressed == static_cast<int>(i));
            if (hot)
            {
                RECT hoverRect = row;
                hoverRect.left += menu.padX;
                hoverRect.right -= menu.padX;
                hoverRect.top += MenuDpi(1);
                hoverRect.bottom -= MenuDpi(1);
                const COLORREF fill = menu.pressed == static_cast<int>(i)
                    ? BlendColor(g.hoverBackground, g.accent, 12)
                    : g.hoverBackground;
                RoundFill(
                    dc,
                    hoverRect,
                    MenuDpi(4),
                    UiColor(fill, maskMode),
                    UiColor(fill, maskMode));
            }

            RECT iconRect{
                menu.iconX,
                row.top,
                menu.iconX + MenuDpi(24),
                row.bottom};
            if (item.checked)
            {
                DrawTextCore(
                    dc,
                    iconRect,
                    menu.fonts.icon,
                    menu.fonts.gdipIcon,
                    UiColor(g.accent, maskMode),
                    L"\xE73E",
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            else if (item.glyph)
            {
                DrawTextCore(
                    dc,
                    iconRect,
                    menu.fonts.icon,
                    menu.fonts.gdipIcon,
                    UiColor(item.enabled ? g.textSecondary : g.textTertiary, maskMode),
                    item.glyph,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            RECT textRect{
                menu.textX,
                row.top,
                width - menu.padX - MenuDpi(6),
                row.bottom};
            DrawTextCore(
                dc,
                textRect,
                menu.fonts.body,
                menu.fonts.gdipBody,
                UiColor(item.enabled ? g.textPrimary : g.textTertiary, maskMode),
                item.text.c_str(),
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }

        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        FlushMenuText(dc, width, height, maskMode);
    }


    // 透明度拖动快速路径：菜单若只有滑块值变化，只补画滑块行并重新合成，避免整张菜单重绘文字。
    void PatchMenuTransparencySlider()
    {
        if (!menu.liveAcrylic || !menu.paintBits || !menu.maskBits ||
            menu.paintDc == nullptr || menu.maskDc == nullptr ||
            menu.sliderIndex < 0 ||
            menu.sliderIndex >= static_cast<int>(menu.rows.size()) ||
            menu.sliderIndex >= static_cast<int>(menu.items.size()))
        {
            return;
        }

        const int width = menu.bufferWidth;
        const int height = menu.bufferHeight;
        const int stride = (width * 3 + 3) & ~3;
        const RECT row = menu.rows[menu.sliderIndex];
        const int top = std::clamp<int>(row.top, 0, height);
        const int bottom = std::clamp<int>(row.bottom, 0, height);
        const int insetPx = MenuDpi(1);
        const int clearLeftBytes = insetPx * 3;
        const int clearBytes = std::max(0, (width - insetPx * 2) * 3);
        if (clearBytes > 0)
        {
            for (int y = top; y < bottom; ++y)
            {
                std::memset(
                    static_cast<BYTE*>(menu.paintBits) + static_cast<size_t>(y) * stride + clearLeftBytes,
                    0,
                    static_cast<size_t>(clearBytes));
                std::memset(
                    static_cast<BYTE*>(menu.maskBits) + static_cast<size_t>(y) * stride + clearLeftBytes,
                    0,
                    static_cast<size_t>(clearBytes));
            }
        }

        auto drawPass = [&](HDC dc, bool maskMode)
        {
            g.textMaskMode = maskMode;
            g.textCmds.clear();
            const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
            const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
            SetBkMode(dc, TRANSPARENT);
            DrawMenuSliderRow(dc, static_cast<size_t>(menu.sliderIndex), maskMode);
            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            FlushMenuText(dc, width, height, maskMode);
        };
        drawPass(menu.paintDc, false);
        drawPass(menu.maskDc, true);
    }


    void MakeMenuOpaque()
    {
        if (!menu.bufferBits || menu.bufferWidth <= 0 || menu.bufferHeight <= 0)
        {
            return;
        }
        auto* pixels = static_cast<BYTE*>(menu.bufferBits);
        const int count = menu.bufferWidth * menu.bufferHeight;
        for (int i = 0; i < count; ++i)
        {
            pixels[i * 4 + 3] = 255;
        }
    }


    int MenuHitTest(POINT point)
    {
        for (size_t i = 0; i < menu.rows.size(); ++i)
        {
            if (PtInRect(&menu.rows[i], point))
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }


    int MenuNextAction(int from, int direction)
    {
        const int count = static_cast<int>(menu.items.size());
        if (count == 0 || direction == 0)
        {
            return -1;
        }

        int index = from;
        for (int step = 0; step < count; ++step)
        {
            index += direction;
            if (index < 0)
            {
                index = count - 1;
            }
            else if (index >= count)
            {
                index = 0;
            }

            const MenuItem& item = menu.items[index];
            if ((item.kind == MenuItem::Kind::Action ||
                 item.kind == MenuItem::Kind::Slider) &&
                item.enabled)
            {
                return index;
            }
        }
        return -1;
    }


    void CloseCustomMenu(int result, bool dismissedByFocusLoss)
    {
        if (!menu.shown)
        {
            return;
        }
        if (menu.draggingSlider)
        {
            ReleaseCapture();
            menu.draggingSlider = false;
            SaveTransparency();
        }
        if (dismissedByFocusLoss)
        {
            // 点托盘图标会先让菜单失活；紧接着的托盘右键消息不该把菜单又打开。
            g.lastMenuDismiss = GetTickCount64();
        }
        menu.shown = false;
        menu.result = result;
        menu.sliding = false;

        // 和主面板一致：先沿出场方向滑出，再隐藏，避免“啪”地消失。
        if (SystemAnimationsEnabled() && menu.slideFrom != 0 &&
            menu.target.right > menu.target.left)
        {
            LARGE_INTEGER frequency{};
            LARGE_INTEGER started{};
            QueryPerformanceFrequency(&frequency);
            QueryPerformanceCounter(&started);
            for (;;)
            {
                LARGE_INTEGER now{};
                QueryPerformanceCounter(&now);
                const double elapsedMs =
                    static_cast<double>(now.QuadPart - started.QuadPart) * 1000.0 /
                    static_cast<double>(frequency.QuadPart);
                const double t = std::min(1.0, elapsedMs / kMenuSlideMs);
                const double eased = static_cast<double>(EaseExit(static_cast<float>(t)));
                const int offset = static_cast<int>(std::lround(menu.slideFrom * eased));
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
                    break;
                }
                DwmFlush();
            }
        }

        ShowWindow(menu.window, SW_HIDE);
    }


    void HandleMenuKey(WPARAM key)
    {
        if ((key == VK_LEFT || key == VK_RIGHT) &&
            menu.sliderIndex >= 0 && menu.hover == menu.sliderIndex)
        {
            const int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
            SetTransparency(g.transparency + (key == VK_RIGHT ? step : -step), true);
            return;
        }

        if (key == VK_ESCAPE || key == VK_LEFT)
        {
            CloseCustomMenu(0);
            return;
        }

        if (key == VK_UP || key == VK_DOWN)
        {
            const int next = MenuNextAction(menu.hover, key == VK_DOWN ? 1 : -1);
            if (next >= 0)
            {
                menu.hover = next;
                menu.sceneDirty = true;
                InvalidateRect(menu.window, nullptr, FALSE);
            }
            return;
        }

        if (key == VK_HOME || key == VK_END)
        {
            const int next = MenuNextAction(
                key == VK_HOME ? static_cast<int>(menu.items.size()) : -1,
                key == VK_HOME ? 1 : -1);
            if (next >= 0)
            {
                menu.hover = next;
                menu.sceneDirty = true;
                InvalidateRect(menu.window, nullptr, FALSE);
            }
            return;
        }

        if ((key == VK_RETURN || key == VK_SPACE) &&
            menu.hover >= 0 &&
            menu.hover < static_cast<int>(menu.items.size()))
        {
            const MenuItem& item = menu.items[menu.hover];
            if (item.kind == MenuItem::Kind::Action && item.enabled)
            {
                CloseCustomMenu(item.id);
            }
        }
    }


    LRESULT CALLBACK MenuWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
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
            if (menu.shown)
            {
                EnsureMenuBuffers(dc);
                if (menu.bufferDc)
                {
                    const bool live = menu.liveAcrylic &&
                                      menu.paintDc && menu.maskDc &&
                                      menu.paintBits && menu.maskBits;
                    if (menu.sceneDirty || (menu.transparencyOnlyDirty && !(live && menu.layersValid)))
                    {
                        if (live)
                        {
                            const size_t bytes =
                                static_cast<size_t>((menu.bufferWidth * 3 + 3) & ~3) * menu.bufferHeight;
                            std::memset(menu.paintBits, 0, bytes);
                            std::memset(menu.maskBits, 0, bytes);
                            DrawMenu(menu.paintDc, false);
                            DrawMenu(menu.maskDc, true);
                            CompositeLiveSurface(
                                menu.paintBits,
                                menu.maskBits,
                                menu.bufferBits,
                                menu.bufferWidth,
                                menu.bufferHeight);
                        }
                        else
                        {
                            if (menu.liveAcrylic)
                            {
                                menu.liveAcrylic = false;
                                ApplyAcrylicEffect(false, window);
                            }
                            DrawMenu(menu.bufferDc, false);
                            MakeMenuOpaque();
                        }
                        menu.layersValid = live;
                        menu.sceneDirty = false;
                        menu.transparencyOnlyDirty = false;
                    }
                    else if (menu.transparencyOnlyDirty)
                    {
                        // 仅透明度变化：补画滑块行 + 复用其余图层重新合成。
                        PatchMenuTransparencySlider();
                        CompositeLiveSurface(
                            menu.paintBits,
                            menu.maskBits,
                            menu.bufferBits,
                            menu.bufferWidth,
                            menu.bufferHeight);
                        menu.transparencyOnlyDirty = false;
                    }
                    BitBlt(
                        dc,
                        0,
                        0,
                        menu.bufferWidth,
                        menu.bufferHeight,
                        menu.bufferDc,
                        0,
                        0,
                        SRCCOPY);
                }
            }
            EndPaint(window, &paint);
            return 0;
        }

        case WM_MOUSEMOVE:
        {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (menu.draggingSlider && menu.sliderIndex >= 0)
            {
                SetTransparencyFromMouse(point.x);
                menu.hover = menu.sliderIndex;
                return 0;
            }

            const int index = MenuHitTest(point);
            const bool interactive = index >= 0 &&
                                     (menu.items[index].kind == MenuItem::Kind::Action ||
                                      menu.items[index].kind == MenuItem::Kind::Slider) &&
                                     menu.items[index].enabled;
            const int hover = interactive ? index : -1;
            if (hover != menu.hover)
            {
                menu.hover = hover;
                menu.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            if (!menu.trackingMouse)
            {
                TRACKMOUSEEVENT track{};
                track.cbSize = sizeof(track);
                track.dwFlags = TME_LEAVE;
                track.hwndTrack = window;
                TrackMouseEvent(&track);
                menu.trackingMouse = true;
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            menu.trackingMouse = false;
            if (!menu.draggingSlider && menu.hover >= 0)
            {
                menu.hover = -1;
                menu.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;

        case WM_LBUTTONDOWN:
        {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (menu.sliderIndex >= 0 && PtInRect(&menu.sliderHit, point))
            {
                menu.draggingSlider = true;
                menu.hover = menu.sliderIndex;
                SetCapture(window);
                SetTransparencyFromMouse(point.x);
                menu.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }

            const int index = MenuHitTest(point);
            menu.pressed = -1;
            if (index >= 0 &&
                menu.items[index].kind == MenuItem::Kind::Action &&
                menu.items[index].enabled)
            {
                menu.pressed = index;
                menu.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }

        case WM_LBUTTONUP:
        {
            if (menu.draggingSlider)
            {
                ReleaseCapture();
                menu.draggingSlider = false;
                SaveTransparency();
                menu.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }

            const int index = MenuHitTest(POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
            const int pressed = menu.pressed;
            menu.pressed = -1;
            menu.sceneDirty = true;
            if (index >= 0 && index == pressed &&
                menu.items[index].kind == MenuItem::Kind::Action &&
                menu.items[index].enabled)
            {
                MenuItem& item = menu.items[index];
                if (!item.closeOnClick)
                {
                    // 开关 / 就地执行的命令：立即生效，菜单保持打开。
                    if (item.id == kMenuStartup)
                    {
                        SetStartupEnabled(!StartupEnabled());
                        item.checked = StartupEnabled();
                    }
                    else if (item.id == kMenuLutDither)
                    {
                        g.lutDither = !g.lutDither;
                        WriteDword(
                            L"Software\\SdrBrightnessTray",
                            L"LutDither",
                            g.lutDither ? 1u : 0u);
                        CancelEyeCareFade();
                        ApplyEyeCareRamp();
                        item.checked = g.lutDither;
                    }
                    else if (item.id == kMenuBrightnessFade)
                    {
                        SetBrightnessFade(!g.brightnessFade);
                        item.checked = g.brightnessFade;
                    }
                    else if (item.id == kMenuSync)
                    {
                        SyncAllDisplays();
                    }
                    else if (IsToneMenuId(item.id))
                    {
                        SetPanelTone(ToneForMenuId(item.id));
                        for (MenuItem& other : menu.items)
                        {
                            if (IsToneMenuId(other.id))
                            {
                                other.checked = ToneForMenuId(other.id) == g.panelTone;
                            }
                        }
                    }

                    menu.hover = index;
                    menu.sceneDirty = true;
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }

                CloseCustomMenu(item.id);
                return 0;
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }

        case WM_RBUTTONUP:
            CloseCustomMenu(0);
            return 0;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE)
            {
                // ShowWindow 首次上屏也会收到一次 WA_INACTIVE，只有真正激活过之后
                // 的失活才代表用户点到别处了。
                if (menu.activated)
                {
                    CloseCustomMenu(0, true);
                }
            }
            else
            {
                menu.activated = true;
            }
            return 0;

        case WM_KEYDOWN:
            HandleMenuKey(wParam);
            return 0;

        case WM_SETCURSOR:
        {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(window, &point);
            const int index = MenuHitTest(point);
            const bool actionable = index >= 0 &&
                                    (menu.items[index].kind == MenuItem::Kind::Action ||
                                     menu.items[index].kind == MenuItem::Kind::Slider) &&
                                    menu.items[index].enabled;
            SetCursor(LoadCursorW(nullptr, actionable ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }

        // 滑入动画由统一 UI 帧驱动（DwmFlush 跟随显示器刷新率）。
        case WM_TIMER:
            break;

        case WM_CLOSE:
            CloseCustomMenu(0);
            return 0;

        default:
            break;
        }

        return DefWindowProcW(window, message, wParam, lParam);
    }


    bool EnsureMenuWindow()
    {
        if (menu.window)
        {
            return true;
        }

        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = MenuWindowProc;
        windowClass.hInstance = g.instance;
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = kMenuClass;
        windowClass.hbrBackground = nullptr;
        if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            return false;
        }

        menu.window = CreateWindowExW(
            WS_EX_TOOLWINDOW,
            kMenuClass,
            L"SDR 亮度菜单",
            WS_POPUP | WS_THICKFRAME,
            0,
            0,
            1,
            1,
            nullptr,
            nullptr,
            g.instance,
            nullptr);
        return menu.window != nullptr;
    }


    void ApplyMenuWindowAttributes()
    {
        int corner = 2;
        DwmSetWindowAttribute(menu.window, 33, &corner, sizeof(corner));

        BOOL dark = g.lightTheme ? FALSE : TRUE;
        DwmSetWindowAttribute(menu.window, 20, &dark, sizeof(dark));
    }


    RECT GetTrayIconRect()
    {
        NOTIFYICONIDENTIFIER identifier{};
        identifier.cbSize = sizeof(identifier);
        identifier.hWnd = g.window;
        identifier.uID = kTrayIconId;
        RECT rect{};
        if (SUCCEEDED(Shell_NotifyIconGetRect(&identifier, &rect)))
        {
            return rect;
        }

        POINT cursor{};
        GetCursorPos(&cursor);
        const int half = Px(10);
        return RECT{cursor.x - half, cursor.y - half, cursor.x + half, cursor.y + half};
    }


    RECT ComputeMenuRect(const RECT& anchor, int width, int height, bool preferAbove)
    {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        HMONITOR monitor = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(monitor, &info))
        {
            return RECT{anchor.left, anchor.top, anchor.left + width, anchor.top + height};
        }

        const int margin = MenuDpi(8);
        const int gap = MenuDpi(6);
        const int leftLimit = info.rcWork.left + margin;
        const int rightLimit = info.rcWork.right - margin;
        const int topLimit = info.rcWork.top + margin;
        const int bottomLimit = info.rcWork.bottom - margin;

        int right = std::min<int>(anchor.right, rightLimit);
        int left = right - width;
        if (left < leftLimit)
        {
            left = leftLimit;
            right = left + width;
        }

        int top = 0;
        if (preferAbove)
        {
            top = anchor.top - gap - height;
            if (top < topLimit)
            {
                top = anchor.bottom + gap;
            }
        }
        else
        {
            top = anchor.bottom + gap;
            if (top + height > bottomLimit)
            {
                top = anchor.top - gap - height;
            }
        }

        top = std::clamp(top, topLimit, std::max(topLimit, bottomLimit - height));
        return RECT{left, top, right, top + height};
    }


    // 以锚点矩形弹出菜单，返回被选中的命令 ID；0 表示取消。
    int ShowCustomMenu(
        std::vector<MenuItem> items,
        const RECT& anchor,
        bool preferAbove,
        HWND restoreWindow)
    {
        if (items.empty() || g.exitRequested)
        {
            return 0;
        }
        if (menu.shown)
        {
            CloseCustomMenu(0);
            return 0;
        }
        if (!EnsureMenuWindow())
        {
            return 0;
        }

        HMONITOR monitor = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
        UINT dpiX = 96;
        UINT dpiY = 96;
        if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
        {
            dpiX = 96;
        }
        menu.dpi = static_cast<int>(dpiX);
        EnsureMenuFonts(menu.dpi);

        menu.items = std::move(items);
        g.transparencyVisual = static_cast<float>(g.transparency);
        HDC measureDc = GetDC(nullptr);
        MeasureMenu(measureDc);
        ReleaseDC(nullptr, measureDc);

        menu.target = ComputeMenuRect(anchor, menu.width, menu.height, preferAbove);
        menu.hover = -1;
        menu.pressed = -1;
        menu.draggingSlider = false;
        menu.result = 0;
        menu.sceneDirty = true;
        menu.trackingMouse = false;
        menu.liveAcrylic = false;
        DestroyMenuBuffers();

        const int slide = MenuDpi(6);
        // 按菜单实际落在锚点的上方还是下方决定滑入方向：上方则从下方滑上，
        // 下方（如顶部任务栏）则从上方滑下。
        const bool placedBelow = menu.target.top >= anchor.bottom;
        menu.slideFrom = placedBelow ? -slide : slide;
        if (!SystemAnimationsEnabled())
        {
            menu.slideFrom = 0;
        }
        menu.slideStart = NowSeconds();

        SetWindowPos(
            menu.window,
            HWND_TOPMOST,
            menu.target.left,
            menu.target.top + menu.slideFrom,
            menu.width,
            menu.height,
            SWP_NOACTIVATE);
        ApplyMenuWindowAttributes();
        menu.liveAcrylic = ApplyAcrylicEffect(true, menu.window);

        menu.shown = true;
        menu.activated = false;
        g.menuOpen = true;

        ShowWindow(menu.window, SW_SHOW);
        SetForegroundWindow(menu.window);
        SetFocus(menu.window);
        InvalidateRect(menu.window, nullptr, FALSE);
        menu.sliding = menu.slideFrom != 0;
        KickUiAnimations();

        for (;;)
        {
            MSG message{};
            const BOOL result = GetMessageW(&message, nullptr, 0, 0);
            if (result <= 0)
            {
                if (result == 0)
                {
                    PostQuitMessage(static_cast<int>(message.wParam));
                }
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (!menu.shown)
            {
                break;
            }
        }

        g.menuOpen = false;
        menu.sliding = false;
        ShowWindow(menu.window, SW_HIDE);
        DestroyMenuBuffers();
        DestroyMenuFonts();
        menu.items.clear();
        menu.rows.clear();
        menu.hover = -1;
        menu.pressed = -1;
        menu.lastClosed = GetTickCount64();

        // 选中命令后把前台还给面板，面板才不会因为失焦而收起。
        if (restoreWindow)
        {
            SetForegroundWindow(restoreWindow);
            SetFocus(restoreWindow);
        }
        else if (menu.result != 0 && g.isOpen)
        {
            SetForegroundWindow(g.window);
            SetFocus(g.window);
        }

        return menu.result;
    }


    RECT PanelMenuAnchor()
    {
        // 用整个面板矩形做锚点：空间不足回退到下方时，菜单会落在面板下方而不是盖住面板。
        if (g.isOpen && g.flyoutRect.right > g.flyoutRect.left &&
            g.flyoutRect.bottom > g.flyoutRect.top)
        {
            return g.flyoutRect;
        }
        RECT windowRect{};
        if (GetWindowRect(g.window, &windowRect))
        {
            return windowRect;
        }
        return RECT{0, 0, 1, 1};
    }


    void ShowDisplayMenu()
    {
        if (g.displays.size() < 2)
        {
            return;
        }

        std::vector<MenuItem> items;
        items.reserve(g.displays.size());
        for (size_t i = 0; i < g.displays.size(); ++i)
        {
            items.push_back(MenuItem{
                MenuItem::Kind::Action,
                kMenuDisplayBase + static_cast<int>(i),
                DisplayLabel(g.displays[i]),
                L"\xE7F4",
                true,
                static_cast<int>(i) == g.currentDisplay});
        }

        const int command = ShowCustomMenu(std::move(items), PanelMenuAnchor(), true);
        RefreshHoverFromCursor();

        if (command >= kMenuDisplayBase &&
            command < kMenuDisplayBase + static_cast<int>(g.displays.size()))
        {
            SelectDisplay(command - kMenuDisplayBase);
        }
        else if (command == 0 && g.isOpen)
        {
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

        InvalidateUi();
    }


    void ShowMainMenu(bool fromTray)
    {
        // 菜单刚因点击托盘图标而失活收起时，同一次点击带来的托盘右键消息应忽略，
        // 否则菜单会立刻又被重新打开，看起来“关不掉”。
        if (fromTray && g.lastMenuDismiss != 0 &&
            GetTickCount64() - g.lastMenuDismiss < 300)
        {
            g.lastMenuDismiss = 0;
            return;
        }

        std::vector<MenuItem> items;
        items.push_back(MenuItem{
            MenuItem::Kind::Action, kMenuOpen, L"打开面板", L"\xE8A7", true, false});
        items.push_back(MenuItem{MenuItem::Kind::Separator});

        items.push_back(MenuItem{
            MenuItem::Kind::Info,
            0,
            g.liveAcrylic ? L"材质：DWM 实时亚克力" : L"材质：静态快照"});
        if (g.hotkeyToggle)
        {
            items.push_back(MenuItem{
                MenuItem::Kind::Info, 0, L"Ctrl+Alt+B   呼出 / 收起面板"});
        }
        if (g.hotkeyUp && g.hotkeyDown)
        {
            items.push_back(MenuItem{
                MenuItem::Kind::Info, 0, L"Ctrl+Alt+↑↓   亮度 ±5%"});
        }

        items.push_back(MenuItem{MenuItem::Kind::Separator});
        if (g.liveAcrylic)
        {
            items.push_back(MenuItem{
                MenuItem::Kind::Slider,
                0,
                L"透明度",
                nullptr,
                true,
                false,
                g.transparency});
        }
        else
        {
            // 静态快照回退模式下没有可调的内容层透明度，隐藏无效滑条避免误导。
            items.push_back(MenuItem{
                MenuItem::Kind::Info,
                0,
                L"透明度：当前为静态快照，不适用"});
        }
        items.push_back(MenuItem{MenuItem::Kind::Separator});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuSync,
            L"同步所有显示器",
            L"\xE895",
            g.hasHdr && g.displays.size() > 1,
            false,
            0,
            false});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuMonitorControl,
            L"显示器控制…",
            L"\xE7F4",
            true,
            false});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuStartup,
            L"开机时启动",
            L"\xE7E8",
            true,
            StartupEnabled(),
            0,
            false});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuLutDither,
            L"LUT 抖动",
            L"\xE9D9",
            true,
            g.lutDither,
            0,
            false});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuBrightnessFade,
            L"亮度渐变",
            L"\xE706",
            true,
            g.brightnessFade,
            0,
            false});
        items.push_back(MenuItem{MenuItem::Kind::Separator});
        items.push_back(MenuItem{MenuItem::Kind::Info, 0, L"面板背景"});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuToneAuto,
            L"跟随系统",
            nullptr,
            true,
            g.panelTone == 2,
            0,
            false});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuToneDark,
            L"深色",
            nullptr,
            true,
            g.panelTone == 0,
            0,
            false});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuToneLight,
            L"浅色",
            nullptr,
            true,
            g.panelTone == 1,
            0,
            false});
        items.push_back(MenuItem{MenuItem::Kind::Separator});
        items.push_back(MenuItem{
            MenuItem::Kind::Action,
            kMenuDisplaySettings,
            L"打开显示设置",
            L"\xE713",
            true,
            false});
        items.push_back(MenuItem{MenuItem::Kind::Separator});
        items.push_back(MenuItem{
            MenuItem::Kind::Action, kMenuExit, L"退出", L"\xE8BB", true, false});

        // 托盘右键：贴着任务栏图标上方弹出，和系统自家托盘菜单的位置一致。
        const RECT anchor = fromTray ? GetTrayIconRect() : PanelMenuAnchor();
        const int command = ShowCustomMenu(std::move(items), anchor, true);
        RefreshHoverFromCursor();

        switch (command)
        {
        case kMenuOpen:
            ShowFlyout();
            break;
        case kMenuSync:
            SyncAllDisplays();
            break;
        case kMenuMonitorControl:
            ShowMonitorPanel();
            break;
        case kMenuStartup:
            SetStartupEnabled(!StartupEnabled());
            break;
        case kMenuLutDither:
            g.lutDither = !g.lutDither;
            WriteDword(
                L"Software\\SdrBrightnessTray",
                L"LutDither",
                g.lutDither ? 1u : 0u);
            // 立即按新设置重算一次暖色 Ramp（ApplyEyeCareRamp 始终从原始底色重建）。
            CancelEyeCareFade();
            ApplyEyeCareRamp();
            break;
        case kMenuBrightnessFade:
            SetBrightnessFade(!g.brightnessFade);
            break;
        case kMenuDisplaySettings:
            OpenDisplaySettings();
            break;
        case kMenuExit:
            ExitApplication();
            return;
        default:
            break;
        }

        if (g.isOpen)
        {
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

        InvalidateUi();
    }
}

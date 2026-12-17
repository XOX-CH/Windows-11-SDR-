// 显示器控制（DDC/CI）面板 UI。
#include "app_internal.h"

namespace sdr::app
{

    // ---------------------------------------------------------------------
    // 显示器控制面板：DDC/CI 后端负责读写，这里只做自绘 UI
    // ---------------------------------------------------------------------


    int Mp(int dip)
    {
        return MulDiv(dip, monitorPanel.dpi > 0 ? monitorPanel.dpi : 96, 96);
    }


    void DestroyMonitorLayers()
    {
        monitorPanel.layersValid = false;
        monitorPanel.transparencyOnlyDirty = false;
        if (monitorPanel.paintDc)
        {
            if (monitorPanel.oldPaintBitmap)
            {
                SelectObject(monitorPanel.paintDc, monitorPanel.oldPaintBitmap);
                monitorPanel.oldPaintBitmap = nullptr;
            }
            DeleteDC(monitorPanel.paintDc);
            monitorPanel.paintDc = nullptr;
        }
        if (monitorPanel.paintBitmap)
        {
            DeleteObject(monitorPanel.paintBitmap);
            monitorPanel.paintBitmap = nullptr;
        }
        monitorPanel.paintBits = nullptr;

        if (monitorPanel.maskDc)
        {
            if (monitorPanel.oldMaskBitmap)
            {
                SelectObject(monitorPanel.maskDc, monitorPanel.oldMaskBitmap);
                monitorPanel.oldMaskBitmap = nullptr;
            }
            DeleteDC(monitorPanel.maskDc);
            monitorPanel.maskDc = nullptr;
        }
        if (monitorPanel.maskBitmap)
        {
            DeleteObject(monitorPanel.maskBitmap);
            monitorPanel.maskBitmap = nullptr;
        }
        monitorPanel.maskBits = nullptr;
    }


    void DestroyMonitorBuffers()
    {
        monitorPanel.layersValid = false;
        monitorPanel.transparencyOnlyDirty = false;
        if (monitorPanel.bufferDc)
        {
            if (monitorPanel.oldBufferBitmap)
            {
                SelectObject(monitorPanel.bufferDc, monitorPanel.oldBufferBitmap);
                monitorPanel.oldBufferBitmap = nullptr;
            }
            DeleteDC(monitorPanel.bufferDc);
            monitorPanel.bufferDc = nullptr;
        }
        if (monitorPanel.bufferBitmap)
        {
            DeleteObject(monitorPanel.bufferBitmap);
            monitorPanel.bufferBitmap = nullptr;
        }
        monitorPanel.bufferBits = nullptr;
        monitorPanel.bufferWidth = 0;
        monitorPanel.bufferHeight = 0;
        DestroyMonitorLayers();
    }


    void DestroyMonitorFonts()
    {
        ReleaseDWriteFormats();

        HFONT* fonts[] = {
            &monitorPanel.fonts.title,
            &monitorPanel.fonts.body,
            &monitorPanel.fonts.caption};
        for (HFONT* font : fonts)
        {
            if (*font)
            {
                DeleteObject(*font);
                *font = nullptr;
            }
        }

        Gdiplus::Font** gdiFonts[] = {
            &monitorPanel.fonts.gdipTitle,
            &monitorPanel.fonts.gdipBody,
            &monitorPanel.fonts.gdipCaption};
        for (Gdiplus::Font** font : gdiFonts)
        {
            delete *font;
            *font = nullptr;
        }

        monitorPanel.fonts.dpi = 0;
    }


    void EnsureMonitorFonts(int dpi)
    {
        if (monitorPanel.fonts.dpi == dpi &&
            monitorPanel.fonts.title && monitorPanel.fonts.body &&
            monitorPanel.fonts.caption)
        {
            return;
        }

        DestroyMonitorFonts();
        monitorPanel.fonts.dpi = dpi;

        const wchar_t* uiFace = PickFace(
            {L"Microsoft YaHei UI", L"Microsoft YaHei"}, L"Microsoft YaHei UI");

        monitorPanel.fonts.title = CreateUiFont(16, FW_SEMIBOLD, uiFace, dpi);
        monitorPanel.fonts.body = CreateUiFont(14, FW_NORMAL, uiFace, dpi);
        monitorPanel.fonts.caption = CreateUiFont(12, FW_NORMAL, uiFace, dpi);
        monitorPanel.fonts.gdipTitle = CreateGdiplusFont(monitorPanel.fonts.title);
        monitorPanel.fonts.gdipBody = CreateGdiplusFont(monitorPanel.fonts.body);
        monitorPanel.fonts.gdipCaption = CreateGdiplusFont(monitorPanel.fonts.caption);
    }


    void EnsureMonitorBuffers(HDC referenceDc)
    {
        const int width = monitorPanel.width;
        const int height = monitorPanel.height;
        if (width <= 0 || height <= 0)
        {
            return;
        }
        if (monitorPanel.bufferDc && monitorPanel.bufferBitmap && monitorPanel.bufferBits &&
            monitorPanel.bufferWidth == width && monitorPanel.bufferHeight == height)
        {
            return;
        }

        DestroyMonitorBuffers();

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        monitorPanel.bufferDc = CreateCompatibleDC(referenceDc);
        monitorPanel.bufferBitmap = CreateDIBSection(
            referenceDc, &info, DIB_RGB_COLORS, &monitorPanel.bufferBits, nullptr, 0);
        if (!monitorPanel.bufferDc || !monitorPanel.bufferBitmap || !monitorPanel.bufferBits)
        {
            DestroyMonitorBuffers();
            return;
        }
        monitorPanel.oldBufferBitmap =
            SelectObject(monitorPanel.bufferDc, monitorPanel.bufferBitmap);
        monitorPanel.bufferWidth = width;
        monitorPanel.bufferHeight = height;
        monitorPanel.sceneDirty = true;

        if (!monitorPanel.liveAcrylic)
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

        monitorPanel.paintDc = CreateCompatibleDC(referenceDc);
        monitorPanel.paintBitmap = CreateDIBSection(
            referenceDc, &layer, DIB_RGB_COLORS, &monitorPanel.paintBits, nullptr, 0);
        monitorPanel.maskDc = CreateCompatibleDC(referenceDc);
        monitorPanel.maskBitmap = CreateDIBSection(
            referenceDc, &layer, DIB_RGB_COLORS, &monitorPanel.maskBits, nullptr, 0);
        if (!monitorPanel.paintDc || !monitorPanel.paintBitmap || !monitorPanel.paintBits ||
            !monitorPanel.maskDc || !monitorPanel.maskBitmap || !monitorPanel.maskBits)
        {
            monitorPanel.liveAcrylic = false;
            DestroyMonitorLayers();
            return;
        }

        monitorPanel.oldPaintBitmap =
            SelectObject(monitorPanel.paintDc, monitorPanel.paintBitmap);
        monitorPanel.oldMaskBitmap =
            SelectObject(monitorPanel.maskDc, monitorPanel.maskBitmap);
    }


    void MakeMonitorOpaque()
    {
        if (!monitorPanel.bufferBits || monitorPanel.bufferWidth <= 0 || monitorPanel.bufferHeight <= 0)
        {
            return;
        }
        auto* pixels = static_cast<BYTE*>(monitorPanel.bufferBits);
        const int count = monitorPanel.bufferWidth * monitorPanel.bufferHeight;
        for (int i = 0; i < count; ++i)
        {
            pixels[i * 4 + 3] = 255;
        }
    }


    void FlushMonitorText(HDC dc, int width, int height, bool maskMode)
    {
        void* bits = nullptr;
        int stride = 0;
        int bpp = 0;
        if (monitorPanel.liveAcrylic && monitorPanel.paintBits && monitorPanel.maskBits)
        {
            bits = maskMode ? monitorPanel.maskBits : monitorPanel.paintBits;
            stride = (width * 3 + 3) & ~3;
            bpp = 24;
        }
        else
        {
            bits = monitorPanel.bufferBits;
            stride = width * 4;
            bpp = 32;
        }
        FlushText(dc, width, height, maskMode, bits, stride, bpp);
    }


    const DdcMonitor* CurrentMonitor()
    {
        if (monitorPanel.current < 0 ||
            monitorPanel.current >= static_cast<int>(monitorPanel.monitors.size()))
        {
            return nullptr;
        }
        return &monitorPanel.monitors[monitorPanel.current];
    }


    std::wstring MonitorLabel(const DdcMonitor& monitor)
    {
        std::wstring label = monitor.friendlyName;
        if (monitor.displayNumber > 0)
        {
            label += L" · 显示器 " + std::to_wstring(monitor.displayNumber);
        }
        return label;
    }


    std::wstring MonitorInfoValue(const DdcControl& control)
    {
        wchar_t buffer[64]{};
        if (control.code == kDdcHorizontalFrequency)
        {
            swprintf_s(buffer, L"%.2f kHz", control.value / 100.0);
        }
        else if (control.code == kDdcVerticalFrequency)
        {
            swprintf_s(buffer, L"%.2f Hz", control.value / 100.0);
        }
        else
        {
            swprintf_s(buffer, L"0x%02X", control.value & 0xFF);
        }
        return buffer;
    }


    void MeasureMonitorPanel(HDC dc)
    {
        (void)dc;
        const int width = Mp(420);
        const int pad = Mp(16);
        const int contentWidth = width - pad * 2;
        int y = Mp(14);

        monitorPanel.width = width;
        monitorPanel.rows.clear();

        auto beginRow = [&](MonitorRow::Kind kind, int height) -> MonitorRow&
        {
            MonitorRow row;
            row.kind = kind;
            row.rect = RECT{pad, y, width - pad, y + height};
            y += height;
            monitorPanel.rows.push_back(std::move(row));
            return monitorPanel.rows.back();
        };
        auto addGap = [&](int gap)
        {
            y += gap;
        };

        {
            MonitorRow& row = beginRow(MonitorRow::Kind::Header, Mp(26));
            row.text = L"显示器控制";
            addGap(Mp(2));
        }

        const DdcMonitor* monitor = CurrentMonitor();
        {
            MonitorRow& row = beginRow(MonitorRow::Kind::Display, Mp(28));
            if (monitor)
            {
                row.text = MonitorLabel(*monitor);
                row.expandable = monitorPanel.monitors.size() > 1;
            }
            else
            {
                row.text = monitorPanel.reading ? L"正在读取显示器…" : L"未发现显示器";
                row.enabled = false;
            }
            addGap(Mp(2));
        }

        beginRow(MonitorRow::Kind::Separator, Mp(9));

        if (!monitor || !monitor->ddcAvailable)
        {
            MonitorRow& note = beginRow(MonitorRow::Kind::Note, Mp(44));
            note.text = monitor
                ? (monitor->status.empty() ? L"DDC/CI 不可用" : monitor->status)
                : L"请确认显示器已连接，并在 OSD 中开启 DDC/CI";
            note.warning = true;
            addGap(Mp(8));

            beginRow(MonitorRow::Kind::Separator, Mp(9));
            MonitorRow& status = beginRow(MonitorRow::Kind::Note, Mp(22));
            status.text = monitorPanel.status;
            status.warning = monitorPanel.statusIsError;
            addGap(Mp(12));
            monitorPanel.height = y;
            return;
        }

        auto findControl = [&](BYTE code, int* index) -> const DdcControl*
        {
            for (size_t i = 0; i < monitor->controls.size(); ++i)
            {
                if (monitor->controls[i].code == code)
                {
                    if (index)
                    {
                        *index = static_cast<int>(i);
                    }
                    return &monitor->controls[i];
                }
            }
            return nullptr;
        };

        for (BYTE code : {kDdcBrightness, kDdcContrast})
        {
            int index = -1;
            const DdcControl* control = findControl(code, &index);
            if (!control)
            {
                continue;
            }

            MonitorRow& row = beginRow(MonitorRow::Kind::Slider, Mp(40));
            row.code = code;
            row.controlIndex = index;
            row.text = control->name;
            row.value = monitorPanel.dragCode == code
                ? monitorPanel.dragValue
                : control->value;
            row.maxValue = control->maxValue > 0 ? control->maxValue : 100;
            row.enabled = control->writable && control->valueKnown;
            row.track = RECT{
                pad + Mp(76),
                row.rect.top + Mp(22),
                width - pad - Mp(44),
                row.rect.top + Mp(26)};
            row.hit = RECT{
                row.track.left - Mp(6),
                row.rect.top + Mp(10),
                row.track.right + Mp(6),
                row.rect.bottom};
            addGap(Mp(4));
        }

        if (monitor->hdr)
        {
            MonitorRow& note = beginRow(MonitorRow::Kind::Note, Mp(18));
            note.text = L"HDR 开启时硬件亮度可能被显示器忽略";
            addGap(Mp(6));
        }

        for (BYTE code : {kDdcRedGain, kDdcGreenGain, kDdcBlueGain})
        {
            int index = -1;
            const DdcControl* control = findControl(code, &index);
            if (!control)
            {
                continue;
            }

            MonitorRow& row = beginRow(MonitorRow::Kind::Slider, Mp(30));
            row.code = code;
            row.controlIndex = index;
            row.text = control->name;
            row.value = monitorPanel.dragCode == code
                ? monitorPanel.dragValue
                : control->value;
            row.maxValue = control->maxValue > 0 ? control->maxValue : 100;
            row.enabled = control->writable && control->valueKnown;
            row.track = RECT{
                pad + Mp(76),
                row.rect.top + Mp(13),
                width - pad - Mp(44),
                row.rect.top + Mp(17)};
            row.hit = RECT{
                row.track.left - Mp(6),
                row.rect.top + Mp(2),
                row.track.right + Mp(6),
                row.rect.bottom - Mp(2)};
            addGap(Mp(2));
        }

        beginRow(MonitorRow::Kind::Separator, Mp(9));
        addGap(Mp(6));

        auto addChoice = [&](BYTE code, const wchar_t* label, bool warning)
        {
            int index = -1;
            const DdcControl* control = findControl(code, &index);
            if (!control || control->allowedValues.empty())
            {
                return;
            }

            MonitorRow& labelRow = beginRow(MonitorRow::Kind::Info, Mp(18));
            labelRow.text = label;

            MonitorRow& row = beginRow(MonitorRow::Kind::Choice, Mp(28));
            row.code = code;
            row.controlIndex = index;
            row.value = monitorPanel.dragCode == code
                ? monitorPanel.dragValue
                : control->value;
            row.optionValues = control->allowedValues;
            row.enabled = control->writable && control->valueKnown;
            row.warning = warning;

            const int gap = Mp(6);
            const int count = static_cast<int>(row.optionValues.size());
            const int buttonWidth = (contentWidth - gap * (count - 1)) / count;
            int x = pad;
            for (int i = 0; i < count; ++i)
            {
                row.options.push_back(RECT{x, row.rect.top, x + buttonWidth, row.rect.bottom});
                x += buttonWidth + gap;
            }
            addGap(Mp(4));

            if (warning)
            {
                MonitorRow& note = beginRow(MonitorRow::Kind::Note, Mp(18));
                note.text = L"厂商自定义项，可能改变画面模式；写入前已自动备份";
                note.warning = true;
                addGap(Mp(4));
            }
        };

        addChoice(kDdcColorPreset, L"色彩预设", false);

        bool hasInfo = false;
        for (const DdcControl& control : monitor->controls)
        {
            if (control.kind == DdcControlKind::ReadOnly && control.valueKnown)
            {
                hasInfo = true;
                break;
            }
        }

        if (hasInfo)
        {
            beginRow(MonitorRow::Kind::Separator, Mp(9));
            MonitorRow& toggle = beginRow(MonitorRow::Kind::Button, Mp(26));
            toggle.text = monitorPanel.detailsExpanded ? L"收起只读信息" : L"只读信息";
            toggle.expandable = true;
            toggle.expanded = monitorPanel.detailsExpanded;
            toggle.enabled = true;
            addGap(Mp(2));

            if (monitorPanel.detailsExpanded)
            {
                for (const DdcControl& control : monitor->controls)
                {
                    if (control.kind != DdcControlKind::ReadOnly || !control.valueKnown)
                    {
                        continue;
                    }
                    MonitorRow& info = beginRow(MonitorRow::Kind::Info, Mp(20));
                    info.text = control.name;
                    info.valueText = MonitorInfoValue(control);
                }
            }
        }

        beginRow(MonitorRow::Kind::Separator, Mp(9));
        addGap(Mp(4));

        if (monitor->backupExists)
        {
            MonitorRow& button = beginRow(MonitorRow::Kind::Button, Mp(30));
            button.text = L"还原备份";
            button.enabled = true;
            addGap(Mp(4));
        }
        else
        {
            MonitorRow& note = beginRow(MonitorRow::Kind::Note, Mp(18));
            note.text = L"尚未生成备份";
            note.warning = true;
        }

        MonitorRow& status = beginRow(MonitorRow::Kind::Note, Mp(22));
        status.text = monitorPanel.status;
        status.warning = monitorPanel.statusIsError;
        addGap(Mp(12));

        monitorPanel.height = y;
    }


    void MonitorRefreshLayout()
    {
        HDC dc = GetDC(nullptr);
        MeasureMonitorPanel(dc);
        ReleaseDC(nullptr, dc);

        if (monitorPanel.window && monitorPanel.shown)
        {
            // 保持面板底部位置不变，高度增加时向上生长，避免展开详情时窗口跳动。
            RECT current{};
            GetWindowRect(monitorPanel.window, &current);
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            HMONITOR screen = MonitorFromRect(&current, MONITOR_DEFAULTTONEAREST);
            if (!GetMonitorInfoW(screen, &info))
            {
                info.rcWork = current;
            }

            const int minTop = static_cast<int>(info.rcWork.top) + Mp(8);
            const int top = std::max<int>(
                minTop,
                static_cast<int>(current.bottom) - monitorPanel.height);
            monitorPanel.target = RECT{
                current.left,
                top,
                current.left + monitorPanel.width,
                top + monitorPanel.height};

            monitorPanel.slideTarget = monitorPanel.target;
            if (!monitorPanel.sliding)
            {
                SetWindowPos(
                    monitorPanel.window,
                    HWND_TOPMOST,
                    monitorPanel.target.left,
                    monitorPanel.target.top,
                    monitorPanel.width,
                    monitorPanel.height,
                    SWP_NOACTIVATE);
            }
            monitorPanel.sceneDirty = true;
            InvalidateRect(monitorPanel.window, nullptr, FALSE);
        }
    }


    int MonitorRowAt(POINT point)
    {
        for (int i = static_cast<int>(monitorPanel.rows.size()) - 1; i >= 0; --i)
        {
            const MonitorRow& row = monitorPanel.rows[i];
            if (row.kind == MonitorRow::Kind::Slider)
            {
                if (PtInRect(&row.hit, point))
                {
                    return i;
                }
            }
            else if (row.kind == MonitorRow::Kind::Choice)
            {
                for (const RECT& option : row.options)
                {
                    if (PtInRect(&option, point))
                    {
                        return i;
                    }
                }
            }
            else if ((row.kind == MonitorRow::Kind::Button ||
                      row.kind == MonitorRow::Kind::Display) &&
                     PtInRect(&row.rect, point))
            {
                return i;
            }
        }
        return -1;
    }


    void ShowMonitorRestoreMenu(const RECT& anchor)
    {
        const DdcMonitor* monitor = CurrentMonitor();
        if (!monitor)
        {
            return;
        }
        const std::wstring key = monitor->key;

        std::vector<MenuItem> items;
        items.push_back(MenuItem{
            MenuItem::Kind::Info, 0, L"将恢复首次连接时自动保存的值"});
        items.push_back(MenuItem{MenuItem::Kind::Separator});
        items.push_back(MenuItem{
            MenuItem::Kind::Action, 1, L"还原", nullptr, true, false});
        items.push_back(MenuItem{MenuItem::Kind::Separator});
        items.push_back(MenuItem{
            MenuItem::Kind::Action, 3, L"取消", nullptr, true, false});

        monitorPanel.suppressed = true;
        const int command =
            ShowCustomMenu(std::move(items), anchor, true, monitorPanel.window);
        monitorPanel.suppressed = false;

        if (monitorPanel.window)
        {
            SetForegroundWindow(monitorPanel.window);
            SetFocus(monitorPanel.window);
        }

        if (command == 1)
        {
            monitorPanel.status = L"正在还原…";
            monitorPanel.statusIsError = false;
            g.ddcService.RequestRestore(key);
        }
        InvalidateRect(monitorPanel.window, nullptr, FALSE);
    }


    void ShowMonitorSwitchMenu(const RECT& anchor)
    {
        if (monitorPanel.monitors.size() < 2)
        {
            return;
        }

        std::vector<MenuItem> items;
        items.reserve(monitorPanel.monitors.size());
        for (size_t i = 0; i < monitorPanel.monitors.size(); ++i)
        {
            items.push_back(MenuItem{
                MenuItem::Kind::Action,
                kMenuDisplayBase + static_cast<int>(i),
                MonitorLabel(monitorPanel.monitors[i]),
                L"\xE7F4",
                true,
                static_cast<int>(i) == monitorPanel.current});
        }

        monitorPanel.suppressed = true;
        const int command =
            ShowCustomMenu(std::move(items), anchor, true, monitorPanel.window);
        monitorPanel.suppressed = false;

        if (monitorPanel.window)
        {
            SetForegroundWindow(monitorPanel.window);
            SetFocus(monitorPanel.window);
        }

        if (command >= kMenuDisplayBase &&
            command < kMenuDisplayBase + static_cast<int>(monitorPanel.monitors.size()))
        {
            monitorPanel.current = command - kMenuDisplayBase;
            MonitorRefreshLayout();
        }
        InvalidateRect(monitorPanel.window, nullptr, FALSE);
    }


    void CommitMonitorWrite(BYTE code, DWORD value)
    {
        if (!monitorPanel.shown || code == 0)
        {
            return;
        }
        const DdcMonitor* monitor = CurrentMonitor();
        if (!monitor)
        {
            return;
        }
        const std::wstring key = monitor->key;
        monitorPanel.dragCode = code;
        monitorPanel.dragValue = value;
        monitorPanel.lastSend = 0;
        monitorPanel.status = L"正在写入…";
        monitorPanel.statusIsError = false;
        monitorPanel.sceneDirty = true;
        g.ddcService.RequestWrite(key, code, value, true, ++monitorPanel.generation);
        if (monitorPanel.window)
        {
            InvalidateRect(monitorPanel.window, nullptr, FALSE);
        }
    }


    bool IsFocusableMonitorRow(const MonitorRow& row)
    {
        if (!row.enabled)
        {
            return false;
        }
        if (row.kind == MonitorRow::Kind::Slider ||
            row.kind == MonitorRow::Kind::Choice ||
            row.kind == MonitorRow::Kind::Button)
        {
            return true;
        }
        return row.kind == MonitorRow::Kind::Display && row.expandable;
    }


    int NextMonitorFocusRow(int from, int direction, bool wrap)
    {
        const int count = static_cast<int>(monitorPanel.rows.size());
        if (count == 0)
        {
            return -1;
        }
        int index = from;
        for (int step = 0; step < count; ++step)
        {
            index += direction;
            if (index < 0 || index >= count)
            {
                if (!wrap)
                {
                    return -1;
                }
                index = (index + count) % count;
            }
            if (IsFocusableMonitorRow(monitorPanel.rows[index]))
            {
                return index;
            }
        }
        return -1;
    }


    void FocusMonitorRow(int index)
    {
        if (index < 0 || index >= static_cast<int>(monitorPanel.rows.size()))
        {
            return;
        }
        monitorPanel.hover = index;
        monitorPanel.keyboardNav = true;
        monitorPanel.sceneDirty = true;
        if (monitorPanel.window)
        {
            InvalidateRect(monitorPanel.window, nullptr, FALSE);
        }
    }


    void StepMonitorValue(int rowIndex, int delta)
    {
        if (rowIndex < 0 || rowIndex >= static_cast<int>(monitorPanel.rows.size()) || delta == 0)
        {
            return;
        }
        MonitorRow& row = monitorPanel.rows[rowIndex];
        if (!row.enabled)
        {
            return;
        }
        if (row.kind == MonitorRow::Kind::Slider)
        {
            const long long maximum = row.maxValue > 0 ? static_cast<long long>(row.maxValue) : 100;
            const long long value = std::clamp<long long>(
                static_cast<long long>(row.value) + delta, 0, maximum);
            if (value == static_cast<long long>(row.value))
            {
                return;
            }
            row.value = static_cast<DWORD>(value);
            CommitMonitorWrite(row.code, static_cast<DWORD>(value));
            InvalidateRect(monitorPanel.window, nullptr, FALSE);
        }
        else if (row.kind == MonitorRow::Kind::Choice)
        {
            const int count = static_cast<int>(row.optionValues.size());
            if (count <= 0)
            {
                return;
            }
            int current = 0;
            for (int i = 0; i < count; ++i)
            {
                if (row.optionValues[i] == row.value)
                {
                    current = i;
                    break;
                }
            }
            int next = current;
            if (delta > 0)
            {
                next = (current + 1) % count;
            }
            else
            {
                next = (current - 1 + count) % count;
            }
            if (row.optionValues[next] == row.value)
            {
                return;
            }
            const DWORD value = row.optionValues[next];
            row.value = value;
            CommitMonitorWrite(row.code, value);
            InvalidateRect(monitorPanel.window, nullptr, FALSE);
        }
    }


    void SendMonitorWrite(bool urgent)
    {
        if (!monitorPanel.shown || monitorPanel.dragCode == 0)
        {
            return;
        }
        const DdcMonitor* monitor = CurrentMonitor();
        if (!monitor)
        {
            return;
        }
        const std::wstring key = monitor->key;
        const ULONGLONG now = GetTickCount64();
        if (urgent || now - monitorPanel.lastSend >= 150)
        {
            monitorPanel.lastSend = now;
            g.ddcService.RequestWrite(
                key,
                monitorPanel.dragCode,
                monitorPanel.dragValue,
                urgent,
                ++monitorPanel.generation);
            KillTimer(monitorPanel.window, kMonitorThrottleTimerId);
        }
        else
        {
            SetTimer(
                monitorPanel.window,
                kMonitorThrottleTimerId,
                static_cast<UINT>(150 - (now - monitorPanel.lastSend)),
                nullptr);
        }
    }


    void UpdateMonitorDragValue(int mouseX)
    {
        if (monitorPanel.dragging < 0 ||
            monitorPanel.dragging >= static_cast<int>(monitorPanel.rows.size()))
        {
            return;
        }

        MonitorRow& row = monitorPanel.rows[monitorPanel.dragging];
        const int width = row.track.right - row.track.left;
        if (width <= 0 || row.maxValue == 0)
        {
            return;
        }

        int value = (mouseX - row.track.left) * static_cast<int>(row.maxValue) / width;
        value = std::clamp(value, 0, static_cast<int>(row.maxValue));
        if (static_cast<DWORD>(value) == monitorPanel.dragValue)
        {
            return;
        }

        monitorPanel.dragValue = static_cast<DWORD>(value);
        row.value = monitorPanel.dragValue;
        monitorPanel.sceneDirty = true;
        InvalidateRect(monitorPanel.window, nullptr, FALSE);
        SendMonitorWrite(false);
    }


    void DrawMonitorPanel(HDC dc, bool maskMode)
    {
        g.textMaskMode = maskMode;
        g.textCmds.clear();
        const int width = monitorPanel.width;
        const int height = monitorPanel.height;
        if (width <= 0 || height <= 0)
        {
            return;
        }

        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
        const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
        SetBkMode(dc, TRANSPARENT);

        if (!maskMode && !monitorPanel.liveAcrylic)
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
        RoundStroke(dc, RECT{0, 0, width, height}, Mp(8), UiColor(g.border, maskMode));

        const DdcMonitor* monitor = CurrentMonitor();

        for (size_t i = 0; i < monitorPanel.rows.size(); ++i)
        {
            const MonitorRow& row = monitorPanel.rows[i];
            const bool hot = static_cast<int>(i) == monitorPanel.hover;

            if (hot && monitorPanel.keyboardNav)
            {
                RECT focus = (row.kind == MonitorRow::Kind::Slider && row.hit.right > row.hit.left)
                    ? row.hit
                    : row.rect;
                InflateRect(&focus, Mp(2), Mp(1));
                RoundStroke(dc, focus, Mp(4), UiColor(g.accent, maskMode));
            }

            if (row.kind == MonitorRow::Kind::Separator)
            {
                const int y = (row.rect.top + row.rect.bottom) / 2;
                RECT line{row.rect.left + Mp(8), y, row.rect.right - Mp(8), y + 1};
                FillSolid(dc, line, UiColor(g.border, maskMode));
                continue;
            }

            if (row.kind == MonitorRow::Kind::Header)
            {
                RECT titleRect{row.rect.left, row.rect.top, row.rect.right - Mp(90), row.rect.bottom};
                DrawTextCore(
                    dc,
                    titleRect,
                    monitorPanel.fonts.title,
                    monitorPanel.fonts.gdipTitle,
                    UiColor(g.textPrimary, maskMode),
                    row.text.c_str(),
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                RECT badgeRect{row.rect.right - Mp(90), row.rect.top, row.rect.right, row.rect.bottom};
                if (monitorPanel.reading)
                {
                    RECT readingRect = badgeRect;
                    readingRect.right -= Mp(16);
                    DrawTextCore(
                        dc,
                        readingRect,
                        monitorPanel.fonts.caption,
                        monitorPanel.fonts.gdipCaption,
                        UiColor(g.textTertiary, maskMode),
                        L"读取中",
                        DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    const int centerX = badgeRect.right - Mp(7);
                    const int centerY = (badgeRect.top + badgeRect.bottom) / 2;
                    const int orbit = Mp(5);
                    // 连续相位，随 160Hz 帧驱动平滑旋转。
                    const double phase = std::fmod(NowSeconds() * 12.0, 8.0);
                    for (int dot = 0; dot < 8; ++dot)
                    {
                        const float angle = static_cast<float>(dot) * 3.14159265f / 4.0f;
                        const int x = centerX + static_cast<int>(std::lround(std::cos(angle) * orbit));
                        const int y = centerY + static_cast<int>(std::lround(std::sin(angle) * orbit));
                        const double behind = std::fmod(phase - static_cast<double>(dot) + 8.0, 8.0);
                        const double weight = std::max(0.12, 1.0 - behind / 3.0);
                        const int strength = static_cast<int>(std::lround(100.0 * weight));
                        const COLORREF color = BlendColor(g.surface, g.accent, strength);
                        CircleFillAA(dc, x, y, std::max(1, Mp(1)), UiColor(color, maskMode));
                    }
                }
                else
                {
                    const wchar_t* badge = monitor && monitor->hdr ? L"HDR" : L"DDC";
                    DrawTextCore(
                        dc,
                        badgeRect,
                        monitorPanel.fonts.caption,
                        monitorPanel.fonts.gdipCaption,
                        UiColor(g.accent, maskMode),
                        badge,
                        DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                continue;
            }

            if (row.kind == MonitorRow::Kind::Display)
            {
                RECT textRect = row.rect;
                if (row.expandable)
                {
                    textRect.right -= Mp(20);
                }
                DrawTextCore(
                    dc,
                    textRect,
                    monitorPanel.fonts.body,
                    monitorPanel.fonts.gdipBody,
                    UiColor(row.enabled ? g.textPrimary : g.textSecondary, maskMode),
                    row.text.c_str(),
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

                if (row.expandable)
                {
                    RECT arrow{row.rect.right - Mp(18), row.rect.top, row.rect.right, row.rect.bottom};
                    DrawTextCore(
                        dc,
                        arrow,
                        monitorPanel.fonts.caption,
                        monitorPanel.fonts.gdipCaption,
                        UiColor(g.textSecondary, maskMode),
                        L"\x25BE",
                        DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                continue;
            }

            if (row.kind == MonitorRow::Kind::Slider)
            {
                RECT labelRect{
                    row.rect.left,
                    row.rect.top,
                    row.rect.right - Mp(56),
                    row.rect.top + Mp(22)};
                DrawTextCore(
                    dc,
                    labelRect,
                    monitorPanel.fonts.body,
                    monitorPanel.fonts.gdipBody,
                    UiColor(row.enabled ? g.textPrimary : g.textTertiary, maskMode),
                    row.text.c_str(),
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                wchar_t valueText[16]{};
                swprintf_s(valueText, L"%lu", static_cast<unsigned long>(row.value));
                RECT valueRect{row.rect.right - Mp(56), labelRect.top, row.rect.right, labelRect.bottom};
                DrawTextCore(
                    dc,
                    valueRect,
                    monitorPanel.fonts.body,
                    monitorPanel.fonts.gdipBody,
                    UiColor(row.enabled ? g.textSecondary : g.textTertiary, maskMode),
                    valueText,
                    DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                const COLORREF trackColor = row.enabled
                    ? g.sliderTrack
                    : BlendColor(g.sliderTrack, g.surface, 60);
                RoundFill(
                    dc,
                    row.track,
                    Mp(2),
                    UiColor(trackColor, maskMode),
                    UiColor(trackColor, maskMode));

                const int trackWidth = row.track.right - row.track.left;
                const DWORD maxValue = row.maxValue > 0 ? row.maxValue : 100;
                const int thumbX = row.track.left +
                    trackWidth * static_cast<int>(std::min(row.value, maxValue)) /
                        static_cast<int>(maxValue);
                const int centerY = (row.track.top + row.track.bottom) / 2;

                if (row.value > 0)
                {
                    const int saved = SaveDC(dc);
                    IntersectClipRect(
                        dc,
                        row.track.left - Mp(4),
                        row.track.top - Mp(4),
                        thumbX,
                        row.track.bottom + Mp(4));
                    RoundFill(
                        dc,
                        row.track,
                        Mp(2),
                        UiColor(row.enabled ? g.accentSoft : g.textTertiary, maskMode),
                        UiColor(row.enabled ? g.accentSoft : g.textTertiary, maskMode));
                    RestoreDC(dc, saved);
                }

                // 圆球纯强调色单色，与填充轨（accentSoft）形成对比。
                CircleFillAA(
                    dc,
                    thumbX,
                    centerY,
                    Mp(6),
                    UiColor(row.enabled ? g.accent : g.textTertiary, maskMode));
                continue;
            }

            if (row.kind == MonitorRow::Kind::Choice)
            {
                for (size_t option = 0; option < row.options.size(); ++option)
                {
                    const bool selected = option < row.optionValues.size() &&
                                          row.optionValues[option] == row.value;
                    const COLORREF fill = selected ? g.accent : g.card;
                    const COLORREF border = selected ? g.accent : g.cardBorder;
                    const COLORREF text = selected
                        ? g.accentText
                        : (row.enabled ? g.textSecondary : g.textTertiary);
                    RoundFillAA(
                        dc,
                        row.options[option],
                        Mp(4),
                        UiColor(fill, maskMode),
                        UiColor(border, maskMode));
                    DrawTextCore(
                        dc,
                        row.options[option],
                        monitorPanel.fonts.caption,
                        monitorPanel.fonts.gdipCaption,
                        UiColor(text, maskMode),
                        DdcChoiceLabel(row.code, row.optionValues[option]).c_str(),
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                continue;
            }

            if (row.kind == MonitorRow::Kind::Button)
            {
                const COLORREF fill = hot
                    ? g.hoverBackground
                    : g.card;
                RoundFillAA(
                    dc,
                    row.rect,
                    Mp(4),
                    UiColor(fill, maskMode),
                    UiColor(g.cardBorder, maskMode));
                DrawTextCore(
                    dc,
                    row.rect,
                    monitorPanel.fonts.body,
                    monitorPanel.fonts.gdipBody,
                    UiColor(row.enabled ? g.textPrimary : g.textTertiary, maskMode),
                    row.text.c_str(),
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                continue;
            }

            if (row.kind == MonitorRow::Kind::Info)
            {
                if (row.valueText.empty())
                {
                    DrawTextCore(
                        dc,
                        row.rect,
                        monitorPanel.fonts.caption,
                        monitorPanel.fonts.gdipCaption,
                        UiColor(g.textSecondary, maskMode),
                        row.text.c_str(),
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                else
                {
                    RECT labelRect{row.rect.left, row.rect.top, row.rect.right - Mp(120), row.rect.bottom};
                    DrawTextCore(
                        dc,
                        labelRect,
                        monitorPanel.fonts.body,
                        monitorPanel.fonts.gdipBody,
                        UiColor(g.textSecondary, maskMode),
                        row.text.c_str(),
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    RECT valueRect{row.rect.right - Mp(120), row.rect.top, row.rect.right, row.rect.bottom};
                    DrawTextCore(
                        dc,
                        valueRect,
                        monitorPanel.fonts.body,
                        monitorPanel.fonts.gdipBody,
                        UiColor(g.textPrimary, maskMode),
                        row.valueText.c_str(),
                        DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                continue;
            }

            if (row.kind == MonitorRow::Kind::Note)
            {
                DrawTextCore(
                    dc,
                    row.rect,
                    monitorPanel.fonts.caption,
                    monitorPanel.fonts.gdipCaption,
                    UiColor(row.warning ? g.error : g.textTertiary, maskMode),
                    row.text.c_str(),
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                continue;
            }
        }

        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        FlushMonitorText(dc, width, height, maskMode);
    }


    void ApplyMonitorWindowAttributes()
    {
        if (!monitorPanel.window)
        {
            return;
        }
        int corner = 2;
        DwmSetWindowAttribute(monitorPanel.window, 33, &corner, sizeof(corner));
        BOOL dark = g.lightTheme ? FALSE : TRUE;
        DwmSetWindowAttribute(monitorPanel.window, 20, &dark, sizeof(dark));
    }


    void CloseMonitorPanel()
    {
        if (!monitorPanel.window)
        {
            return;
        }

        if (monitorPanel.dragging >= 0)
        {
            ReleaseCapture();
        }
        monitorPanel.dragging = -1;
        monitorPanel.dragCode = 0;
        KillTimer(monitorPanel.window, kMonitorThrottleTimerId);
        monitorPanel.sliding = false;
        monitorPanel.keyboardNav = false;
        g.ddcService.CloseSession();

        ShowWindow(monitorPanel.window, SW_HIDE);
        DestroyMonitorBuffers();
        DestroyMonitorFonts();
        monitorPanel.shown = false;
        monitorPanel.reading = false;
        monitorPanel.hover = -1;
        monitorPanel.pressed = -1;
        monitorPanel.sceneDirty = true;
        KickUiAnimations();
    }


    bool EnsureMonitorWindow()
    {
        if (monitorPanel.window)
        {
            return true;
        }

        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = MonitorWindowProc;
        windowClass.hInstance = g.instance;
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = kMonitorClass;
        if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            return false;
        }

        monitorPanel.window = CreateWindowExW(
            WS_EX_TOOLWINDOW,
            kMonitorClass,
            L"显示器控制",
            WS_POPUP | WS_THICKFRAME,
            0,
            0,
            100,
            100,
            nullptr,
            nullptr,
            g.instance,
            nullptr);
        return monitorPanel.window != nullptr;
    }


    void ShowMonitorPanel()
    {
        if (monitorPanel.shown)
        {
            CloseMonitorPanel();
            return;
        }
        if (!EnsureMonitorWindow())
        {
            return;
        }

        HideFlyout();

        const RECT anchor = GetTrayIconRect();
        HMONITOR monitor = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
        UINT dpiX = 96;
        UINT dpiY = 96;
        if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
        {
            dpiX = 96;
        }
        monitorPanel.dpi = static_cast<int>(dpiX);
        EnsureMonitorFonts(monitorPanel.dpi);

        monitorPanel.reading = true;
        monitorPanel.status = L"正在读取显示器…";
        monitorPanel.statusIsError = false;
        monitorPanel.detailsExpanded = false;
        monitorPanel.dragging = -1;
        monitorPanel.hover = -1;
        monitorPanel.pressed = -1;

        HDC dc = GetDC(nullptr);
        MeasureMonitorPanel(dc);
        ReleaseDC(nullptr, dc);

        monitorPanel.target = ComputeMenuRect(
            anchor,
            monitorPanel.width,
            monitorPanel.height,
            true);
        const bool animate = SystemAnimationsEnabled();
        const int slide = animate ? Mp(10) : 0;
        monitorPanel.slideTarget = monitorPanel.target;
        monitorPanel.slideFromOffset = slide;
        // 菜单落在锚点下方（如顶部任务栏）时从上方滑下，否则从下方滑上。
        monitorPanel.slideSign =
            monitorPanel.target.top >= static_cast<int>(anchor.bottom) ? -1 : 1;
        monitorPanel.slideStart = NowSeconds();
        monitorPanel.sliding = animate;
        SetWindowPos(
            monitorPanel.window,
            HWND_TOPMOST,
            monitorPanel.target.left,
            monitorPanel.target.top + slide * monitorPanel.slideSign,
            monitorPanel.width,
            monitorPanel.height,
            SWP_NOACTIVATE);
        ApplyMonitorWindowAttributes();
        monitorPanel.liveAcrylic = ApplyAcrylicEffect(true, monitorPanel.window);

        monitorPanel.shown = true;
        monitorPanel.activated = false;
        monitorPanel.suppressed = false;
        monitorPanel.keyboardNav = false;
        monitorPanel.sceneDirty = true;

        ShowWindow(monitorPanel.window, SW_SHOW);
        SetForegroundWindow(monitorPanel.window);
        SetFocus(monitorPanel.window);
        UpdateWindow(monitorPanel.window);
        if (animate)
        {
            // 等首帧合成，再由统一 UI 帧驱动向上滑入（跟随显示器刷新率）。
            DwmFlush();
        }
        InvalidateRect(monitorPanel.window, nullptr, FALSE);
        KickUiAnimations();

        g.ddcService.OpenSession();
    }


    void ApplyDdcResult(const DdcResult& result)
    {
        g.ddcService.Snapshot(monitorPanel.monitors);
        if (monitorPanel.current >= static_cast<int>(monitorPanel.monitors.size()))
        {
            monitorPanel.current = monitorPanel.monitors.empty()
                ? 0
                : static_cast<int>(monitorPanel.monitors.size()) - 1;
        }

        switch (result.kind)
        {
        case DdcResultKind::Session:
            monitorPanel.reading = false;
            monitorPanel.status = result.ok ? L"已连接" : result.message;
            monitorPanel.statusIsError = !result.ok;
            break;

        case DdcResultKind::Backup:
            monitorPanel.status = result.message;
            monitorPanel.statusIsError = false;
            break;

        case DdcResultKind::Read:
            if (!result.ok)
            {
                monitorPanel.status = L"读取失败：" + DdcControlName(result.code);
                monitorPanel.statusIsError = true;
            }
            break;

        case DdcResultKind::Write:
            if (!result.ok)
            {
                monitorPanel.status = L"写入失败：" + DdcControlName(result.code);
                monitorPanel.statusIsError = true;
            }
            else if (!result.verified)
            {
                monitorPanel.status = L"已写入，回读不一致：" + DdcControlName(result.code);
                monitorPanel.statusIsError = true;
            }
            else
            {
                monitorPanel.status = L"已写入：" + DdcControlName(result.code);
                monitorPanel.statusIsError = false;
            }
            if (monitorPanel.dragging < 0 && monitorPanel.dragCode == result.code)
            {
                monitorPanel.dragCode = 0;
            }
            break;

        case DdcResultKind::Restore:
            monitorPanel.status = result.message;
            monitorPanel.statusIsError = !result.ok;
            break;

        default:
            monitorPanel.status = result.message;
            monitorPanel.statusIsError = true;
            break;
        }

        MonitorRefreshLayout();
        KickUiAnimations();
    }


    LRESULT CALLBACK MonitorWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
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
            if (monitorPanel.shown)
            {
                EnsureMonitorBuffers(dc);
                if (monitorPanel.bufferDc)
                {
                    const bool live = monitorPanel.liveAcrylic &&
                                      monitorPanel.paintDc && monitorPanel.maskDc &&
                                      monitorPanel.paintBits && monitorPanel.maskBits;
                    if (monitorPanel.sceneDirty ||
                        (monitorPanel.transparencyOnlyDirty && !(live && monitorPanel.layersValid)))
                    {
                        if (live)
                        {
                            const size_t bytes =
                                static_cast<size_t>((monitorPanel.bufferWidth * 3 + 3) & ~3) *
                                monitorPanel.bufferHeight;
                            std::memset(monitorPanel.paintBits, 0, bytes);
                            std::memset(monitorPanel.maskBits, 0, bytes);
                            DrawMonitorPanel(monitorPanel.paintDc, false);
                            DrawMonitorPanel(monitorPanel.maskDc, true);
                            CompositeLiveSurface(
                                monitorPanel.paintBits,
                                monitorPanel.maskBits,
                                monitorPanel.bufferBits,
                                monitorPanel.bufferWidth,
                                monitorPanel.bufferHeight);
                        }
                        else
                        {
                            if (monitorPanel.liveAcrylic)
                            {
                                monitorPanel.liveAcrylic = false;
                                ApplyAcrylicEffect(false, window);
                            }
                            DrawMonitorPanel(monitorPanel.bufferDc, false);
                            MakeMonitorOpaque();
                        }
                        monitorPanel.layersValid = live;
                        monitorPanel.sceneDirty = false;
                        monitorPanel.transparencyOnlyDirty = false;
                    }
                    else if (monitorPanel.transparencyOnlyDirty)
                    {
                        CompositeLiveSurface(
                            monitorPanel.paintBits,
                            monitorPanel.maskBits,
                            monitorPanel.bufferBits,
                            monitorPanel.bufferWidth,
                            monitorPanel.bufferHeight);
                        monitorPanel.transparencyOnlyDirty = false;
                    }
                    BitBlt(
                        dc,
                        0,
                        0,
                        monitorPanel.bufferWidth,
                        monitorPanel.bufferHeight,
                        monitorPanel.bufferDc,
                        0,
                        0,
                        SRCCOPY);
                }
            }
            EndPaint(window, &paint);
            return 0;
        }

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE)
            {
                if (monitorPanel.activated && !monitorPanel.suppressed)
                {
                    CloseMonitorPanel();
                }
            }
            else
            {
                monitorPanel.activated = true;
            }
            return 0;

        case WM_MOUSEWHEEL:
        {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (delta == 0 || monitorPanel.rows.empty())
            {
                return 0;
            }
            int steps = delta / WHEEL_DELTA;
            if (steps == 0)
            {
                steps = delta > 0 ? 1 : -1;
            }
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(window, &point);
            int index = MonitorRowAt(point);
            if (index < 0 && monitorPanel.hover >= 0 &&
                monitorPanel.hover < static_cast<int>(monitorPanel.rows.size()) &&
                PtInRect(&monitorPanel.rows[monitorPanel.hover].rect, point))
            {
                index = monitorPanel.hover;
            }
            if (index < 0)
            {
                return 0;
            }
            const MonitorRow::Kind kind = monitorPanel.rows[index].kind;
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (kind == MonitorRow::Kind::Slider)
            {
                StepMonitorValue(index, steps * (shift ? 1 : 5));
                monitorPanel.hover = index;
                monitorPanel.keyboardNav = false;
                monitorPanel.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            else if (kind == MonitorRow::Kind::Choice)
            {
                StepMonitorValue(index, steps > 0 ? 1 : -1);
                monitorPanel.hover = index;
                monitorPanel.keyboardNav = false;
                monitorPanel.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSEMOVE:
        {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (monitorPanel.dragging >= 0)
            {
                UpdateMonitorDragValue(point.x);
                return 0;
            }

            const int index = MonitorRowAt(point);
            if (index != monitorPanel.hover)
            {
                monitorPanel.hover = index;
                monitorPanel.keyboardNav = false;
                monitorPanel.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            if (!monitorPanel.trackingMouse)
            {
                TRACKMOUSEEVENT track{};
                track.cbSize = sizeof(track);
                track.dwFlags = TME_LEAVE;
                track.hwndTrack = window;
                TrackMouseEvent(&track);
                monitorPanel.trackingMouse = true;
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            monitorPanel.trackingMouse = false;
            if (monitorPanel.hover >= 0)
            {
                monitorPanel.hover = -1;
                monitorPanel.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;

        case WM_LBUTTONDOWN:
        {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int index = MonitorRowAt(point);
            if (index < 0)
            {
                return 0;
            }

            MonitorRow& row = monitorPanel.rows[index];
            if (row.kind == MonitorRow::Kind::Slider && row.enabled)
            {
                monitorPanel.dragging = index;
                monitorPanel.dragCode = row.code;
                monitorPanel.dragValue = row.value;
                monitorPanel.lastSend = 0;
                SetCapture(window);
                UpdateMonitorDragValue(point.x);
                return 0;
            }

            if (row.kind == MonitorRow::Kind::Choice && row.enabled)
            {
                const BYTE code = row.code;
                const DWORD previousValue = row.value;
                for (size_t option = 0; option < row.options.size(); ++option)
                {
                    if (!PtInRect(&row.options[option], point))
                    {
                        continue;
                    }

                    const DWORD value = row.optionValues[option];
                    if (value == previousValue)
                    {
                        return 0;
                    }

                    const DdcMonitor* monitor = CurrentMonitor();
                    if (!monitor)
                    {
                        return 0;
                    }
                    const std::wstring key = monitor->key;
                    monitorPanel.status = L"正在写入…";
                    monitorPanel.statusIsError = false;
                    monitorPanel.sceneDirty = true;
                    g.ddcService.RequestWrite(
                        key,
                        code,
                        value,
                        true,
                        ++monitorPanel.generation);
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
            }

            if (row.kind == MonitorRow::Kind::Button)
            {
                if (row.expandable)
                {
                    monitorPanel.detailsExpanded = !monitorPanel.detailsExpanded;
                    MonitorRefreshLayout();
                    return 0;
                }
                if (row.text == L"还原备份")
                {
                    const RECT anchorRect = row.rect;
                    ShowMonitorRestoreMenu(anchorRect);
                    return 0;
                }
            }

            if (row.kind == MonitorRow::Kind::Display && row.expandable)
            {
                const RECT anchorRect = row.rect;
                ShowMonitorSwitchMenu(anchorRect);
                return 0;
            }
            return 0;
        }

        case WM_LBUTTONUP:
            if (monitorPanel.dragging >= 0)
            {
                SendMonitorWrite(true);
                ReleaseCapture();
                monitorPanel.dragging = -1;
                monitorPanel.dragCode = 0;
                monitorPanel.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;

        case WM_CAPTURECHANGED:
            if (monitorPanel.dragging >= 0)
            {
                monitorPanel.dragging = -1;
                monitorPanel.dragCode = 0;
                monitorPanel.sceneDirty = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;

        case WM_KEYDOWN:
        {
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (wParam == VK_ESCAPE)
            {
                CloseMonitorPanel();
                return 0;
            }
            if (wParam == VK_TAB || wParam == VK_DOWN || wParam == VK_UP)
            {
                const bool backward = wParam == VK_UP || (wParam == VK_TAB && shift);
                const int direction = backward ? -1 : 1;
                const int from = monitorPanel.hover >= 0
                    ? monitorPanel.hover
                    : (backward ? static_cast<int>(monitorPanel.rows.size()) : -1);
                const int next = NextMonitorFocusRow(from, direction, true);
                if (next >= 0)
                {
                    FocusMonitorRow(next);
                }
                return 0;
            }
            if (wParam == VK_HOME || wParam == VK_END)
            {
                const bool home = wParam == VK_HOME;
                const int next = NextMonitorFocusRow(
                    home ? -1 : static_cast<int>(monitorPanel.rows.size()),
                    home ? 1 : -1,
                    false);
                if (next >= 0)
                {
                    FocusMonitorRow(next);
                }
                return 0;
            }
            if (monitorPanel.hover < 0 ||
                monitorPanel.hover >= static_cast<int>(monitorPanel.rows.size()))
            {
                return 0;
            }
            MonitorRow& row = monitorPanel.rows[monitorPanel.hover];
            if (wParam == VK_LEFT || wParam == VK_RIGHT)
            {
                const int direction = wParam == VK_LEFT ? -1 : 1;
                if (row.kind == MonitorRow::Kind::Slider)
                {
                    StepMonitorValue(monitorPanel.hover, direction * (shift ? 10 : 1));
                }
                else if (row.kind == MonitorRow::Kind::Choice)
                {
                    StepMonitorValue(monitorPanel.hover, direction);
                }
                return 0;
            }
            if (wParam == VK_RETURN || wParam == VK_SPACE)
            {
                if (row.kind == MonitorRow::Kind::Choice)
                {
                    StepMonitorValue(monitorPanel.hover, 1);
                }
                else if (row.kind == MonitorRow::Kind::Button)
                {
                    if (row.expandable)
                    {
                        monitorPanel.detailsExpanded = !monitorPanel.detailsExpanded;
                        MonitorRefreshLayout();
                    }
                    else if (row.text == L"还原备份")
                    {
                        const RECT anchorRect = row.rect;
                        ShowMonitorRestoreMenu(anchorRect);
                    }
                }
                else if (row.kind == MonitorRow::Kind::Display && row.expandable)
                {
                    const RECT anchorRect = row.rect;
                    ShowMonitorSwitchMenu(anchorRect);
                }
                return 0;
            }
            return 0;
        }

        case WM_TIMER:
            if (wParam == kMonitorThrottleTimerId)
            {
                KillTimer(window, kMonitorThrottleTimerId);
                if (monitorPanel.dragging >= 0)
                {
                    SendMonitorWrite(false);
                }
                return 0;
            }
            // 滑入与读取转圈动画由统一 UI 帧驱动处理。
            break;

        case WM_DPICHANGED:
        {
            monitorPanel.dpi = HIWORD(wParam);
            DestroyMonitorBuffers();
            DestroyMonitorFonts();
            EnsureMonitorFonts(monitorPanel.dpi);
            MonitorRefreshLayout();
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested)
            {
                SetWindowPos(
                    window,
                    nullptr,
                    suggested->left,
                    suggested->top,
                    suggested->right - suggested->left,
                    suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }

        case WM_CLOSE:
            CloseMonitorPanel();
            return 0;

        default:
            break;
        }

        return DefWindowProcW(window, message, wParam, lParam);
    }
}

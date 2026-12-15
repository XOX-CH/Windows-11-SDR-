// 主题、设置注册表、字体与亚克力窗口属性。
#include "app_internal.h"

namespace sdr::app
{

    int Px(int dip)
    {
        return MulDiv(dip, g.dpi, 96);
    }


    int SurfaceAlpha()
    {
        // transparency 是「透明度」：0 = 完全不透明，100 = 完全透明。
        return (100 - std::clamp(g.transparency, 0, 100)) * 255 / 100;
    }


    COLORREF BlendColor(COLORREF base, COLORREF overlay, int overlayPercent)
    {
        overlayPercent = std::clamp(overlayPercent, 0, 100);
        const int baseWeight = 100 - overlayPercent;
        const int red = (GetRValue(base) * baseWeight + GetRValue(overlay) * overlayPercent) / 100;
        const int green = (GetGValue(base) * baseWeight + GetGValue(overlay) * overlayPercent) / 100;
        const int blue = (GetBValue(base) * baseWeight + GetBValue(overlay) * overlayPercent) / 100;
        return RGB(red, green, blue);
    }



    DWORD ReadDword(const wchar_t* subkey, const wchar_t* name, DWORD fallback)
    {
        DWORD value = 0;
        DWORD size = sizeof(value);
        if (RegGetValueW(
                HKEY_CURRENT_USER,
                subkey,
                name,
                RRF_RT_REG_DWORD,
                nullptr,
                &value,
                &size) != ERROR_SUCCESS)
        {
            return fallback;
        }
        return value;
    }


    void WriteDword(const wchar_t* subkey, const wchar_t* name, DWORD value)
    {
        HKEY key = nullptr;
        if (RegCreateKeyExW(
                HKEY_CURRENT_USER,
                subkey,
                0,
                nullptr,
                0,
                KEY_SET_VALUE,
                nullptr,
                &key,
                nullptr) != ERROR_SUCCESS)
        {
            return;
        }

        RegSetValueExW(
            key,
            name,
            0,
            REG_DWORD,
            reinterpret_cast<const BYTE*>(&value),
            sizeof(value));
        RegCloseKey(key);
    }


    bool SettingsKeyExists()
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(
                HKEY_CURRENT_USER,
                L"Software\\SdrBrightnessTray",
                0,
                KEY_READ,
                &key) != ERROR_SUCCESS)
        {
            return false;
        }
        RegCloseKey(key);
        return true;
    }


    bool WriteBinary(const wchar_t* subkey, const wchar_t* name, const std::vector<BYTE>& data)
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        {
            return false;
        }

        const LONG result = RegSetValueExW(
            key,
            name,
            0,
            REG_BINARY,
            data.data(),
            static_cast<DWORD>(data.size()));
        RegCloseKey(key);
        return result == ERROR_SUCCESS;
    }


    std::wstring ReadString(const wchar_t* subkey, const wchar_t* name)
    {
        DWORD type = 0;
        DWORD size = 0;
        if (RegGetValueW(
                HKEY_CURRENT_USER,
                subkey,
                name,
                RRF_RT_REG_SZ,
                &type,
                nullptr,
                &size) != ERROR_SUCCESS ||
            size == 0)
        {
            return L"";
        }

        std::wstring value(size / sizeof(wchar_t), L'\0');
        if (RegGetValueW(
                HKEY_CURRENT_USER,
                subkey,
                name,
                RRF_RT_REG_SZ,
                &type,
                value.data(),
                &size) != ERROR_SUCCESS)
        {
            return L"";
        }

        while (!value.empty() && value.back() == L'\0')
        {
            value.pop_back();
        }
        return value;
    }


    bool ReadBinary(const wchar_t* subkey, const wchar_t* name, std::vector<BYTE>& value)
    {
        DWORD size = 0;
        if (RegGetValueW(
                HKEY_CURRENT_USER,
                subkey,
                name,
                RRF_RT_REG_BINARY,
                nullptr,
                nullptr,
                &size) != ERROR_SUCCESS ||
            size == 0)
        {
            return false;
        }

        value.resize(size);
        return RegGetValueW(
                   HKEY_CURRENT_USER,
                   subkey,
                   name,
                   RRF_RT_REG_BINARY,
                   nullptr,
                   value.data(),
                   &size) == ERROR_SUCCESS;
    }


    COLORREF ReadSystemAccent(bool lightTheme)
    {
        std::vector<BYTE> palette;
        if (ReadBinary(
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                L"AccentPalette",
                palette) &&
            palette.size() >= 32)
        {
            const size_t index = lightTheme ? 3 : 1;
            const BYTE* entry = palette.data() + index * 4;
            const COLORREF color = RGB(entry[0], entry[1], entry[2]);
            const int maximum = std::max({GetRValue(color), GetGValue(color), GetBValue(color)});
            const int minimum = std::min({GetRValue(color), GetGValue(color), GetBValue(color)});
            if (maximum >= 45 && maximum - minimum >= 20)
            {
                return color;
            }
        }

        return lightTheme ? RGB(0, 103, 192) : RGB(96, 205, 255);
    }


    // 亚克力染色与当前生效的明暗一致。
    COLORREF PanelTintColor()
    {
        return g.lightTheme ? RGB(240, 240, 240) : RGB(30, 30, 30);
    }


    void LoadTheme()
    {
        constexpr const wchar_t* personalize =
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

        const bool systemLight = ReadDword(personalize, L"AppsUseLightTheme", 0) != 0;
        g.lightTaskbar = ReadDword(personalize, L"SystemUsesLightTheme", 0) != 0;

        // 背景可在深色 / 浅色 / 跟随系统之间切换，不再随背后内容变化。
        g.lightTheme = g.panelTone == 2 ? systemLight : g.panelTone == 1;
        // 强调色按面板明暗取亮/暗两套，保证滑条、开关在灰底上的对比度。
        g.accent = ReadSystemAccent(g.lightTheme);

        if (g.lightTheme)
        {
            g.surface = RGB(240, 240, 240);
            g.surfaceHighlight = RGB(252, 252, 252);
            g.border = RGB(206, 206, 206);
            g.card = RGB(248, 248, 248);
            g.cardHover = RGB(252, 252, 252);
            g.cardBorder = RGB(212, 212, 212);
            g.badgeBackground = RGB(232, 232, 232);
            g.badgeBorder = RGB(208, 208, 208);
            g.hoverBackground = RGB(226, 226, 226);
            g.textPrimary = RGB(26, 26, 26);
            g.textSecondary = RGB(88, 88, 88);
            g.textTertiary = RGB(126, 126, 126);
            g.track = RGB(196, 196, 196);
            g.hdrDot = RGB(15, 123, 15);
            g.error = RGB(196, 43, 28);
        }
        else
        {
            g.surface = RGB(36, 36, 36);
            g.surfaceHighlight = RGB(56, 56, 56);
            g.border = RGB(76, 76, 76);
            g.card = RGB(52, 52, 52);
            g.cardHover = RGB(60, 60, 60);
            g.cardBorder = RGB(76, 76, 76);
            g.badgeBackground = RGB(62, 62, 62);
            g.badgeBorder = RGB(92, 92, 92);
            g.hoverBackground = RGB(62, 62, 62);
            g.textPrimary = RGB(255, 255, 255);
            g.textSecondary = RGB(216, 216, 216);
            g.textTertiary = RGB(184, 184, 184);
            g.track = RGB(112, 112, 112);
            g.hdrDot = RGB(108, 203, 95);
            g.error = RGB(255, 141, 141);
        }

        // 背景保持纯灰，不掺入强调色；强调色只用于滑条、开关等交互元素。
        g.surfaceTop = BlendColor(g.surface, RGB(255, 255, 255), g.lightTheme ? 3 : 4);
        g.surfaceBottom = BlendColor(g.surface, RGB(0, 0, 0), g.lightTheme ? 3 : 8);
        g.surfaceHighlight = BlendColor(g.surface, RGB(255, 255, 255), g.lightTheme ? 30 : 7);
    }


    const wchar_t* PickFace(std::initializer_list<const wchar_t*> candidates, const wchar_t* fallback)
    {
        HDC dc = GetDC(nullptr);
        if (!dc)
        {
            return fallback;
        }

        const wchar_t* chosen = fallback;
        for (const wchar_t* candidate : candidates)
        {
            LOGFONTW probe{};
            probe.lfHeight = -12;
            probe.lfWeight = FW_NORMAL;
            wcscpy_s(probe.lfFaceName, candidate);
            HFONT font = CreateFontIndirectW(&probe);
            if (!font)
            {
                continue;
            }
            HGDIOBJ old = SelectObject(dc, font);
            wchar_t actual[LF_FACESIZE]{};
            GetTextFaceW(dc, LF_FACESIZE, actual);
            SelectObject(dc, old);
            DeleteObject(font);
            if (_wcsicmp(actual, candidate) == 0)
            {
                chosen = candidate;
                break;
            }
        }

        ReleaseDC(nullptr, dc);
        return chosen;
    }


    HFONT CreateUiFont(int dipHeight, int weight, const wchar_t* face, int dpi)
    {
        if (dpi <= 0)
        {
            dpi = g.dpi;
        }
        LOGFONTW font{};
        font.lfHeight = -MulDiv(dipHeight, dpi, 96);
        font.lfWeight = weight;
        font.lfCharSet = DEFAULT_CHARSET;
        font.lfOutPrecision = OUT_TT_PRECIS;
        font.lfClipPrecision = CLIP_DEFAULT_PRECIS;
        font.lfQuality = ANTIALIASED_QUALITY;
        font.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
        wcscpy_s(font.lfFaceName, face);
        return CreateFontIndirectW(&font);
    }


    Gdiplus::Font* CreateGdiplusFont(HFONT font)
    {
        if (!g.gdiplusReady || !font)
        {
            return nullptr;
        }
        HDC dc = GetDC(g.window);
        if (!dc)
        {
            return nullptr;
        }
        auto* result = new Gdiplus::Font(dc, font);
        ReleaseDC(g.window, dc);
        if (!result || result->GetLastStatus() != Gdiplus::Ok)
        {
            delete result;
            return nullptr;
        }
        return result;
    }


    void CreateFonts()
    {
        if (g.fontTitle)
        {
            return;
        }

        // 字号阶梯：Body Strong 14 SemiBold / Body 14 / Caption 12 / Subtitle 20。
        // 中英文统一使用微软雅黑，图标仍走 Segoe Fluent Icons / MDL2。
        const wchar_t* uiFace = PickFace(
            {L"Microsoft YaHei UI", L"Microsoft YaHei"}, L"Microsoft YaHei UI");
        const wchar_t* displayFace = PickFace(
            {L"Microsoft YaHei UI", L"Microsoft YaHei"}, L"Microsoft YaHei UI");
        const wchar_t* iconFace = PickFace(
            {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}, L"Segoe MDL2 Assets");

        // Body Strong：正文尺寸下用 Text 光学尺寸（Display 是为 20px+ 设计的）
        g.fontTitle = CreateUiFont(14, FW_SEMIBOLD, uiFace);        // Body Strong
        g.fontBody = CreateUiFont(14, FW_NORMAL, uiFace);            // Body
        g.fontBodyBold = CreateUiFont(14, FW_SEMIBOLD, uiFace);      // Body Strong
        g.fontPercent = CreateUiFont(16, FW_SEMIBOLD, displayFace);  // 滑块数值
        g.fontBadge = CreateUiFont(12, FW_NORMAL, uiFace);           // Caption
        g.fontCaption = CreateUiFont(12, FW_NORMAL, uiFace);         // Caption

        g.iconSmall = CreateUiFont(13, FW_NORMAL, iconFace);
        g.iconHeader = CreateUiFont(14, FW_NORMAL, iconFace);
        g.iconBrightness = CreateUiFont(15, FW_NORMAL, iconFace);
        g.iconEmpty = CreateUiFont(18, FW_NORMAL, iconFace);
        g.iconChevron = CreateUiFont(9, FW_NORMAL, iconFace);

        g.gdipTitle = CreateGdiplusFont(g.fontTitle);
        g.gdipBody = CreateGdiplusFont(g.fontBody);
        g.gdipBodyBold = CreateGdiplusFont(g.fontBodyBold);
        g.gdipPercent = CreateGdiplusFont(g.fontPercent);
        g.gdipBadge = CreateGdiplusFont(g.fontBadge);
        g.gdipCaption = CreateGdiplusFont(g.fontCaption);
        g.gdipIconSmall = CreateGdiplusFont(g.iconSmall);
        g.gdipIconHeader = CreateGdiplusFont(g.iconHeader);
        g.gdipIconBrightness = CreateGdiplusFont(g.iconBrightness);
        g.gdipIconEmpty = CreateGdiplusFont(g.iconEmpty);
        g.gdipIconChevron = CreateGdiplusFont(g.iconChevron);
    }


    Gdiplus::Font* GdiplusFontFor(HFONT font)
    {
        if (!font)
        {
            return nullptr;
        }
        if (font == g.fontTitle) return g.gdipTitle;
        if (font == g.fontBody) return g.gdipBody;
        if (font == g.fontBodyBold) return g.gdipBodyBold;
        if (font == g.fontPercent) return g.gdipPercent;
        if (font == g.fontBadge) return g.gdipBadge;
        if (font == g.fontCaption) return g.gdipCaption;
        if (font == g.iconSmall) return g.gdipIconSmall;
        if (font == g.iconHeader) return g.gdipIconHeader;
        if (font == g.iconBrightness) return g.gdipIconBrightness;
        if (font == g.iconEmpty) return g.gdipIconEmpty;
        if (font == g.iconChevron) return g.gdipIconChevron;
        return nullptr;
    }


    void DestroyFonts()
    {
        ReleaseDWriteFormats();

        HFONT* fonts[] = {
            &g.fontTitle,
            &g.fontBody,
            &g.fontBodyBold,
            &g.fontPercent,
            &g.fontBadge,
            &g.fontCaption,
            &g.iconSmall,
            &g.iconHeader,
            &g.iconBrightness,
            &g.iconEmpty,
            &g.iconChevron};

        for (HFONT* font : fonts)
        {
            if (*font)
            {
                DeleteObject(*font);
                *font = nullptr;
            }
        }

        Gdiplus::Font** gdiFonts[] = {
            &g.gdipTitle,
            &g.gdipBody,
            &g.gdipBodyBold,
            &g.gdipPercent,
            &g.gdipBadge,
            &g.gdipIconSmall,
            &g.gdipIconHeader,
            &g.gdipIconBrightness,
            &g.gdipIconEmpty,
            &g.gdipIconChevron};

        for (Gdiplus::Font** font : gdiFonts)
        {
            delete *font;
            *font = nullptr;
        }
    }


    bool IsWindows11OrGreater()
    {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll)
        {
            return false;
        }
        auto rtlGetVersion = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
        if (!rtlGetVersion)
        {
            return false;
        }
        OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof(info);
        return rtlGetVersion(&info) == 0 && info.dwBuildNumber >= 22000;
    }


    bool TransparencyEnabled()
    {
        DWORD enabled = 1;
        DWORD size = sizeof(enabled);
        RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"EnableTransparency",
            RRF_RT_REG_DWORD,
            nullptr,
            &enabled,
            &size);
        return enabled != 0;
    }


    bool ApplyAcrylicEffect(bool enable, HWND target)
    {
        static SetWindowCompositionAttributeFn setAttribute = []() -> SetWindowCompositionAttributeFn
        {
            HMODULE user32 = GetModuleHandleW(L"user32.dll");
            return user32
                ? reinterpret_cast<SetWindowCompositionAttributeFn>(
                      GetProcAddress(user32, "SetWindowCompositionAttribute"))
                : nullptr;
        }();

        if (!target)
        {
            target = g.window;
        }
        if (!setAttribute || !target)
        {
            return false;
        }

        AccentPolicy policy{};
        if (enable && IsWindows11OrGreater() && TransparencyEnabled())
        {
            // 亚克力染色与面板底色一致，固定灰阶，不跟随背后内容。
            const COLORREF tint = PanelTintColor();
            policy.state = 4;
            policy.flags = 0x20 | 0x40 | 0x80 | 0x100;
            // 透明度 100% 时 alpha 为 0，DWM 会把它当成“无亚克力”，导致闪一下
            // 且底色突然变暗；保留 3% 的极淡染色，肉眼不可见但材质连续。
            const int acrylicAlpha = std::max(8, SurfaceAlpha());
            policy.gradientColor =
                (static_cast<DWORD>(acrylicAlpha) << 24) |
                (static_cast<DWORD>(GetBValue(tint)) << 16) |
                (static_cast<DWORD>(GetGValue(tint)) << 8) |
                static_cast<DWORD>(GetRValue(tint));
        }

        CompositionAttributeData data{19, &policy, sizeof(policy)};
        setAttribute(target, &data);
        return policy.state == 4;
    }


    void ApplyWindowAttributes()
    {
        int corner = 2;
        DwmSetWindowAttribute(g.window, 33, &corner, sizeof(corner));

        BOOL dark = g.lightTheme ? FALSE : TRUE;
        DwmSetWindowAttribute(g.window, 20, &dark, sizeof(dark));

        static HMODULE uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (uxtheme)
        {
            using SetPreferredAppModeFn = int(WINAPI*)(int);
            using FlushMenuThemesFn = void(WINAPI*)();
            using AllowDarkModeForWindowFn = BOOL(WINAPI*)(HWND, BOOL);

            auto setPreferredAppMode = reinterpret_cast<SetPreferredAppModeFn>(
                GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
            auto flushMenuThemes = reinterpret_cast<FlushMenuThemesFn>(
                GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));
            auto allowDarkModeForWindow = reinterpret_cast<AllowDarkModeForWindowFn>(
                GetProcAddress(uxtheme, MAKEINTRESOURCEA(104)));

            if (setPreferredAppMode)
            {
                setPreferredAppMode(g.lightTheme ? 3 : 2);
            }
            if (allowDarkModeForWindow)
            {
                allowDarkModeForWindow(g.window, g.lightTheme ? FALSE : TRUE);
            }
            if (flushMenuThemes)
            {
                flushMenuThemes();
            }
        }

        g.liveAcrylic = ApplyAcrylicEffect(true);
    }
}

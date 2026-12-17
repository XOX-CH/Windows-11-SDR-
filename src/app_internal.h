#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <gdiplus.h>
#include <d2d1.h>
#include <dwrite.h>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwrite.lib")

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <cwchar>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "color_temp.h"
#include "display_config.h"
#include "monitor_ddc.h"
#include "night_light.h"
#include "resource.h"
#include "sdr_log.h"
namespace sdr::app
{
    class DWriteGlyphRenderer;

    constexpr wchar_t kWindowClass[] = L"SdrBrightnessTrayNative.Window";

    constexpr wchar_t kMenuClass[] = L"SdrBrightnessTrayNative.Menu";

    constexpr wchar_t kMonitorClass[] = L"SdrBrightnessTrayNative.Monitor";

    constexpr wchar_t kWindowTitle[] = L"SDR 内容亮度";

    constexpr wchar_t kMutexName[] = L"Local\\SdrBrightnessTray.Native.Instance";

    constexpr UINT kTrayMessage = WM_APP + 1;

    constexpr UINT kShowMessage = WM_APP + 2;

    constexpr UINT kWriteResultMessage = WM_APP + 3;

    constexpr UINT kTrayIconId = 1;

    constexpr UINT_PTR kHideTimerId = 1;

    constexpr UINT_PTR kSwitchTimerId = 3;

    constexpr UINT_PTR kTrayPromoteTimerId = 4;

    constexpr UINT_PTR kEyeCareRefreshTimerId = 5;

    constexpr int kEyeCareFadeMs = 1200;

    constexpr int kSwitchAnimMs = 160;

    constexpr int kWindowWidthDip = 320;

    constexpr int kWindowHeightDip = 192;

    constexpr int kHideDelayMs = 180;


    // 面板/菜单的整体不透明度（0-100），可在右键菜单里调节。
    constexpr int kDefaultTransparency = 33;


    constexpr UINT kHotkeyModifiers = MOD_CONTROL | MOD_ALT;

    constexpr int kHotkeyToggle = 1;

    constexpr int kHotkeyUp = 2;

    constexpr int kHotkeyDown = 3;

    constexpr int kHotkeyStep = 5;

    constexpr UINT kAnimFrameMessage = WM_APP + 4;

    constexpr UINT kAnimDoneMessage = WM_APP + 5;

    constexpr UINT kDeferredMenuMessage = WM_APP + 6;

    constexpr UINT kEyeCareFadeFrameMessage = WM_APP + 7;

    constexpr UINT kEyeCareFadeDoneMessage = WM_APP + 8;

    constexpr UINT kMonitorDdcResultMessage = WM_APP + 9;

    constexpr UINT_PTR kMonitorThrottleTimerId = 6;

    constexpr UINT_PTR kProfileApplyTimerId = 7;

    constexpr UINT_PTR kTooltipTimerId = 8;

    constexpr int kTooltipDelayMs = 80;

    constexpr int kOpenAnimMs = 140;   // 与右键菜单一致

    constexpr int kCloseAnimMs = 140;

    constexpr int kOpenSlideDip = 6;   // 与右键菜单一致

    constexpr int kCloseSlideDip = 6;

    constexpr int kWheelStep = 5;

    constexpr UINT kFlashHideMs = 1400;
    constexpr UINT kUiFrameMessage = WM_APP + 10;
    constexpr int kToastVisibleMs = 2600;
    constexpr int kMonitorOpenAnimMs = 150;


    constexpr int kMenuOpen = 1000;

    constexpr int kMenuSync = 1001;

    constexpr int kMenuStartup = 1002;


    constexpr int kMenuDisplaySettings = 1003;

    constexpr int kMenuExit = 1004;

    constexpr int kMenuLutDither = 1005;

    constexpr int kMenuToneAuto = 1006;

    constexpr int kMenuToneDark = 1007;

    constexpr int kMenuToneLight = 1008;

    constexpr int kMenuMonitorControl = 1009;
    constexpr int kMenuBrightnessFade = 1010;

    constexpr int kMenuDisplayBase = 2000;


    constexpr UINT_PTR kMenuSlideTimerId = 2;

    constexpr int kMenuSlideMs = 140;

    constexpr int kMenuItemHeightDip = 32;

    constexpr int kMenuInfoHeightDip = 21;

    constexpr int kMenuSeparatorHeightDip = 9;

    constexpr int kMenuPadYDip = 6;

    constexpr int kMenuPadXDip = 8;

    constexpr int kMenuIconColumnDip = 28;


    enum Part
    {
        PartNone = 0,
        PartDisplay = 1,
        PartSlider = 2,
        PartSync = 3,
        PartEye = 4,
        PartEmptySettings = 5,
        PartWarmth = 6
    };


    struct Layout
    {
        RECT displayRow{};
        RECT sliderRow{};
        RECT sliderHit{};
        RECT track{};
        RECT percent{};
        RECT caption{};
        RECT sync{};
        RECT eyeRow{};
        RECT eyeSwitch{};
        RECT warmRow{};
        RECT warmTrack{};
        RECT warmHit{};
        RECT warmPercent{};
        RECT emptyButton{};
        RECT emptyCircle{};
        int padX = 0;
        int textX = 0;
    };


    using DwmBoostFn = HRESULT(WINAPI*)(HMONITOR monitor, double boost);


    struct AnimJob
    {
        HWND window = nullptr;
        RECT target{};
        int from = 0;
        int to = 0;
        int duration = 0;
        bool opening = false;
        unsigned generation = 0;
    };


    // 暖色淡入/淡出走独立线程，按 DwmFlush 跟随显示器刷新率，避免 30Hz 定时器造成的跳帧感。
    struct EyeFadeJob
    {
        HWND window = nullptr;
        float from = 0.0f;
        float to = 0.0f;
        int durationMs = 0;
        unsigned generation = 0;
    };


    struct GammaBase
    {
        std::wstring device;
        WORD ramp[3][256]{};
        bool valid = false;
    };


    // 已实际写入显示器的暖色 Ramp，供亮度写入后的守护线程快速恢复用。
    struct AppliedRamp
    {
        std::wstring device;
        WORD ramp[3][256]{};
    };


    struct TextCmd
    {
        RECT rect{};
        HFONT font = nullptr;
        COLORREF color = 0;
        std::wstring text;
        UINT flags = 0;
    };


    struct AppState
    {
        HINSTANCE instance = nullptr;
        HWND window = nullptr;
        UINT taskbarCreatedMessage = 0;
        SdrDisplayService displayService;
        DdcService ddcService;
        std::vector<SdrDisplay> displays;
        int currentDisplay = -1;
        int percent = 0;
        UINT32 whiteLevel = 1000;
        float sliderVisualPercent = 0.0f;
        // 实际画面亮度的浮点进度；拖动时圆球跟手，而画面亮度用它平滑追赶。
        float brightnessVisualPercent = 0.0f;
        // 亮度平滑渐变（可选开关）：用 DwmBoost 按显示帧逐帧插值，无 Gamma/LUT 阶跃。
        bool brightnessFade = true;
        bool brightnessFadeActive = false;
        bool brightnessFadeFromDrag = false;
        double brightnessFadeLastTime = 0.0;
        int brightnessFadeTargetPercent = 0;
        bool hasHdr = false;
        bool isOpen = false;
        bool exitRequested = false;
        bool lightTheme = false;
        bool lightTaskbar = false;
        int dpi = 96;
        bool settingError = false;
        int hoverPart = PartNone;
        int focusPart = PartSlider;
        int dragPart = PartNone;
        bool keyboardFocusVisible = false;
        bool dragging = false;
        bool menuOpen = false;
        // 各交互部件 0..1 的悬停/按压过渡进度（按 Part 枚举索引）。
        float partVisual[7]{};
        float toastVisual = 0.0f;
        bool toastVisible = false;
        double toastShownAt = 0.0;
        bool transparencyRepaintPending = false;
        bool layersValid = false;
        bool transparencyOnlyDirty = false;
        bool highContrast = false;
        // 由系统强调色派生的角色色：强调色（圆球/开关/焦点）、填充轨、悬停色、强调色上的文字。
        COLORREF accentSoft = RGB(52, 118, 128);
        COLORREF accentHover = RGB(80, 200, 220);
        COLORREF accentText = RGB(0, 0, 0);
        COLORREF sliderTrack = RGB(72, 72, 72);

        // 统一 UI 帧驱动：DwmFlush 跟随显示器刷新率（160Hz 等），QPC 做时间基准。
        double uiFrameLastTime = 0.0;
        std::thread uiFrameThread;
        HANDLE uiFrameWake = nullptr;
        std::atomic<bool> uiFrameActive{false};
        std::atomic<bool> uiFramePosted{false};
        std::atomic<bool> uiFrameStop{false};

        bool eyeCare = false;
        int eyeCareLevel = 50;
        // 圆球位置用浮点视觉进度，避免 0-100 整数档位导致的 2px 级阶梯跳变。
        float eyeCareVisualLevel = 50.0f;
        // 拖动色温滑块时先记状态、按显示帧合并写 Ramp，松手时再落盘。
        bool eyeCareApplyPending = false;
        bool eyeCareLevelDirty = false;
        bool textMaskMode = false;
        float transparencyVisual = 0.0f;

        IDWriteFactory* dwriteFactory = nullptr;
        IDWriteGdiInterop* dwriteGdi = nullptr;
        IDWriteBitmapRenderTarget* dwriteTarget = nullptr;
        IDWriteRenderingParams* dwriteParams = nullptr;
        IDWriteInlineObject* dwriteEllipsis = nullptr;
        DWriteGlyphRenderer* dwriteRenderer = nullptr;
        bool dwriteReady = false;
        std::map<HFONT, IDWriteTextFormat*> dwriteFormats;
        std::vector<TextCmd> textCmds;
        float eyeSwitchVisual = 0.0f;
        float eyeSwitchAnimFrom = 0.0f;
        float eyeSwitchAnimTo = 0.0f;
        double eyeSwitchAnimStart = 0.0;
        bool eyeSwitchAnimating = false;
        int transparency = kDefaultTransparency;
        // 面板背景灰阶：0 深色 / 1 浅色 / 2 跟随系统，由右键菜单选择并持久化。
        int panelTone = 0;
        bool promoteTrayOnStart = false;
        int trayPromoteAttempts = 0;
        bool lutDither = true;
        ULONGLONG lastAcrylicApply = 0;
        ULONGLONG lastMenuDismiss = 0;
        bool eyeCareFading = false;
        ULONGLONG eyeCareFadeStart = 0;
        float eyeCareFadeFrom = 0.0f;
        float eyeCareFadeTo = 0.0f;
        std::thread eyeFadeThread;
        std::mutex eyeFadeMutex;
        std::condition_variable eyeFadeCv;
        bool eyeFadeStop = false;
        bool eyeFadePending = false;
        EyeFadeJob eyeFadeJob;
        std::atomic<unsigned> eyeFadeGeneration{0};
        std::atomic<int> eyeFadeLevel10{0};
        std::atomic<bool> eyeFadeFramePosted{false};
        std::vector<GammaBase> gammaBases;
        std::vector<AppliedRamp> appliedRamps;
        std::mutex rampMutex;
        POINT showAnchor{};
        // 主面板滑入方向（单位向量）：+y 底部任务栏向上滑，-y 顶部向下滑，-x 左侧向右滑，+x 右侧向左滑。
        POINT flyoutSlide{0, 1};
        ULONGLONG lastTrayActivation = 0;
        std::wstring trayTooltip;

        DwmBoostFn dwmBoost = nullptr;
        HMONITOR currentMonitor = nullptr;

        HICON trayIcon = nullptr;
        bool trayAdded = false;
        NOTIFYICONDATAW notifyData{};
        bool trackingMouse = false;
        bool hotkeyToggle = false;
        bool hotkeyUp = false;
        bool hotkeyDown = false;
        bool flashing = false;

        bool sceneDirty = true;
        bool animating = false;
        bool animatingIn = false;
        bool closing = false;
        RECT animTarget{};
        RECT flyoutRect{};
        int renderWidth = 0;
        int renderHeight = 0;
        HDC presentDc = nullptr;
        HBITMAP presentBitmap = nullptr;
        HGDIOBJ oldPresentBitmap = nullptr;
        void* presentBits = nullptr;
        int presentWidth = 0;
        int presentHeight = 0;
        std::atomic<unsigned> animGeneration{0};
        std::atomic<int> animLatestOffset{0};
        std::atomic<bool> animFramePosted{false};

        std::thread animThread;
        std::mutex animMutex;
        std::condition_variable animCv;
        bool animStop = false;
        bool animPending = false;
        AnimJob animJob;

        std::thread writerThread;
        std::mutex writerMutex;
        std::condition_variable writerCv;
        bool writerStop = false;
        bool writerHasWork = false;
        bool writerGuard = false;
        SdrDisplay writerDisplay;
        int writerPercent = 0;
        int writerLastQueuedPercent = -1;
        UINT32 writerWhiteLevel = 1000;
        BYTE writerFinalValue = 1;

        HDC bufferDc = nullptr;
        HBITMAP bufferBitmap = nullptr;
        HGDIOBJ oldBufferBitmap = nullptr;
        void* bufferBits = nullptr;
        int bufferWidth = 0;
        int bufferHeight = 0;

        HDC paintDc = nullptr;
        HBITMAP paintBitmap = nullptr;
        HGDIOBJ oldPaintBitmap = nullptr;
        void* paintBits = nullptr;

        HDC maskDc = nullptr;
        HBITMAP maskBitmap = nullptr;
        HGDIOBJ oldMaskBitmap = nullptr;
        void* maskBits = nullptr;

        bool liveAcrylic = false;

        HDC backdropDc = nullptr;
        HBITMAP backdropBitmap = nullptr;
        HGDIOBJ oldBackdropBitmap = nullptr;
        int backdropWidth = 0;
        int backdropHeight = 0;
        bool backdropReady = false;

        HFONT fontTitle = nullptr;
        HFONT fontBody = nullptr;
        HFONT fontBodyBold = nullptr;
        HFONT fontPercent = nullptr;
        HFONT fontBadge = nullptr;
        HFONT fontCaption = nullptr;
        HFONT iconSmall = nullptr;
        HFONT iconHeader = nullptr;
        HFONT iconBrightness = nullptr;
        HFONT iconEmpty = nullptr;
        HFONT iconChevron = nullptr;

        bool gdiplusReady = false;
        Gdiplus::Font* gdipTitle = nullptr;
        Gdiplus::Font* gdipBody = nullptr;
        Gdiplus::Font* gdipBodyBold = nullptr;
        Gdiplus::Font* gdipPercent = nullptr;
        Gdiplus::Font* gdipBadge = nullptr;
        Gdiplus::Font* gdipCaption = nullptr;
        Gdiplus::Font* gdipIconSmall = nullptr;
        Gdiplus::Font* gdipIconHeader = nullptr;
        Gdiplus::Font* gdipIconBrightness = nullptr;
        Gdiplus::Font* gdipIconEmpty = nullptr;
        Gdiplus::Font* gdipIconChevron = nullptr;

        COLORREF surface = RGB(32, 32, 32);
        COLORREF surfaceTop = RGB(38, 38, 38);
        COLORREF surfaceBottom = RGB(26, 26, 26);
        COLORREF surfaceHighlight = RGB(42, 42, 42);
        COLORREF border = RGB(52, 52, 52);
        COLORREF card = RGB(43, 43, 43);
        COLORREF cardHover = RGB(50, 50, 50);
        COLORREF cardBorder = RGB(62, 62, 62);
        COLORREF badgeBackground = RGB(52, 52, 52);
        COLORREF badgeBorder = RGB(76, 76, 76);
        COLORREF hoverBackground = RGB(52, 52, 52);
        COLORREF textPrimary = RGB(255, 255, 255);
        COLORREF textSecondary = RGB(168, 168, 168);
        COLORREF textTertiary = RGB(132, 132, 132);
        COLORREF accent = RGB(96, 205, 255);
        COLORREF track = RGB(74, 74, 74);
        COLORREF hdrDot = RGB(108, 203, 95);
        COLORREF error = RGB(255, 141, 141);
    };


    // 自绘菜单：和主面板共用配色、字体与亚克力合成管线，避免系统原生菜单的灰底割裂感。
    struct MenuItem
    {
        enum class Kind
        {
            Action,
            Separator,
            Info,
            Slider
        };

        Kind kind = Kind::Action;
        int id = 0;
        std::wstring text;
        const wchar_t* glyph = nullptr;
        bool enabled = true;
        bool checked = false;
        int sliderValue = 0;
        // 只有会跳转到其他窗口的命令才收起菜单，开关类命令就地生效。
        bool closeOnClick = true;
    };


    struct MenuFonts
    {
        int dpi = 0;
        HFONT body = nullptr;
        HFONT caption = nullptr;
        HFONT icon = nullptr;
        Gdiplus::Font* gdipBody = nullptr;
        Gdiplus::Font* gdipCaption = nullptr;
        Gdiplus::Font* gdipIcon = nullptr;
    };


    struct MenuState
    {
        HWND window = nullptr;
        std::vector<MenuItem> items;
        std::vector<RECT> rows;
        int width = 0;
        int height = 0;
        int padX = 0;
        int textX = 0;
        int iconX = 0;
        int hover = -1;
        int pressed = -1;
        bool shown = false;
        bool activated = false;
        bool sceneDirty = true;
        bool layersValid = false;
        bool transparencyOnlyDirty = false;
        int result = 0;
        int dpi = 96;
        ULONGLONG lastClosed = 0;
        MenuFonts fonts;
        bool liveAcrylic = false;
        bool trackingMouse = false;
        bool draggingSlider = false;
        int sliderIndex = -1;
        RECT sliderTrack{};
        RECT sliderHit{};
        RECT target{};
        int slideFrom = 0;
        double slideStart = 0.0;
        bool sliding = false;

        HDC bufferDc = nullptr;
        HBITMAP bufferBitmap = nullptr;
        HGDIOBJ oldBufferBitmap = nullptr;
        void* bufferBits = nullptr;
        int bufferWidth = 0;
        int bufferHeight = 0;

        HDC paintDc = nullptr;
        HBITMAP paintBitmap = nullptr;
        HGDIOBJ oldPaintBitmap = nullptr;
        void* paintBits = nullptr;

        HDC maskDc = nullptr;
        HBITMAP maskBitmap = nullptr;
        HGDIOBJ oldMaskBitmap = nullptr;
        void* maskBits = nullptr;
    };


    struct MonitorRow
    {
        enum class Kind
        {
            Header,
            Display,
            Slider,
            Choice,
            Info,
            Button,
            Note,
            Separator
        };

        Kind kind = Kind::Info;
        BYTE code = 0;
        std::wstring text;
        std::wstring valueText;
        RECT rect{};
        RECT track{};
        RECT hit{};
        std::vector<RECT> options;
        std::vector<DWORD> optionValues;
        int controlIndex = -1;
        bool enabled = true;
        bool warning = false;
        bool expandable = false;
        bool expanded = false;
        DWORD value = 0;
        DWORD maxValue = 100;
    };


    struct MonitorFonts
    {
        int dpi = 0;
        HFONT title = nullptr;
        HFONT body = nullptr;
        HFONT caption = nullptr;
        Gdiplus::Font* gdipTitle = nullptr;
        Gdiplus::Font* gdipBody = nullptr;
        Gdiplus::Font* gdipCaption = nullptr;
    };


    struct MonitorPanelState
    {
        HWND window = nullptr;
        int dpi = 96;
        int width = 0;
        int height = 0;
        bool shown = false;
        bool activated = false;
        bool suppressed = false;
        bool sceneDirty = true;
        bool layersValid = false;
        bool transparencyOnlyDirty = false;
        bool liveAcrylic = false;
        bool trackingMouse = false;
        std::vector<DdcMonitor> monitors;
        int current = 0;
        std::vector<MonitorRow> rows;
        int hover = -1;
        int pressed = -1;
        int dragging = -1;
        BYTE dragCode = 0;
        DWORD dragValue = 0;
        ULONGLONG lastSend = 0;
        unsigned generation = 0;
        bool detailsExpanded = false;
        bool keyboardNav = false;
        bool sliding = false;
        int slideFromOffset = 0;
        int slideSign = 1;
        double slideStart = 0.0;
        RECT slideTarget{};
        std::wstring status;
        bool statusIsError = false;
        bool reading = false;
        RECT target{};
        MonitorFonts fonts;

        HDC bufferDc = nullptr;
        HBITMAP bufferBitmap = nullptr;
        HGDIOBJ oldBufferBitmap = nullptr;
        void* bufferBits = nullptr;
        int bufferWidth = 0;
        int bufferHeight = 0;

        HDC paintDc = nullptr;
        HBITMAP paintBitmap = nullptr;
        HGDIOBJ oldPaintBitmap = nullptr;
        void* paintBits = nullptr;

        HDC maskDc = nullptr;
        HBITMAP maskBitmap = nullptr;
        HGDIOBJ oldMaskBitmap = nullptr;
        void* maskBits = nullptr;
    };


    struct AccentPolicy
    {
        DWORD state;
        DWORD flags;
        DWORD gradientColor;
        DWORD animationId;
    };


    struct CompositionAttributeData
    {
        DWORD attribute;
        PVOID data;
        SIZE_T sizeOfData;
    };


    using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, CompositionAttributeData*);


    struct MonitorMatch
    {
        const std::wstring* gdiName;
        HMONITOR monitor;
    };


    // ---- 护眼模式：用显示器 Gamma Ramp 做暖色校正 ----

    // 系统夜间模式（Night Light）的开关状态存在 CloudStore 的 Bond 二进制里。
    // 开启护眼模式时把它关掉，避免两套暖色叠加。
    constexpr wchar_t kNightLightStateKey[] =
        L"Software\\Microsoft\\Windows\\CurrentVersion\\CloudStore\\Store\\DefaultAccount\\Current\\"
        L"default$windows.data.bluelightreduction.bluelightreductionstate\\"
        L"windows.data.bluelightreduction.bluelightreductionstate";


    constexpr wchar_t kStartupTaskName[] = L"SdrBrightnessTray";

    // ---- 全局状态（定义在 main.cpp）----
    extern AppState g;
    extern MenuState menu;
    extern MonitorPanelState monitorPanel;

    // ---- 跨翻译单元的函数声明 ----
    bool IsToneMenuId(int id);
    int ToneForMenuId(int id);
    int Px(int dip);
    int SurfaceAlpha();
    COLORREF BlendColor(COLORREF base, COLORREF overlay, int overlayPercent);
    DWORD ReadDword(const wchar_t* subkey, const wchar_t* name, DWORD fallback);
    void WriteDword(const wchar_t* subkey, const wchar_t* name, DWORD value);
    bool SettingsKeyExists();
    bool WriteBinary(const wchar_t* subkey, const wchar_t* name, const std::vector<BYTE>& data);
    std::wstring ReadString(const wchar_t* subkey, const wchar_t* name);
    bool ReadBinary(const wchar_t* subkey, const wchar_t* name, std::vector<BYTE>& value);
    COLORREF ReadSystemAccent(bool lightTheme);
    COLORREF PanelTintColor();
    void LoadTheme();
    const wchar_t* PickFace(std::initializer_list<const wchar_t*> candidates, const wchar_t* fallback);
    HFONT CreateUiFont(int dipHeight, int weight, const wchar_t* face, int dpi = 0);
    Gdiplus::Font* CreateGdiplusFont(HFONT font);
    void CreateFonts();
    Gdiplus::Font* GdiplusFontFor(HFONT font);
    void DestroyFonts();
    void DestroyMaskBuffer();
    void DestroyPaintBuffer();
    void DestroyPresentBuffer();
    void DestroyBackBuffer();
    void DestroyBackdrop();
    void BlurPixels(std::vector<uint32_t>& pixels, int width, int height, int radius, int passes);
    bool CaptureBackdrop(int screenX, int screenY, int width, int height);
    bool EnsurePresentBuffer(HDC referenceDc);
    void ScaleSurfaceToPresent(int destWidth, int destHeight);
    bool EnsureMaskBuffer(HDC referenceDc);
    bool EnsurePaintBuffer(HDC referenceDc);
    void EnsureBackBuffer(HDC referenceDc);
    void FillSolid(HDC dc, const RECT& rect, COLORREF color);
    void RoundFill(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border);
    void RoundStroke(HDC dc, const RECT& rect, int radius, COLORREF color);
    void CircleFill(HDC dc, int centerX, int centerY, int radius, COLORREF fill);
    void CircleStroke(HDC dc, int centerX, int centerY, int radius, COLORREF color);
    Gdiplus::Color GdiColor(COLORREF color);
    void RoundFillAA(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border);
    void CircleFillAA(HDC dc, int centerX, int centerY, int radius, COLORREF fill);
    int TextWidth(HDC dc, HFONT font, const wchar_t* text);
    void DrawTextCore( HDC dc, RECT rect, HFONT font, Gdiplus::Font* gdiFont, COLORREF color, const wchar_t* text, UINT flags);
    void DrawTextIn( HDC dc, RECT rect, HFONT font, COLORREF color, const wchar_t* text, UINT flags = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_HIDEPREFIX);
    IDWriteTextFormat* DWriteFormatFor(HFONT font);
    void BlendTextPixels( const RECT& rect, COLORREF color, void* destBits, int destStride, int destBpp, const BYTE* sourceBits, int sourceStride, int targetHeight, bool targetTopDown);
    void FlushText( HDC dc, int width, int height, bool maskMode, void* destBits, int destStride, int destBpp);
    void FlushUiText(HDC dc, int width, int height, bool maskMode);
    void FlushMenuText(HDC dc, int width, int height, bool maskMode);
    void ReleaseDWriteFormats();
    void InitializeDirectWrite();
    void ShutdownDirectWrite();
    std::wstring DisplayLabel(const SdrDisplay& display);
    Layout BuildLayout();
    Part HitTest(POINT point);
    void DrawFocusOutline(HDC dc, const RECT& rect, int part, int radius);
    COLORREF UiColor(COLORREF color, bool maskMode);
    void CompositeLiveSurface(void* paintBits, void* maskBits, void* outputBits, int width, int height);
    void MakeSurfaceOpaque();
    void DrawSwitch(HDC dc, const RECT& rect, float progress, float hover, bool maskMode);
    void DrawUi(HDC dc, bool maskMode);
    void InvalidateUi();
    void UpdateTrayTooltip();
    void RegisterHotkeys();
    void UnregisterHotkeys();
    HICON LoadTrayIcon();
    bool PromoteTrayIconInRegistry();
    bool AddTrayIcon();
    void RefreshTrayTheme();
    void RemoveTrayIcon();
    bool IsWindows11OrGreater();
    bool TransparencyEnabled();
    bool ApplyAcrylicEffect(bool enable, HWND target = nullptr);
    void ApplyWindowAttributes();
    bool ReadSelectedDisplayKey(std::wstring& key);
    void SaveSelectedDisplayKey(const std::wstring& key);
    BOOL CALLBACK FindMonitorCallback(HMONITOR monitor, HDC, LPRECT, LPARAM context);
    HMONITOR FindDisplayMonitor(const std::wstring& gdiName);
    void UpdateCurrentMonitor();
    bool ApplyLiveBoost(float visualPercent);
    void InitializeLiveBoost();
    void RefreshDisplays();
    void QueueBrightnessWrite(int percent, BYTE finalValue);
    void QueueBrightnessLevelWrite(int percent, UINT32 whiteLevel, BYTE finalValue);
    BYTE InteractiveCommitFinalValue();
    void SetBrightnessFade(bool enabled);
    void StepBrightnessFade(double now);
    void CancelBrightnessFade();
    void SetInteractivePercent(int percent, bool updateTooltip);
    bool DisableSystemNightLight();
    void BuildWarmRamp(const WORD* base, double level, WORD ramp[3][256]);
    void RestoreGammaRamps();
    void ApplyEyeCareRamp(float levelOverride = -1.0f);
    void EyeFadeThreadLoop();
    void StartEyeCareFadeThread();
    void StopEyeCareFadeThread();
    void StartEyeCareFade(float from, float to, int durationMs);
    void CancelEyeCareFade();
    float CurrentEyeCareLevel();
    void GuardAppliedRamp();
    void CaptureGammaDevices();
    void RefreshGammaDevices();
    bool AdoptLeftoverWarmBases();
    void ActivateEyeCare(bool fadeIn = false, float fadeFrom = 0.0f);
    void SaveEyeCareSettings();
    void CommitPendingEyeCare();
    void LoadEyeCareSettings();
    void ApplyEyeCareOnLaunch();
    void AnimateEyeSwitch();
    void ToggleEyeCare();
    void SetEyeCareLevel(int percent);
    void SetWarmthFromMouse(int mouseX);
    void BrightnessWriterLoop();
    void StartBrightnessWriter();
    void StopBrightnessWriter();
    void SyncAllDisplays();
    void SelectDisplay(int index);
    bool RunHiddenCommand(const std::wstring& commandLine);
    bool StartupTaskExists();
    void DeleteStartupTask();
    std::wstring XmlEscape(const std::wstring& text);
    bool CreateStartupTask();
    bool LegacyStartupEntryExists();
    void DeleteStartupRunEntry();
    bool WriteStartupRunEntry();
    bool StartupEnabled();
    void SetStartupEnabled(bool enabled);
    void OpenDisplaySettings();
    void StartHideTimer();
    void RefreshHoverFromCursor();
    int MenuDpi(int dip);
    void UpdateAcrylicForTransparency(bool force);
    void SaveTransparency();
    void SetTransparency(int percent, bool persist);
    void SetPanelTone(int tone);
    int MenuSliderValueFromX(int x);
    void DestroyMenuLayers();
    void DestroyMenuBuffers();
    void DestroyMenuFonts();
    void EnsureMenuFonts(int dpi);
    void EnsureMenuBuffers(HDC referenceDc);
    void MeasureMenu(HDC dc);
    void DrawMenu(HDC dc, bool maskMode);
    void MakeMenuOpaque();
    int MenuHitTest(POINT point);
    int MenuNextAction(int from, int direction);
    void CloseCustomMenu(int result, bool dismissedByFocusLoss = false);
    void HandleMenuKey(WPARAM key);
    LRESULT CALLBACK MenuWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    bool EnsureMenuWindow();
    void ApplyMenuWindowAttributes();
    RECT GetTrayIconRect();
    RECT ComputeMenuRect(const RECT& anchor, int width, int height, bool preferAbove);
    int ShowCustomMenu( std::vector<MenuItem> items, const RECT& anchor, bool preferAbove, HWND restoreWindow = nullptr);
    RECT PanelMenuAnchor();
    void ShowDisplayMenu();
    int Mp(int dip);
    void DestroyMonitorLayers();
    void DestroyMonitorBuffers();
    void DestroyMonitorFonts();
    void EnsureMonitorFonts(int dpi);
    void EnsureMonitorBuffers(HDC referenceDc);
    void MakeMonitorOpaque();
    void FlushMonitorText(HDC dc, int width, int height, bool maskMode);
    const DdcMonitor* CurrentMonitor();
    std::wstring MonitorLabel(const DdcMonitor& monitor);
    std::wstring MonitorInfoValue(const DdcControl& control);
    void MeasureMonitorPanel(HDC dc);
    void MonitorRefreshLayout();
    int MonitorRowAt(POINT point);
    void ShowMonitorRestoreMenu(const RECT& anchor);
    void ShowMonitorSwitchMenu(const RECT& anchor);
    void SendMonitorWrite(bool urgent);
    void UpdateMonitorDragValue(int mouseX);
    void DrawMonitorPanel(HDC dc, bool maskMode);
    void ApplyMonitorWindowAttributes();
    void CloseMonitorPanel();
    bool EnsureMonitorWindow();
    void ShowMonitorPanel();
    void ApplyDdcResult(const DdcResult& result);
    LRESULT CALLBACK MonitorWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void ShowMainMenu(bool fromTray);
    void PerformAction(Part part);
    double BezierComponent(double t, double control1, double control2);
    double SolveBezier(double x1, double y1, double x2, double y2, double x);
    float EaseEnter(float t);
    float EaseExit(float t);
    bool SystemAnimationsEnabled();
    void ApplyFlyoutFrame(const RECT& target, int offset);
    void MoveFlyoutTo(const RECT& target, int offset);
    void AnimThreadLoop();
    void StartAnimThread();
    void StopAnimThread();
    void StartFlyoutAnimation(bool opening, const RECT& target, int fromOffset);
    void SettleFlyoutEntrance();
    void CancelFlyoutClose();
    bool PrepareFlyout(bool refreshDisplays);
    void ShowFlyout();
    void FlashFlyout();
    void HideFlyoutImmediate();
    void HideFlyout();
    void PostHideIfInactive();
    void HideWindowForSettings();
    void ExitApplication();
    void ToggleFlyout();
    void OnHotkey(int id);
    void SetSliderFromMouse(int mouseX);
    void OnMouseMove(POINT point);
    void OnTrayMessage(LPARAM lParam);
    void MoveFocus(bool forward);
    void OnKeyDown(WPARAM key);
    void OnLeftButtonDown(POINT point);
    void OnLeftButtonUp();
    void OnMouseWheel(int delta);
    LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    bool IsBackgroundLaunch();
    bool ActivateExistingInstance();
    bool RegisterWindowClass();
    void ShowSettingToast();
    bool SuppressVisualEffects();
    double NowSeconds();
    void KickUiAnimations();
    void StartUiFrameThread();
    void StopUiFrameThread();
    COLORREF ContrastTextColor(COLORREF background);
    double ColorContrast(COLORREF a, COLORREF b);
}

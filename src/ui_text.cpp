// GDI 缓冲、模糊背景、抗锯齿绘制与 DirectWrite 文本渲染。
#include "app_internal.h"

namespace sdr::app
{

    // 把 DirectWrite 的 glyph 输出转交给位图渲染目标。
    class DWriteGlyphRenderer final : public IDWriteTextRenderer
    {
    public:
        DWriteGlyphRenderer(IDWriteBitmapRenderTarget* target, IDWriteRenderingParams* params)
            : target_(target), params_(params)
        {
        }

        void SetColor(COLORREF color)
        {
            color_ = color;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override
        {
            if (!object)
            {
                return E_INVALIDARG;
            }
            if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteTextRenderer))
            {
                *object = this;
                AddRef();
                return S_OK;
            }
            *object = nullptr;
            return E_NOINTERFACE;
        }

        ULONG STDMETHODCALLTYPE AddRef() override
        {
            return ++ref_;
        }

        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG value = --ref_;
            if (value == 0)
            {
                delete this;
            }
            return value;
        }

        HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) override
        {
            *disabled = FALSE;
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* matrix) override
        {
            *matrix = DWRITE_MATRIX{1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* pixelsPerDip) override
        {
            *pixelsPerDip = 1.0f;
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE DrawGlyphRun(
            void*,
            FLOAT baselineX,
            FLOAT baselineY,
            DWRITE_MEASURING_MODE mode,
            const DWRITE_GLYPH_RUN* glyphRun,
            const DWRITE_GLYPH_RUN_DESCRIPTION*,
            IUnknown*) override
        {
            return target_->DrawGlyphRun(
                baselineX,
                baselineY,
                mode,
                glyphRun,
                params_,
                color_,
                nullptr);
        }

        HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) override
        {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) override
        {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override
        {
            return S_OK;
        }

    private:
        ULONG ref_ = 1;
        IDWriteBitmapRenderTarget* target_ = nullptr;
        IDWriteRenderingParams* params_ = nullptr;
        COLORREF color_ = RGB(255, 255, 255);
    };


    void DestroyMaskBuffer()
    {
        g.layersValid = false;
        g.transparencyOnlyDirty = false;
        if (g.maskDc)
        {
            if (g.oldMaskBitmap)
            {
                SelectObject(g.maskDc, g.oldMaskBitmap);
                g.oldMaskBitmap = nullptr;
            }
            DeleteDC(g.maskDc);
            g.maskDc = nullptr;
        }
        if (g.maskBitmap)
        {
            DeleteObject(g.maskBitmap);
            g.maskBitmap = nullptr;
        }
        g.maskBits = nullptr;
    }


    void DestroyPaintBuffer()
    {
        g.layersValid = false;
        g.transparencyOnlyDirty = false;
        if (g.paintDc)
        {
            if (g.oldPaintBitmap)
            {
                SelectObject(g.paintDc, g.oldPaintBitmap);
                g.oldPaintBitmap = nullptr;
            }
            DeleteDC(g.paintDc);
            g.paintDc = nullptr;
        }
        if (g.paintBitmap)
        {
            DeleteObject(g.paintBitmap);
            g.paintBitmap = nullptr;
        }
        g.paintBits = nullptr;
    }


    void DestroyPresentBuffer()
    {
        if (g.presentDc)
        {
            if (g.oldPresentBitmap)
            {
                SelectObject(g.presentDc, g.oldPresentBitmap);
                g.oldPresentBitmap = nullptr;
            }
            DeleteDC(g.presentDc);
            g.presentDc = nullptr;
        }
        if (g.presentBitmap)
        {
            DeleteObject(g.presentBitmap);
            g.presentBitmap = nullptr;
        }
        g.presentBits = nullptr;
        g.presentWidth = 0;
        g.presentHeight = 0;
    }


    void DestroyBackBuffer()
    {
        g.layersValid = false;
        g.transparencyOnlyDirty = false;
        if (g.bufferDc)
        {
            if (g.oldBufferBitmap)
            {
                SelectObject(g.bufferDc, g.oldBufferBitmap);
            }
            DeleteDC(g.bufferDc);
            g.bufferDc = nullptr;
            g.oldBufferBitmap = nullptr;
        }

        if (g.bufferBitmap)
        {
            DeleteObject(g.bufferBitmap);
            g.bufferBitmap = nullptr;
        }

        g.bufferBits = nullptr;
        g.bufferWidth = 0;
        g.bufferHeight = 0;

        DestroyPresentBuffer();
        DestroyPaintBuffer();
        DestroyMaskBuffer();
    }


    void DestroyBackdrop()
    {
        if (g.backdropDc)
        {
            if (g.oldBackdropBitmap)
            {
                SelectObject(g.backdropDc, g.oldBackdropBitmap);
                g.oldBackdropBitmap = nullptr;
            }
            DeleteDC(g.backdropDc);
            g.backdropDc = nullptr;
        }
        if (g.backdropBitmap)
        {
            DeleteObject(g.backdropBitmap);
            g.backdropBitmap = nullptr;
        }
        g.backdropWidth = 0;
        g.backdropHeight = 0;
        g.backdropReady = false;
    }


    void BlurPixels(std::vector<uint32_t>& pixels, int width, int height, int radius, int passes)
    {
        if (pixels.empty() || width <= 0 || height <= 0)
        {
            return;
        }

        radius = std::clamp(radius, 1, std::min(width, height) / 2);
        std::vector<uint32_t> temp(pixels.size());
        for (int pass = 0; pass < passes; ++pass)
        {
            for (int y = 0; y < height; ++y)
            {
                for (int x = 0; x < width; ++x)
                {
                    int sumR = 0;
                    int sumG = 0;
                    int sumB = 0;
                    int count = 0;
                    for (int dx = -radius; dx <= radius; ++dx)
                    {
                        const int xx = std::clamp(x + dx, 0, width - 1);
                        const uint32_t value = pixels[static_cast<size_t>(y) * width + xx];
                        sumR += (value >> 16) & 0xFF;
                        sumG += (value >> 8) & 0xFF;
                        sumB += value & 0xFF;
                        ++count;
                    }
                    temp[static_cast<size_t>(y) * width + x] =
                        static_cast<uint32_t>((sumR / count) << 16 |
                                              (sumG / count) << 8 |
                                              (sumB / count));
                }
            }

            for (int y = 0; y < height; ++y)
            {
                for (int x = 0; x < width; ++x)
                {
                    int sumR = 0;
                    int sumG = 0;
                    int sumB = 0;
                    int count = 0;
                    for (int dy = -radius; dy <= radius; ++dy)
                    {
                        const int yy = std::clamp(y + dy, 0, height - 1);
                        const uint32_t value = temp[static_cast<size_t>(yy) * width + x];
                        sumR += (value >> 16) & 0xFF;
                        sumG += (value >> 8) & 0xFF;
                        sumB += value & 0xFF;
                        ++count;
                    }
                    pixels[static_cast<size_t>(y) * width + x] =
                        static_cast<uint32_t>((sumR / count) << 16 |
                                              (sumG / count) << 8 |
                                              (sumB / count));
                }
            }
        }
    }


    bool CaptureBackdrop(int screenX, int screenY, int width, int height)
    {
        DestroyBackdrop();
        if (width <= 0 || height <= 0)
        {
            return false;
        }

        const int smallWidth = std::max(48, width / 4);
        const int smallHeight = std::max(32, height / 4);

        BITMAPINFO smallInfo{};
        smallInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        smallInfo.bmiHeader.biWidth = smallWidth;
        smallInfo.bmiHeader.biHeight = -smallHeight;
        smallInfo.bmiHeader.biPlanes = 1;
        smallInfo.bmiHeader.biBitCount = 32;
        smallInfo.bmiHeader.biCompression = BI_RGB;

        void* smallBits = nullptr;
        HBITMAP smallBitmap = CreateDIBSection(nullptr, &smallInfo, DIB_RGB_COLORS, &smallBits, nullptr, 0);
        if (!smallBitmap || !smallBits)
        {
            return false;
        }

        HDC smallDc = CreateCompatibleDC(nullptr);
        HGDIOBJ oldSmall = SelectObject(smallDc, smallBitmap);
        HDC screenDc = GetDC(nullptr);
        bool captured = false;
        if (screenDc)
        {
            SetStretchBltMode(smallDc, HALFTONE);
            SetBrushOrgEx(smallDc, 0, 0, nullptr);
            captured = StretchBlt(
                           smallDc,
                           0,
                           0,
                           smallWidth,
                           smallHeight,
                           screenDc,
                           screenX,
                           screenY,
                           width,
                           height,
                           SRCCOPY) != FALSE;
            ReleaseDC(nullptr, screenDc);
        }

        if (!captured)
        {
            SelectObject(smallDc, oldSmall);
            DeleteDC(smallDc);
            DeleteObject(smallBitmap);
            return false;
        }

        std::vector<uint32_t> pixels(static_cast<size_t>(smallWidth) * smallHeight);
        std::memcpy(pixels.data(), smallBits, pixels.size() * sizeof(uint32_t));
        SelectObject(smallDc, oldSmall);
        DeleteDC(smallDc);
        DeleteObject(smallBitmap);

        const int radius = std::max(2, std::min(smallWidth, smallHeight) / 24);
        BlurPixels(pixels, smallWidth, smallHeight, radius, 2);

        BITMAPINFO fullInfo{};
        fullInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        fullInfo.bmiHeader.biWidth = width;
        fullInfo.bmiHeader.biHeight = -height;
        fullInfo.bmiHeader.biPlanes = 1;
        fullInfo.bmiHeader.biBitCount = 32;
        fullInfo.bmiHeader.biCompression = BI_RGB;

        void* fullBits = nullptr;
        HBITMAP fullBitmap = CreateDIBSection(nullptr, &fullInfo, DIB_RGB_COLORS, &fullBits, nullptr, 0);
        if (!fullBitmap)
        {
            return false;
        }

        HDC fullDc = CreateCompatibleDC(nullptr);
        HGDIOBJ oldFull = SelectObject(fullDc, fullBitmap);
        SetStretchBltMode(fullDc, HALFTONE);
        SetBrushOrgEx(fullDc, 0, 0, nullptr);
        StretchDIBits(
            fullDc,
            0,
            0,
            width,
            height,
            0,
            0,
            smallWidth,
            smallHeight,
            pixels.data(),
            &smallInfo,
            DIB_RGB_COLORS,
            SRCCOPY);

        BITMAPINFO tintInfo = smallInfo;
        tintInfo.bmiHeader.biWidth = 1;
        tintInfo.bmiHeader.biHeight = -1;
        void* tintBits = nullptr;
        HBITMAP tintBitmap = CreateDIBSection(nullptr, &tintInfo, DIB_RGB_COLORS, &tintBits, nullptr, 0);
        if (tintBitmap && tintBits)
        {
            const uint32_t tintPixel = (GetRValue(g.surface) << 16) |
                                       (GetGValue(g.surface) << 8) |
                                       GetBValue(g.surface);
            std::memcpy(tintBits, &tintPixel, sizeof(tintPixel));
            HDC tintDc = CreateCompatibleDC(nullptr);
            HGDIOBJ oldTint = SelectObject(tintDc, tintBitmap);
            BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(g.lightTheme ? 212 : 228), 0};
            AlphaBlend(fullDc, 0, 0, width, height, tintDc, 0, 0, 1, 1, blend);
            SelectObject(tintDc, oldTint);
            DeleteDC(tintDc);
            DeleteObject(tintBitmap);
        }

        g.backdropDc = fullDc;
        g.backdropBitmap = fullBitmap;
        g.oldBackdropBitmap = oldFull;
        g.backdropWidth = width;
        g.backdropHeight = height;
        g.backdropReady = true;
        return true;
    }


    bool EnsurePresentBuffer(HDC referenceDc)
    {
        if (g.presentDc && g.presentBitmap && g.presentBits &&
            g.presentWidth == g.bufferWidth && g.presentHeight == g.bufferHeight)
        {
            return true;
        }
        DestroyPresentBuffer();
        if (g.bufferWidth <= 0 || g.bufferHeight <= 0)
        {
            return false;
        }

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = g.bufferWidth;
        info.bmiHeader.biHeight = -g.bufferHeight;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        g.presentDc = CreateCompatibleDC(referenceDc);
        g.presentBitmap = CreateDIBSection(referenceDc, &info, DIB_RGB_COLORS, &g.presentBits, nullptr, 0);
        if (!g.presentDc || !g.presentBitmap || !g.presentBits)
        {
            DestroyPresentBuffer();
            return false;
        }
        g.oldPresentBitmap = SelectObject(g.presentDc, g.presentBitmap);
        g.presentWidth = g.bufferWidth;
        g.presentHeight = g.bufferHeight;
        return true;
    }


    // 动画期间把固定渲染面按面积加权缩放到当前窗口尺寸（含 alpha）。
    // GDI 的 HALFTONE 拉伸带锐化滤波，会在文字边缘留下虚影，这里改为纯面积平均。
    void ScaleSurfaceToPresent(int destWidth, int destHeight)
    {
        if (!g.bufferBits || !g.presentBits || g.bufferWidth <= 0 || g.bufferHeight <= 0 ||
            g.presentWidth <= 0 || destWidth <= 0 || destHeight <= 0)
        {
            return;
        }

        const auto* source = static_cast<const BYTE*>(g.bufferBits);
        auto* dest = static_cast<BYTE*>(g.presentBits);
        const int sourceStride = g.bufferWidth * 4;
        const int destStride = g.presentWidth * 4;
        const double scaleX = static_cast<double>(g.bufferWidth) / destWidth;
        const double scaleY = static_cast<double>(g.bufferHeight) / destHeight;

        for (int y = 0; y < destHeight; ++y)
        {
            const double top = y * scaleY;
            const double bottom = (y + 1) * scaleY;
            const int firstY = static_cast<int>(top);
            const int lastY = std::min(g.bufferHeight, static_cast<int>(std::ceil(bottom)));
            BYTE* destRow = dest + static_cast<size_t>(y) * destStride;

            for (int x = 0; x < destWidth; ++x)
            {
                const double left = x * scaleX;
                const double right = (x + 1) * scaleX;
                const int firstX = static_cast<int>(left);
                const int lastX = std::min(g.bufferWidth, static_cast<int>(std::ceil(right)));

                double blue = 0.0;
                double green = 0.0;
                double red = 0.0;
                double alpha = 0.0;
                double weightSum = 0.0;
                for (int sy = firstY; sy < lastY; ++sy)
                {
                    const double wy =
                        std::min(bottom, static_cast<double>(sy + 1)) -
                        std::max(top, static_cast<double>(sy));
                    if (wy <= 0.0)
                    {
                        continue;
                    }
                    const BYTE* sourceRow = source + static_cast<size_t>(sy) * sourceStride;
                    for (int sx = firstX; sx < lastX; ++sx)
                    {
                        const double wx =
                            std::min(right, static_cast<double>(sx + 1)) -
                            std::max(left, static_cast<double>(sx));
                        if (wx <= 0.0)
                        {
                            continue;
                        }
                        const double weight = wx * wy;
                        const BYTE* pixel = sourceRow + static_cast<size_t>(sx) * 4;
                        blue += pixel[0] * weight;
                        green += pixel[1] * weight;
                        red += pixel[2] * weight;
                        alpha += pixel[3] * weight;
                        weightSum += weight;
                    }
                }

                BYTE* out = destRow + static_cast<size_t>(x) * 4;
                if (weightSum > 0.0)
                {
                    out[0] = static_cast<BYTE>(std::lround(blue / weightSum));
                    out[1] = static_cast<BYTE>(std::lround(green / weightSum));
                    out[2] = static_cast<BYTE>(std::lround(red / weightSum));
                    out[3] = static_cast<BYTE>(std::lround(alpha / weightSum));
                }
                else
                {
                    out[0] = 0;
                    out[1] = 0;
                    out[2] = 0;
                    out[3] = 0;
                }
            }
        }
    }


    bool EnsureMaskBuffer(HDC referenceDc)
    {
        if (!g.liveAcrylic)
        {
            return false;
        }
        if (g.maskDc && g.maskBitmap && g.maskBits)
        {
            return true;
        }
        if (g.bufferWidth <= 0 || g.bufferHeight <= 0)
        {
            return false;
        }

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = g.bufferWidth;
        info.bmiHeader.biHeight = -g.bufferHeight;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 24;
        info.bmiHeader.biCompression = BI_RGB;

        g.maskDc = CreateCompatibleDC(referenceDc);
        g.maskBitmap = CreateDIBSection(referenceDc, &info, DIB_RGB_COLORS, &g.maskBits, nullptr, 0);
        if (!g.maskDc || !g.maskBitmap || !g.maskBits)
        {
            DestroyMaskBuffer();
            return false;
        }

        g.oldMaskBitmap = SelectObject(g.maskDc, g.maskBitmap);
        return true;
    }


    bool EnsurePaintBuffer(HDC referenceDc)
    {
        if (!g.liveAcrylic)
        {
            return false;
        }
        if (g.paintDc && g.paintBitmap && g.paintBits)
        {
            return true;
        }
        if (g.bufferWidth <= 0 || g.bufferHeight <= 0)
        {
            return false;
        }

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = g.bufferWidth;
        info.bmiHeader.biHeight = -g.bufferHeight;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 24;
        info.bmiHeader.biCompression = BI_RGB;

        g.paintDc = CreateCompatibleDC(referenceDc);
        g.paintBitmap = CreateDIBSection(referenceDc, &info, DIB_RGB_COLORS, &g.paintBits, nullptr, 0);
        if (!g.paintDc || !g.paintBitmap || !g.paintBits)
        {
            DestroyPaintBuffer();
            return false;
        }

        g.oldPaintBitmap = SelectObject(g.paintDc, g.paintBitmap);
        return true;
    }


    void EnsureBackBuffer(HDC referenceDc)
    {
        // 渲染面固定为目标尺寸。缩放动画时窗口比它小，由 WM_PAINT 整幅 StretchBlt
        // 呈现，这样得到的是等比缩放，而不是把布局挤窄、字不变小。
        const int width = Px(kWindowWidthDip);
        const int height = Px(kWindowHeightDip);
        if (width <= 0 || height <= 0)
        {
            return;
        }
        g.renderWidth = width;
        g.renderHeight = height;

        if (g.bufferDc && g.bufferBitmap && width == g.bufferWidth && height == g.bufferHeight)
        {
            if (g.liveAcrylic)
            {
                EnsurePaintBuffer(referenceDc);
                EnsureMaskBuffer(referenceDc);
            }
            return;
        }

        DestroyBackBuffer();
        g.bufferDc = CreateCompatibleDC(referenceDc);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        g.bufferBitmap = CreateDIBSection(referenceDc, &info, DIB_RGB_COLORS, &g.bufferBits, nullptr, 0);
        if (!g.bufferDc || !g.bufferBitmap || !g.bufferBits)
        {
            DestroyBackBuffer();
            return;
        }

        g.oldBufferBitmap = SelectObject(g.bufferDc, g.bufferBitmap);
        g.bufferWidth = width;
        g.bufferHeight = height;
        g.sceneDirty = true;

        if (g.liveAcrylic)
        {
            EnsurePaintBuffer(referenceDc);
            EnsureMaskBuffer(referenceDc);
        }
    }


    void FillSolid(HDC dc, const RECT& rect, COLORREF color)
    {
        SetDCBrushColor(dc, color);
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }


    void RoundFill(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border)
    {
        SetDCBrushColor(dc, fill);
        SetDCPenColor(dc, border);
        RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    }


    void RoundStroke(HDC dc, const RECT& rect, int radius, COLORREF color)
    {
        HGDIOBJ previous = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        SetDCPenColor(dc, color);
        RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
        SelectObject(dc, previous);
    }


    void CircleFill(HDC dc, int centerX, int centerY, int radius, COLORREF fill)
    {
        SetDCBrushColor(dc, fill);
        SetDCPenColor(dc, fill);
        Ellipse(dc, centerX - radius, centerY - radius, centerX + radius + 1, centerY + radius + 1);
    }


    void CircleStroke(HDC dc, int centerX, int centerY, int radius, COLORREF color)
    {
        HGDIOBJ previous = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        SetDCPenColor(dc, color);
        Ellipse(dc, centerX - radius, centerY - radius, centerX + radius + 1, centerY + radius + 1);
        SelectObject(dc, previous);
    }


    Gdiplus::Color GdiColor(COLORREF color)
    {
        return Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color));
    }


    // GDI 的 Ellipse/RoundRect 是硬边缘，开关和滑块用 GDI+ 做抗锯齿，失败时退回 GDI。
    void RoundFillAA(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border)
    {
        if (g.gdiplusReady)
        {
            Gdiplus::Graphics graphics(dc);
            if (graphics.GetLastStatus() == Gdiplus::Ok)
            {
                graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

                const Gdiplus::REAL left = static_cast<Gdiplus::REAL>(rect.left);
                const Gdiplus::REAL top = static_cast<Gdiplus::REAL>(rect.top);
                const Gdiplus::REAL width = static_cast<Gdiplus::REAL>(rect.right - rect.left);
                const Gdiplus::REAL height = static_cast<Gdiplus::REAL>(rect.bottom - rect.top);
                const Gdiplus::REAL d = static_cast<Gdiplus::REAL>(radius) * 2.0f;

                Gdiplus::GraphicsPath path;
                if (d > 0.5f && width >= d && height >= d)
                {
                    path.AddArc(left, top, d, d, 180.0f, 90.0f);
                    path.AddArc(left + width - d, top, d, d, 270.0f, 90.0f);
                    path.AddArc(left + width - d, top + height - d, d, d, 0.0f, 90.0f);
                    path.AddArc(left, top + height - d, d, d, 90.0f, 90.0f);
                    path.CloseFigure();
                }
                else
                {
                    path.AddRectangle(Gdiplus::RectF(left, top, width, height));
                }

                Gdiplus::SolidBrush brush(GdiColor(fill));
                Gdiplus::Pen pen(GdiColor(border), 1.0f);
                if (graphics.FillPath(&brush, &path) == Gdiplus::Ok &&
                    graphics.DrawPath(&pen, &path) == Gdiplus::Ok)
                {
                    return;
                }
            }
        }
        RoundFill(dc, rect, radius, fill, border);
    }


    void CircleFillAA(HDC dc, int centerX, int centerY, int radius, COLORREF fill)
    {
        if (g.gdiplusReady && radius > 0)
        {
            Gdiplus::Graphics graphics(dc);
            if (graphics.GetLastStatus() == Gdiplus::Ok)
            {
                graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                Gdiplus::SolidBrush brush(GdiColor(fill));
                const Gdiplus::REAL d = static_cast<Gdiplus::REAL>(radius * 2);
                if (graphics.FillEllipse(
                        &brush,
                        static_cast<Gdiplus::REAL>(centerX - radius),
                        static_cast<Gdiplus::REAL>(centerY - radius),
                        d,
                        d) == Gdiplus::Ok)
                {
                    return;
                }
            }
        }
        CircleFill(dc, centerX, centerY, radius, fill);
    }


    int TextWidth(HDC dc, HFONT font, const wchar_t* text)
    {
        HGDIOBJ previous = SelectObject(dc, font);
        SIZE size{};
        GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &size);
        SelectObject(dc, previous);
        return size.cx;
    }


    void DrawTextCore(
        HDC dc,
        RECT rect,
        HFONT font,
        Gdiplus::Font* gdiFont,
        COLORREF color,
        const wchar_t* text,
        UINT flags)
    {
        if (g.dwriteReady)
        {
            TextCmd cmd;
            cmd.rect = rect;
            cmd.font = font;
            cmd.color = color;
            cmd.text = text;
            cmd.flags = flags;
            g.textCmds.push_back(std::move(cmd));
            return;
        }

        if (gdiFont)
        {
            Gdiplus::Graphics graphics(dc);
            if (graphics.GetLastStatus() == Gdiplus::Ok)
            {
                // 不透明面板用 ClearType 网格拟合贴近系统文字；半透明时改用
                // 灰度抗锯齿，避免彩色亚像素在玻璃背景上出现描边。
                const bool clearType = !g.textMaskMode && SurfaceAlpha() > 200;
                graphics.SetTextRenderingHint(
                    clearType
                        ? Gdiplus::TextRenderingHintClearTypeGridFit
                        : Gdiplus::TextRenderingHintAntiAliasGridFit);
                Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
                format.SetAlignment(
                    (flags & DT_CENTER) ? Gdiplus::StringAlignmentCenter :
                    (flags & DT_RIGHT) ? Gdiplus::StringAlignmentFar :
                                         Gdiplus::StringAlignmentNear);
                format.SetLineAlignment(
                    (flags & DT_VCENTER) ? Gdiplus::StringAlignmentCenter :
                    (flags & DT_BOTTOM) ? Gdiplus::StringAlignmentFar :
                                          Gdiplus::StringAlignmentNear);
                format.SetTrimming(
                    (flags & DT_END_ELLIPSIS)
                        ? Gdiplus::StringTrimmingEllipsisCharacter
                        : Gdiplus::StringTrimmingNone);
                if (flags & DT_SINGLELINE)
                {
                    format.SetFormatFlags(format.GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap);
                }
                Gdiplus::SolidBrush brush(Gdiplus::Color(
                    255,
                    GetRValue(color),
                    GetGValue(color),
                    GetBValue(color)));
                Gdiplus::RectF layoutRect(
                    static_cast<Gdiplus::REAL>(rect.left),
                    static_cast<Gdiplus::REAL>(rect.top),
                    static_cast<Gdiplus::REAL>(rect.right - rect.left),
                    static_cast<Gdiplus::REAL>(rect.bottom - rect.top));
                graphics.DrawString(text, -1, gdiFont, layoutRect, &format, &brush);
                if (graphics.GetLastStatus() == Gdiplus::Ok)
                {
                    return;
                }
            }
        }

        HGDIOBJ previous = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        DrawTextW(dc, text, -1, &rect, flags);
        SelectObject(dc, previous);
    }


    void DrawTextIn(
        HDC dc,
        RECT rect,
        HFONT font,
        COLORREF color,
        const wchar_t* text,
        UINT flags)
    {
        DrawTextCore(dc, rect, font, GdiplusFontFor(font), color, text, flags);
    }


    IDWriteTextFormat* DWriteFormatFor(HFONT font)
    {
        if (!g.dwriteReady || !g.dwriteFactory || !font)
        {
            return nullptr;
        }

        const auto found = g.dwriteFormats.find(font);
        if (found != g.dwriteFormats.end())
        {
            return found->second;
        }

        LOGFONTW logFont{};
        if (!GetObjectW(font, sizeof(logFont), &logFont))
        {
            return nullptr;
        }

        IDWriteTextFormat* format = nullptr;
        if (FAILED(g.dwriteFactory->CreateTextFormat(
                logFont.lfFaceName,
                nullptr,
                static_cast<DWRITE_FONT_WEIGHT>(logFont.lfWeight),
                DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                static_cast<FLOAT>(std::abs(logFont.lfHeight)),
                L"zh-CN",
                &format)) ||
            !format)
        {
            return nullptr;
        }

        g.dwriteFormats[font] = format;
        return format;
    }


    // 把本轮收集到的文字统一用 DirectWrite 画到透明位图，再按覆盖率混合进目标缓冲。
    void BlendTextPixels(
        const RECT& rect,
        COLORREF color,
        void* destBits,
        int destStride,
        int destBpp,
        const BYTE* sourceBits,
        int sourceStride,
        int targetHeight,
        bool targetTopDown)
    {
        if (!destBits || !sourceBits || destBpp < 3)
        {
            return;
        }

        auto* dest = static_cast<BYTE*>(destBits);
        const int destStep = destBpp / 8;
        const int r = GetRValue(color);
        const int green = GetGValue(color);
        const int b = GetBValue(color);

        const LONG left = std::max<LONG>(0, rect.left);
        const LONG top = std::max<LONG>(0, rect.top);
        const LONG right = std::min<LONG>(rect.right, 65535);
        const LONG bottom = std::min<LONG>(rect.bottom, 65535);
        if (right <= left || bottom <= top)
        {
            return;
        }

        for (LONG y = top; y < bottom; ++y)
        {
            const int sourceY = targetTopDown ? static_cast<int>(y) : (targetHeight - 1 - static_cast<int>(y));
            const BYTE* sourceRow = sourceBits + static_cast<size_t>(sourceY) * sourceStride + left * 4;
            BYTE* destRow = dest + static_cast<size_t>(y) * destStride;
            for (LONG x = left; x < right; ++x)
            {
                const BYTE* source = sourceRow + (x - left) * 4;
                const int coverage = std::max<int>(
                    source[0], std::max<int>(source[1], source[2]));
                if (coverage == 0)
                {
                    continue;
                }

                BYTE* pixel = destRow + x * destStep;
                const int inverse = 255 - coverage;
                pixel[0] = static_cast<BYTE>((pixel[0] * inverse + b * coverage) / 255);
                pixel[1] = static_cast<BYTE>((pixel[1] * inverse + green * coverage) / 255);
                pixel[2] = static_cast<BYTE>((pixel[2] * inverse + r * coverage) / 255);
            }
        }
    }


    void FlushText(
        HDC dc,
        int width,
        int height,
        bool maskMode,
        void* destBits,
        int destStride,
        int destBpp)
    {
        if (g.textCmds.empty())
        {
            return;
        }
        if (!g.dwriteReady || !g.dwriteFactory || !g.dwriteGdi || width <= 0 || height <= 0 ||
            !destBits)
        {
            g.textCmds.clear();
            return;
        }

        if (!g.dwriteTarget)
        {
            if (FAILED(g.dwriteGdi->CreateBitmapRenderTarget(
                    dc, static_cast<UINT32>(width), static_cast<UINT32>(height), &g.dwriteTarget)) ||
                !g.dwriteTarget)
            {
                g.textCmds.clear();
                return;
            }
            // 位图渲染目标默认继承 DC 的 DPI，而我们的坐标已经是物理像素，固定 1.0。
            g.dwriteTarget->SetPixelsPerDip(1.0f);
            g.dwriteRenderer = new DWriteGlyphRenderer(g.dwriteTarget, g.dwriteParams);
        }

        SIZE size{};
        g.dwriteTarget->GetSize(&size);
        if (size.cx != width || size.cy != height)
        {
            if (FAILED(g.dwriteTarget->Resize(
                    static_cast<UINT32>(width), static_cast<UINT32>(height))))
            {
                g.textCmds.clear();
                return;
            }
        }

        HDC targetDc = g.dwriteTarget->GetMemoryDC();
        HBITMAP targetBitmap = static_cast<HBITMAP>(GetCurrentObject(targetDc, OBJ_BITMAP));
        DIBSECTION targetInfo{};
        if (!targetBitmap ||
            GetObjectW(targetBitmap, sizeof(targetInfo), &targetInfo) != sizeof(targetInfo) ||
            !targetInfo.dsBm.bmBits)
        {
            g.textCmds.clear();
            return;
        }
        auto* targetBits = static_cast<const BYTE*>(targetInfo.dsBm.bmBits);
        const int targetStride = targetInfo.dsBm.bmWidthBytes;
        // DWrite 位图渲染目标的 scan0 始终是顶行（头里即使报正高度也按顶行读）。
        const bool targetTopDown = true;

        if (!g.dwriteEllipsis && !g.textCmds.empty())
        {
            IDWriteTextFormat* anyFormat = DWriteFormatFor(g.textCmds.front().font);
            if (anyFormat)
            {
                g.dwriteFactory->CreateEllipsisTrimmingSign(anyFormat, &g.dwriteEllipsis);
            }
        }

        for (const TextCmd& cmd : g.textCmds)
        {
            IDWriteTextFormat* format = DWriteFormatFor(cmd.font);
            if (!format)
            {
                continue;
            }

            format->SetTextAlignment(
                (cmd.flags & DT_CENTER) ? DWRITE_TEXT_ALIGNMENT_CENTER :
                (cmd.flags & DT_RIGHT) ? DWRITE_TEXT_ALIGNMENT_TRAILING :
                                         DWRITE_TEXT_ALIGNMENT_LEADING);
            format->SetParagraphAlignment(
                (cmd.flags & DT_VCENTER) ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER :
                (cmd.flags & DT_BOTTOM) ? DWRITE_PARAGRAPH_ALIGNMENT_FAR :
                                          DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

            if ((cmd.flags & DT_END_ELLIPSIS) && g.dwriteEllipsis)
            {
                DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                format->SetTrimming(&trimming, g.dwriteEllipsis);
            }
            else
            {
                format->SetTrimming(nullptr, nullptr);
            }

            const FLOAT layoutWidth = static_cast<FLOAT>(
                std::max<LONG>(1, cmd.rect.right - cmd.rect.left));
            const FLOAT layoutHeight = static_cast<FLOAT>(
                std::max<LONG>(1, cmd.rect.bottom - cmd.rect.top));

            IDWriteTextLayout* layout = nullptr;
            if (FAILED(g.dwriteFactory->CreateTextLayout(
                    cmd.text.c_str(),
                    static_cast<UINT32>(cmd.text.size()),
                    format,
                    layoutWidth,
                    layoutHeight,
                    &layout)) ||
                !layout)
            {
                continue;
            }

            RECT clearRect = cmd.rect;
            clearRect.left = std::max<LONG>(0, clearRect.left);
            clearRect.top = std::max<LONG>(0, clearRect.top);
            clearRect.right = std::min<LONG>(width, clearRect.right);
            clearRect.bottom = std::min<LONG>(height, clearRect.bottom);
            if (clearRect.right > clearRect.left && clearRect.bottom > clearRect.top)
            {
                FillSolid(targetDc, clearRect, RGB(0, 0, 0));

                g.dwriteRenderer->SetColor(RGB(255, 255, 255));
                layout->Draw(
                    nullptr,
                    g.dwriteRenderer,
                    static_cast<FLOAT>(cmd.rect.left),
                    static_cast<FLOAT>(cmd.rect.top));

                const COLORREF textColor = maskMode ? RGB(255, 255, 255) : cmd.color;
                BlendTextPixels(
                    clearRect,
                    textColor,
                    destBits,
                    destStride,
                    destBpp,
                    targetBits,
                    targetStride,
                    height,
                    targetTopDown);
            }
            layout->Release();
        }

        g.textCmds.clear();
    }


    void FlushUiText(HDC dc, int width, int height, bool maskMode)
    {
        void* bits = nullptr;
        int stride = 0;
        int bpp = 0;
        if (g.liveAcrylic && g.paintBits && g.maskBits)
        {
            bits = maskMode ? g.maskBits : g.paintBits;
            stride = (width * 3 + 3) & ~3;
            bpp = 24;
        }
        else
        {
            bits = g.bufferBits;
            stride = width * 4;
            bpp = 32;
        }
        FlushText(dc, width, height, maskMode, bits, stride, bpp);
    }


    void FlushMenuText(HDC dc, int width, int height, bool maskMode)
    {
        void* bits = nullptr;
        int stride = 0;
        int bpp = 0;
        if (menu.liveAcrylic && menu.paintBits && menu.maskBits)
        {
            bits = maskMode ? menu.maskBits : menu.paintBits;
            stride = (width * 3 + 3) & ~3;
            bpp = 24;
        }
        else
        {
            bits = menu.bufferBits;
            stride = width * 4;
            bpp = 32;
        }
        FlushText(dc, width, height, maskMode, bits, stride, bpp);
    }


    void ReleaseDWriteFormats()
    {
        for (auto& pair : g.dwriteFormats)
        {
            if (pair.second)
            {
                pair.second->Release();
            }
        }
        g.dwriteFormats.clear();
    }


    void InitializeDirectWrite()
    {
        g.dwriteReady = false;
        if (FAILED(DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED,
                __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(&g.dwriteFactory))) ||
            !g.dwriteFactory)
        {
            return;
        }

        if (FAILED(g.dwriteFactory->GetGdiInterop(&g.dwriteGdi)) || !g.dwriteGdi)
        {
            return;
        }

        // 灰度抗锯齿渲染参数：clearTypeLevel=0，适合透明位图叠加。
        if (FAILED(g.dwriteFactory->CreateCustomRenderingParams(
                1.8f,
                1.0f,
                0.0f,
                DWRITE_PIXEL_GEOMETRY_FLAT,
                DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
                &g.dwriteParams)) ||
            !g.dwriteParams)
        {
            if (FAILED(g.dwriteFactory->CreateRenderingParams(&g.dwriteParams)))
            {
                return;
            }
        }

        g.dwriteReady = true;
    }


    void ShutdownDirectWrite()
    {
        ReleaseDWriteFormats();
        if (g.dwriteEllipsis)
        {
            g.dwriteEllipsis->Release();
            g.dwriteEllipsis = nullptr;
        }
        if (g.dwriteParams)
        {
            g.dwriteParams->Release();
            g.dwriteParams = nullptr;
        }
        if (g.dwriteRenderer)
        {
            g.dwriteRenderer->Release();
            g.dwriteRenderer = nullptr;
        }
        if (g.dwriteTarget)
        {
            g.dwriteTarget->Release();
            g.dwriteTarget = nullptr;
        }
        if (g.dwriteGdi)
        {
            g.dwriteGdi->Release();
            g.dwriteGdi = nullptr;
        }
        if (g.dwriteFactory)
        {
            g.dwriteFactory->Release();
            g.dwriteFactory = nullptr;
        }
        g.dwriteReady = false;
    }


    void CompositeLiveSurface(void* paintBits, void* maskBits, void* outputBits, int width, int height)
    {
        if (!paintBits || !maskBits || !outputBits || width <= 0 || height <= 0)
        {
            return;
        }

        const int stride = (width * 3 + 3) & ~3;
        auto* paint = static_cast<BYTE*>(paintBits);
        auto* mask = static_cast<BYTE*>(maskBits);
        auto* output = static_cast<BYTE*>(outputBits);
        const int scrimAlpha = SurfaceAlpha();
        const COLORREF scrim = g.surface;
        const int scrimB = GetBValue(scrim) * scrimAlpha / 255;
        const int scrimG = GetGValue(scrim) * scrimAlpha / 255;
        const int scrimR = GetRValue(scrim) * scrimAlpha / 255;

        // 查找表替代逐像素除法：inverse coverage -> 各通道叠加量与 alpha 增量。
        BYTE addB[256]{};
        BYTE addG[256]{};
        BYTE addR[256]{};
        BYTE addA[256]{};
        for (int inverse = 0; inverse < 256; ++inverse)
        {
            addB[inverse] = static_cast<BYTE>((scrimB * inverse + 127) / 255);
            addG[inverse] = static_cast<BYTE>((scrimG * inverse + 127) / 255);
            addR[inverse] = static_cast<BYTE>((scrimR * inverse + 127) / 255);
            addA[inverse] = static_cast<BYTE>((scrimAlpha * inverse + 127) / 255);
        }

        for (int y = 0; y < height; ++y)
        {
            const BYTE* paintRow = paint + y * stride;
            const BYTE* maskRow = mask + y * stride;
            BYTE* outputRow = output + y * width * 4;
            for (int x = 0; x < width; ++x)
            {
                const BYTE* paintPixel = paintRow + x * 3;
                const BYTE* maskPixel = maskRow + x * 3;
                BYTE* outputPixel = outputRow + x * 4;
                const int coverage = std::max<int>(
                    maskPixel[0],
                    std::max<int>(maskPixel[1], maskPixel[2]));
                const int inverse = 255 - coverage;
                const int blue = paintPixel[0] + addB[inverse];
                const int green = paintPixel[1] + addG[inverse];
                const int red = paintPixel[2] + addR[inverse];
                outputPixel[0] = static_cast<BYTE>(blue > 255 ? 255 : blue);
                outputPixel[1] = static_cast<BYTE>(green > 255 ? 255 : green);
                outputPixel[2] = static_cast<BYTE>(red > 255 ? 255 : red);
                outputPixel[3] = static_cast<BYTE>(coverage + addA[inverse]);
            }
        }
    }


    void MakeSurfaceOpaque()
    {
        if (!g.bufferBits || g.bufferWidth <= 0 || g.bufferHeight <= 0)
        {
            return;
        }
        auto* pixels = static_cast<BYTE*>(g.bufferBits);
        const int count = g.bufferWidth * g.bufferHeight;
        for (int i = 0; i < count; ++i)
        {
            pixels[i * 4 + 3] = 255;
        }
    }
}

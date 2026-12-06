#include <gks/display_projection.h>
#include <gks/display_redraw.h>
#include <gks/gdp.h>
#include <gks/marker.h>
#include <gks/polyline.h>
#include <gks/request_input.h>
#include <gks/raster_cell.h>
#include <gks/raster_pattern.h>
#include <gks/stroke_text.h>
#include <gks/win32_workstation.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <gks/win32_text.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <thread>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <tuple>

namespace
{
constexpr wchar_t windowClass[] = L"GKS.Workstation";

int gdiPenStyle(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DASHED: return PS_DASH;
    case GLN_DOTTED: return PS_DOT;
    case GLN_DASHDOT: return PS_DASHDOT;
    default: return PS_SOLID;
    }
}

struct MarkerRays
{
    const POINT *endpoints;
    int count;
};

// GLI's standard stroke markers are separate rays in ninths of the radius.
constexpr POINT plusRays[]{{0, 9}, {9, 0}, {0, -9}, {-9, 0}};
constexpr POINT starRays[]{{0, 9}, {9, 3}, {6, -9}, {-6, -9}, {-9, 3}};
constexpr POINT crossRays[]{{9, 9}, {9, -9}, {-9, -9}, {-9, 9}};

MarkerRays markerRays(Gint type)
{
    switch (type)
    {
    case GMK_PLUS: return {plusRays, 4};
    case GMK_STAR: return {starRays, 5};
    case GMK_DIAGONAL_CROSS: return {crossRays, 4};
    default: return {nullptr, 0};
    }
}

bool drawGliMarker(HDC target, POINT center, Gint type, Gfloat radius, Gint colorIndex)
{
    if (type == GMK_DOT)
    {
        const COLORREF color = colorIndex == 0 ? RGB(0, 0, 0) : RGB(255, 255, 255);
        return SetPixel(target, center.x, center.y, color) != CLR_INVALID;
    }

    if (type == GMK_CIRCLE)
    {
        const int r = static_cast<int>(radius);
        return Arc(target, center.x - r, center.y - r, center.x + r, center.y + r,
            center.x - r, center.y - r, center.x - r, center.y - r) != FALSE;
    }

    const MarkerRays rays = markerRays(type);
    for (int i = 0; i < rays.count; ++i)
    {
        const POINT &offset = rays.endpoints[i];
        const POINT ray[]{center, {
            static_cast<LONG>(std::floor(center.x - offset.x * (radius / 9.0) + 0.5)),
            static_cast<LONG>(std::floor(center.y - offset.y * (radius / 9.0) + 0.5))}};
        if (!Polyline(target, ray, 2))
        {
            return false;
        }
    }
    return rays.count != 0;
}

struct FillBitmap
{
    int size;
    std::uint16_t rows[16];
};

#include <gks/win32_fill_patterns.inc>

constexpr Gint hatchOffset = 108;
constexpr Gint hatchCount = 11;

const FillBitmap &selectFillBitmap(Gflinter interior, Gint index)
{
    if (interior == GHATCH)
    {
        const Gint hatch = index < 0 && index >= -hatchCount ? -index : index;
        return fillBitmaps[hatchOffset + (hatch >= 1 && hatch <= hatchCount ? hatch : 1)];
    }
    constexpr Gint bitmapCount = sizeof(fillBitmaps) / sizeof(fillBitmaps[0]);
    return fillBitmaps[index >= 1 && index < bitmapCount ? index : 1];
}

std::uint16_t patternBit(int column)
{
    // Each monochrome GDI scanline starts on a word boundary.
    return static_cast<std::uint16_t>((0x80u >> (column % 8)) << (8 * ((column % 16) / 8)));
}

HBRUSH createPatternBrush(const gks::FillArea &area, const FillBitmap &pattern,
    const gks::RasterPattern &geometry)
{
    const int stride = (geometry.width + 15) / 16;
    std::vector<std::uint16_t> bits(stride * geometry.height);
    for (int y = 0; y < geometry.height; ++y)
    {
        const std::uint16_t row = pattern.rows[y * pattern.size / geometry.height];
        for (int x = 0; x < geometry.width; ++x)
        {
            const bool background = area.indexedPattern
                ? gks::indexedPatternColor(*area.indexedPattern, geometry, x, y) == 0
                : (row & patternBit(x * pattern.size / geometry.width)) != 0;
            if (background)
            {
                bits[y * stride + x / 16] |= patternBit(x);
            }
        }
    }
    const HBITMAP bitmap = CreateBitmap(geometry.width, geometry.height, 1, 1, bits.data());
    if (!bitmap)
    {
        return nullptr;
    }
    const HBRUSH brush = CreatePatternBrush(bitmap);
    DeleteObject(bitmap);
    return brush;
}

template<typename Visitor>
bool withTopDownDib(HDC reference, int width, int height, const Visitor &visit)
{
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    const HBITMAP dib = CreateDIBSection(reference, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib)
    {
        return false;
    }

    bool success = false;
    const HDC target = CreateCompatibleDC(reference);
    if (target)
    {
        const HGDIOBJ previous = SelectObject(target, dib);
        if (previous && previous != HGDI_ERROR)
        {
            success = visit(target, static_cast<std::uint32_t *>(bits));
            SelectObject(target, previous);
        }
        DeleteDC(target);
    }
    DeleteObject(dib);
    return success;
}

class Win32Workstation : public gks::Workstation, public gks::RequestInput
{
public:
    ~Win32Workstation() override
    {
        if (window)
        {
            DestroyWindow(window);
        }
        if (originalBitmap)
        {
            SelectObject(backing, originalBitmap);
        }
        if (bitmap)
        {
            DeleteObject(bitmap);
        }
        if (backing)
        {
            DeleteDC(backing);
        }
        if (ownedPen)
        {
            DeleteObject(ownedPen);
        }
        if (ownedBrush)
        {
            DeleteObject(ownedBrush);
        }
    }

    Gwin32window windowHandle() const { return {window}; }
    unsigned penSelectionsForTest() const { return penSelections; }
    unsigned dcChangesForTest() const { return attributes.changes; }
    unsigned brushSelectionsForTest() const { return brushSelections; }

    bool setRedraw(Gint wsId, const Gdisplayredraw &registration)
    {
        if (!window)
        {
            return false;
        }
        redraw.set(wsId, registration);
        return true;
    }

    void setDisplayScale(double scale) { deviceScale = scale; }

    void notifyRegeneration() const
    {
        if (window)
        {
            redraw.notify(*this, GREDRAW_REGENERATION);
        }
    }

    bool drawNative(const Gwin32drawing &drawing)
    {
        if (!window || !backing)
        {
            return false;
        }
        const int saved = SaveDC(backing);
        if (saved == 0)
        {
            return false;
        }
        const bool ready = SelectClipRgn(backing, nullptr) != ERROR;
        if (ready)
        {
            drawing.draw(backing, drawing.context);
        }
        if (!RestoreDC(backing, saved) || !ready)
        {
            return false;
        }

        markDrawn();
        return true;
    }

    bool open()
    {
        HINSTANCE instance = GetModuleHandleW(nullptr);
        if (!registerWindowClass(instance))
        {
            return false;
        }

        constexpr DWORD style = WS_OVERLAPPEDWINDOW;
        RECT bounds{0, 0, gks::win32Width, gks::win32Height};
        if (!AdjustWindowRect(&bounds, style, FALSE))
        {
            return false;
        }

        window = CreateWindowExW(0, windowClass, L"GKS", style,
            CW_USEDEFAULT, CW_USEDEFAULT, bounds.right - bounds.left,
            bounds.bottom - bounds.top, nullptr, nullptr, instance, this);
        if (!window || !createBacking())
        {
            return false;
        }

        ShowWindow(window, SW_SHOWNOACTIVATE);
        UpdateWindow(window);
        return true;
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        const int penStyle = gdiPenStyle(lineType);
        const DWORD pixels = static_cast<DWORD>(std::lround(
            std::clamp(widthScale, 1.0f, static_cast<Gfloat>(gks::win32MaxLineWidth))));
        if (pixels > 1)
        {
            drawWidePolyline(points, transform, clip, lineType, penStyle, colorIndex, pixels);
            return;
        }
        if (penStyle != PS_SOLID && drawWithStyledPen(points, transform, penStyle, colorIndex))
        {
            return;
        }

        if (clearClip() && selectStockPen(colorIndex == 0 ? BLACK_PEN : WHITE_PEN))
        {
            // GLI draws software dash runs with the same pen as solid lines.
            drawMappedPolyline(points, transform, lineType);
        }
    }

    bool drawGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip) override
    {
        return paintGdp(curve, transform, stroke, clip, false);
    }

    bool fillGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area) override
    {
        if (area.interior != GSOLID && area.interior != GHOLLOW)
        {
            return false;
        }
        return paintGdp(curve, transform, {GLN_SOLID, area.colorIndex, 1},
            area.clip ? &*area.clip : nullptr, area.interior == GSOLID);
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex, Gfloat deviceRadius) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint device = gks::mapWorkstationPoint(center, transform, scale);
        const double x = std::round(device.x);
        const double y = height - 1 - std::round(device.y);
        const double extent = type == GMK_DOT ? 0.0 : std::ceil(deviceRadius);
        const double coordinateLimit = std::numeric_limits<LONG>::max() - extent;
        if (!(std::abs(x) <= coordinateLimit && std::abs(y) <= coordinateLimit))
        {
            return false;
        }

        const gks::MarkerPixelClip bounds =
            gks::markerPixelClip(transform, clip, scale, width, height);
        if (!bounds.intersects(x, y, extent))
        {
            return true;
        }

        if (type != GMK_DOT && !selectStockPen(colorIndex == 0 ? BLACK_PEN : WHITE_PEN))
        {
            return false;
        }
        const bool drawn = applyClip(bounds)
            && drawGliMarker(backing, {static_cast<LONG>(x), static_cast<LONG>(y)},
                type, deviceRadius, colorIndex);
        if (drawn)
        {
            markDrawn();
        }
        return drawn;
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const gks::MarkerPixelClip bounds =
            gks::markerPixelClip(transform, clip, scale, width, height);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return;
        }

        if (gks::needsAffinePattern(area))
        {
            const gks::IndexedPattern predefined = area.indexedPattern ? gks::IndexedPattern{}
                : gks::indexedRasterTile(area.styleIndex, gks::win32PredefinedPattern);
            const gks::IndexedPattern &tile = area.indexedPattern ? *area.indexedPattern : predefined;
            if (applyClip(bounds)
                && gks::drawAffinePattern(area, tile, transform, scale, height - 1, bounds,
                    [&](int x, int y, int length, Gint color) {
                        const bool foreground = color && (area.indexedPattern || area.colorIndex != 0);
                        PatBlt(backing, x, y, length, 1, foreground ? WHITENESS : BLACKNESS);
                    }))
            {
                markDrawn();
                return;
            }
        }

        const bool filled = area.interior == GSOLID || area.interior == GPATTERN
            || area.interior == GHATCH;
        if (!selectStockPen(filled ? NULL_PEN : (area.colorIndex == 0 ? BLACK_PEN : WHITE_PEN)))
        {
            return;
        }
        if (area.interior == GSOLID
            && !selectStockBrush(area.colorIndex == 0 ? BLACK_BRUSH : WHITE_BRUSH))
        {
            return;
        }
        if (!applyClip(bounds))
        {
            return;
        }
        if (!filled)
        {
            std::vector<Gpoint> closed = area.points;
            closed.push_back(closed.front());
            drawMappedPolyline(closed, transform, GLN_SOLID);
            return;
        }
        if (!attributes.select(attributes.fillMode, ALTERNATE, [&](int mode) {
                return SetPolyFillMode(backing, mode) != 0;
            }))
        {
            return;
        }

        if (area.interior != GSOLID && !selectPatternBrush(area, transform, scale))
        {
            return;
        }
        std::vector<POINT> vertices;
        if (!encodeFillVertices(area.points, transform, scale, vertices)
            || !Polygon(backing, vertices.data(), static_cast<int>(vertices.size())))
        {
            fillScanlines(area, transform, bounds, scale);
        }
        markDrawn();
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }

        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const gks::MarkerPixelClip bounds =
            gks::markerPixelClip(transform, clip, scale, width, height);
        const std::optional<gks::CellPixelRect> image =
            gks::mapCellToPixels(array.rectangle, transform, scale, height - 1, bounds);
        if (!image)
        {
            return;
        }

        // As in GLI, expand indexed cells into a 32-bit DIB and blit it.
        if (clearClip() && withTopDownDib(backing, image->width(), image->height(),
                [&](HDC source, std::uint32_t *bits) {
                    writeCellPixels(array, transform, scale, *image, bits);
                    return BitBlt(backing, image->left, image->top, image->width(),
                        image->height(), source, 0, 0, SRCCOPY) != FALSE;
                }))
        {
            markDrawn();
        }
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip,
            gks::workstationScale(transform), width, height);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return;
        }
        if (applyClip(bounds)
            && gks::drawWin32Text(backing, text, transform, height, textFont, attributes))
        {
            markDrawn();
            return;
        }

        const gks::PolylineVisitor drawStroke = [&](const std::vector<Gpoint> &points)
        {
            polyline(points, transform, GLN_SOLID, text.colorIndex, 1.0f, nullptr);
        };
        gks::forEachTextStroke(gks::win32StrokeText(text), [&](const std::vector<Gpoint> &points)
        {
            if (clip)
            {
                gks::forEachClippedPolyline(points, *clip, drawStroke);
            }
            else
            {
                drawStroke(points);
            }
        });
    }

    bool textExtent(const gks::Text &text, const Gtran &transform,
        Gextent &extent) const override
    {
        if (!gks::win32TextExtent(backing, text, transform, extent))
        {
            extent = gks::strokeTextExtent(gks::win32StrokeText(text));
        }
        return true;
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        return withTopDownDib(backing, dimensions.x, dimensions.y,
            [&](HDC target, const std::uint32_t *bits) {
                if (!BitBlt(target, 0, 0, dimensions.x, dimensions.y,
                        backing, upperLeft.x, height - 1 - upperLeft.y, SRCCOPY)
                    || !GdiFlush())
                {
                    return false;
                }
                for (Gint row = 0; row < dimensions.y; ++row)
                {
                    for (Gint column = 0; column < dimensions.x; ++column)
                    {
                        const std::size_t offset = static_cast<std::size_t>(row)
                            * dimensions.x + column;
                        colors[row * stride + column] = (bits[offset] & 0x00ffffffu) == 0
                            ? 0 : 1;
                    }
                }
                return true;
            });
    }

    bool clear(Gclrflag flag) override
    {
        if (flag == GCONDITIONALLY && !hasDrawing)
        {
            return true;
        }
        if (!clearClip() || !PatBlt(backing, 0, 0, width, height, BLACKNESS))
        {
            return false;
        }
        hasDrawing = false;
        dirty = true;
        return true;
    }

    bool prepareRegeneration(Gipoint &newSize) override
    {
        RECT client{};
        if (!window || IsIconic(window))
        {
            return true;
        }
        if (!GetClientRect(window, &client))
        {
            return false;
        }

        const int newWidth = client.right;
        const int newHeight = client.bottom;
        if (newWidth <= 0 || newHeight <= 0 || (newWidth == width && newHeight == height))
        {
            return true;
        }

        if (!replaceBitmap(newWidth, newHeight))
        {
            return false;
        }

        width = newWidth;
        height = newHeight;
        newSize = {width, height};
        return true;
    }

    bool message(const Gchar *text) override
    {
        return window && SetWindowTextA(window, text) != FALSE;
    }

    bool supportsInteractiveInput() const override { return window != nullptr; }
    gks::RequestInput *requestInput() override { return this; }

    GError changeMode(GFunction function, [[maybe_unused]] Gint device,
        Gimode mode, Gesw echo) override
    {
        if (!window)
        {
            return GERROR_IO_ERROR_WHILE_READING_WS;
        }
        continuousModes.set(function, mode, echo);
        if (!continuousModes.echoed() && !requestingInput)
        {
            restoreInputTitle();
        }
        return GERROR_NONE;
    }

    void waitForEcho() override
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }

    void setEcho(GFunction request, std::optional<gks::InputEcho> echo) override
    {
        if (inputEchoes.set(request, std::move(echo)) && window)
        {
            InvalidateRect(window, nullptr, FALSE);
            UpdateWindow(window);
        }
    }

    void stopContinuousInput() override
    {
        continuousModes = {};
        for (GFunction request : gks::inputRequests)
        {
            setEcho(request, std::nullopt);
        }
        if (!requestingInput)
        {
            restoreInputTitle();
            pendingTrigger = false;
        }
    }

    bool begin(const gks::InputPrompt &prompt) override
    {
        if (!window)
        {
            return false;
        }
        requestingInput = true;
        SetCapture(window);
        if (prompt.echo == GECHO)
        {
            requestCursor = LoadCursor(nullptr, IDC_CROSS);
            previousCursor = SetCursor(requestCursor);
            if (!prompt.initialText.empty())
            {
                echoText(prompt.initialText, prompt.initialText.size());
            }
        }
        return true;
    }

    gks::InputEvent read() override { return nextInput(true); }
    gks::InputEvent poll() override { return nextInput(false); }

    gks::InputEvent nextInput(bool blocking)
    {
        using gks::InputEventKind;
        if (pendingTrigger)
        {
            pendingTrigger = false;
            return {InputEventKind::Trigger, {}};
        }
        while (window && !interrupted)
        {
            MSG message{};
            if (blocking)
            {
                const BOOL received = GetMessageW(&message, window, 0, 0);
                if (received == -1)
                {
                    return {InputEventKind::Failed, {}};
                }
                if (!received)
                {
                    PostQuitMessage(static_cast<int>(message.wParam));
                    return {InputEventKind::Closed, {}};
                }
            }
            else if (!PeekMessageW(&message, window, 0, 0, PM_REMOVE))
            {
                return {InputEventKind::Idle, {}};
            }
            else if (message.message == WM_QUIT)
            {
                PostQuitMessage(static_cast<int>(message.wParam));
                return {InputEventKind::Closed, {}};
            }
            if (interrupted || !window)
            {
                break;
            }
            if (message.hwnd == window)
            {
                switch (message.message)
                {
                case WM_LBUTTONDOWN:
                case WM_MOUSEMOVE:
                {
                    pendingTrigger = message.message == WM_LBUTTONDOWN;
                    RECT client{};
                    GetClientRect(window, &client);
                    const Gpoint position{static_cast<Gfloat>(GET_X_LPARAM(message.lParam)),
                        static_cast<Gfloat>(client.bottom - 1 - GET_Y_LPARAM(message.lParam))};
                    return {InputEventKind::Position, gks::scaleDisplayPoint(position, 1 / deviceScale)};
                }
                case WM_RBUTTONDOWN: return {InputEventKind::Break, {}};
                case WM_KEYDOWN:
                    switch (message.wParam)
                    {
                    case VK_RETURN: return {InputEventKind::Trigger, {}};
                    case VK_ESCAPE: return {InputEventKind::Break, {}};
                    case VK_LEFT: return {InputEventKind::CursorLeft, {}};
                    case VK_RIGHT: return {InputEventKind::CursorRight, {}};
                    }
                    break;
                case WM_CHAR:
                    if (message.wParam == '\r')
                    {
                        return {InputEventKind::Trigger, {}};
                    }
                    if (message.wParam <= 127)
                    {
                        return {InputEventKind::Key, {}, static_cast<Gchar>(message.wParam)};
                    }
                    break;
                }
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return {window ? InputEventKind::Break : InputEventKind::Closed, {}};
    }

    void echoText(std::string_view text, std::size_t cursor) override
    {
        if (!window)
        {
            return;
        }
        if (!savedTitle)
        {
            const int length = GetWindowTextLengthW(window);
            std::wstring original(static_cast<std::size_t>(length) + 1, L'\0');
            const int copied = GetWindowTextW(window, original.data(), length + 1);
            original.resize(static_cast<std::size_t>(copied));
            savedTitle = std::move(original);
        }
        std::string title(text);
        title.insert(cursor, 1, '|');
        SetWindowTextA(window, title.c_str());
    }

    void end() override
    {
        requestingInput = false;
        if (window && GetCapture() == window)
        {
            ReleaseCapture();
        }
        restoreInputTitle();
        if (requestCursor)
        {
            SetCursor(previousCursor);
        }
        savedTitle.reset();
        requestCursor = nullptr;
        previousCursor = nullptr;
        interrupted = false;
        pendingTrigger = false;
    }

    bool update() override
    {
        if (window && dirty)
        {
            paintQueuedByGks = InvalidateRect(window, nullptr, FALSE) != FALSE;
            dirty = false;
        }
        MSG message{};
        while (window && !requestingInput && !continuousModes.active()
            && PeekMessageW(&message, window, 0, 0, PM_REMOVE))
        {
            DispatchMessageW(&message);
        }
        if (window)
        {
            UpdateWindow(window);
        }
        return true;
    }

private:
    void writeCellPixels(const gks::CellArray &array, const Gtran &transform, Gfloat scale,
        const gks::CellPixelRect &image, std::uint32_t *pixels) const
    {
        const gks::MarkerPixelClip bounds{static_cast<double>(image.left),
            static_cast<double>(image.right - 1), static_cast<double>(image.top),
            static_cast<double>(image.bottom - 1)};
        const std::size_t stride = image.width();
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                const std::optional<gks::CellPixelRect> cell = gks::mapCellToPixels(
                    array.cellRectangle(column, row), transform, scale, height - 1, bounds);
                if (!cell)
                {
                    continue;
                }

                const std::uint32_t color = array.colorAt(column, row) == 0 ? 0 : 0x00ffffff;
                for (int y = cell->top; y < cell->bottom; ++y)
                {
                    const std::size_t offset = (y - image.top) * stride + cell->left - image.left;
                    std::fill_n(pixels + offset, cell->width(), color);
                }
            }
        }
    }

    struct CurveBounds
    {
        RECT bounds;
        POINT start;
        POINT end;
        int direction;
    };

    std::optional<POINT> curvePixel(Gpoint point, const Gtran &transform, Gfloat scale) const
    {
        const Gpoint pixel = gks::mapWorkstationPoint(point, transform, scale);
        const double x = std::round(pixel.x);
        const double y = height - 1 - std::round(pixel.y);
        constexpr double limit = (1L << 26) - 1;
        if (!(std::abs(x) <= limit && std::abs(y) <= limit))
        {
            return std::nullopt;
        }
        return POINT{static_cast<LONG>(x), static_cast<LONG>(y)};
    }

    std::optional<CurveBounds> encodeCurveBounds(const gks::GdpPath &curve,
        const Gtran &transform, Gfloat scale) const
    {
        const std::optional<gks::AxisAlignedGdp> ellipse = gks::axisAlignedGdp(curve);
        if (!ellipse)
        {
            return std::nullopt;
        }
        const std::optional<POINT> topLeft = curvePixel(
            {static_cast<Gfloat>(curve.center.x - ellipse->radiusX),
                static_cast<Gfloat>(curve.center.y + ellipse->radiusY)}, transform, scale);
        const std::optional<POINT> bottomRight = curvePixel(
            {static_cast<Gfloat>(curve.center.x + ellipse->radiusX),
                static_cast<Gfloat>(curve.center.y - ellipse->radiusY)}, transform, scale);
        const std::optional<POINT> start = curvePixel(curve.start, transform, scale);
        const std::optional<POINT> end = curvePixel(curve.end, transform, scale);
        const bool full = curve.identifier == GGDP_CIRCLE || curve.identifier == GGDP_ELLIPSE;
        if (!topLeft || !bottomRight || !start || !end
            || topLeft->x >= bottomRight->x || topLeft->y >= bottomRight->y
            || (!full && start->x == end->x && start->y == end->y))
        {
            return std::nullopt;
        }
        return CurveBounds{{topLeft->x, topLeft->y, bottomRight->x, bottomRight->y},
            *start, *end, ellipse->sweep > 0 ? AD_COUNTERCLOCKWISE : AD_CLOCKWISE};
    }

    bool selectGdpPaint(const gks::GdpStroke &stroke, bool filled)
    {
        if (filled)
        {
            return selectStockPen(NULL_PEN)
                && selectStockBrush(stroke.color == 0 ? BLACK_BRUSH : WHITE_BRUSH);
        }
        const int style = gdiPenStyle(stroke.type);
        const DWORD pixels = static_cast<DWORD>(std::lround(
            std::clamp(stroke.width, 1.0f, static_cast<Gfloat>(gks::win32MaxLineWidth))));
        const bool pen = style == PS_SOLID && pixels == 1
            ? selectStockPen(stroke.color == 0 ? BLACK_PEN : WHITE_PEN)
            : selectNativePen(style, pixels, stroke.color);
        return pen && selectStockBrush(NULL_BRUSH)
            && attributes.selectBackgroundMode(backing, TRANSPARENT);
    }

    bool paintConic(Gint id, const CurveBounds &geometry)
    {
        const RECT &box = geometry.bounds;
        if (id == GGDP_CIRCLE || id == GGDP_ELLIPSE)
        {
            return Ellipse(backing, box.left, box.top, box.right, box.bottom) != FALSE;
        }
        if (!attributes.select(attributes.arcDirection, geometry.direction,
                [&](int direction) { return SetArcDirection(backing, direction) != 0; }))
        {
            return false;
        }
        const decltype(&Arc) command = id == GGDP_SECTOR ? Pie : id == GGDP_CHORD ? Chord : Arc;
        return command(backing, box.left, box.top, box.right, box.bottom,
            geometry.start.x, geometry.start.y, geometry.end.x, geometry.end.y) != FALSE;
    }

    bool encodeCubics(const gks::GdpPath &curve, const Gtran &transform,
        Gfloat scale, std::vector<POINT> &points) const
    {
        const std::optional<POINT> start = curvePixel(curve.cubics.front()[0], transform, scale);
        if (!start || curve.cubics.size() > (std::numeric_limits<DWORD>::max() - 1) / 3)
        {
            return false;
        }
        points.reserve(1 + 3 * curve.cubics.size());
        points.push_back(*start);
        for (const std::array<Gpoint, 4> &cubic : curve.cubics)
        {
            for (std::size_t index = 1; index < cubic.size(); ++index)
            {
                const std::optional<POINT> point = curvePixel(cubic[index], transform, scale);
                if (!point)
                {
                    return false;
                }
                points.push_back(*point);
            }
        }
        return true;
    }

    bool paintCubics(const std::vector<POINT> &points, bool closed, bool filled)
    {
        if (!BeginPath(backing))
        {
            return false;
        }
        if (!MoveToEx(backing, points.front().x, points.front().y, nullptr)
            || !PolyBezierTo(backing, points.data() + 1, static_cast<DWORD>(points.size() - 1))
            || (closed && !CloseFigure(backing)) || !EndPath(backing))
        {
            AbortPath(backing);
            return false;
        }
        const bool drawn = filled ? FillPath(backing) != FALSE : StrokePath(backing) != FALSE;
        if (!drawn)
        {
            AbortPath(backing);
        }
        return drawn;
    }

    bool paintGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip, bool filled)
    {
        const Gfloat scale = gks::workstationScale(transform);
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip, scale, width, height);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return true;
        }
        const bool cubic = !curve.cubics.empty();
        std::optional<CurveBounds> conic;
        std::vector<POINT> points;
        if (cubic)
        {
            if (!encodeCubics(curve, transform, scale, points))
            {
                return false;
            }
        }
        else
        {
            conic = encodeCurveBounds(curve, transform, scale);
            if (!conic)
            {
                return false;
            }
        }
        if (!selectGdpPaint(stroke, filled) || !applyClip(bounds))
        {
            return false;
        }
        const bool drawn = cubic
            ? (!filled || attributes.select(attributes.fillMode, ALTERNATE,
                [&](int mode) { return SetPolyFillMode(backing, mode) != 0; }))
                && paintCubics(points, curve.identifier == GGDP_CLOSED_CURVE, filled)
            : paintConic(curve.identifier, *conic);
        if (drawn)
        {
            markDrawn();
        }
        return drawn;
    }

    void drawWidePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        const Glimit *clip, Gint lineType, int penStyle, Gint colorIndex, DWORD pixels)
    {
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(
            transform, clip, gks::workstationScale(transform), width, height);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return;
        }

        Gint softwareStyle = GLN_SOLID;
        if (!selectNativePen(penStyle, pixels, colorIndex))
        {
            if (penStyle == PS_SOLID || !selectNativePen(PS_SOLID, pixels, colorIndex))
            {
                return;
            }
            softwareStyle = lineType;
        }
        if (applyClip(bounds) && attributes.selectBackgroundMode(backing, TRANSPARENT))
        {
            drawMappedPolyline(points, transform, softwareStyle);
        }
    }

    bool drawWithStyledPen(const std::vector<Gpoint> &points, const Gtran &transform,
        int penStyle, Gint colorIndex)
    {
        if (!clearClip() || !selectNativePen(penStyle, 1, colorIndex)
            || !attributes.selectBackgroundMode(backing, TRANSPARENT))
        {
            return false;
        }
        // The selected pen supplies the dash pattern.
        drawMappedPolyline(points, transform, GLN_SOLID);
        return true;
    }

    bool selectStockPen(int stock)
    {
        if (!selectPen(GetStockObject(stock), false))
        {
            return false;
        }
        nativePen.reset();
        return true;
    }

    bool selectNativePen(int style, DWORD pixels, Gint colorIndex)
    {
        const PenSettings settings{style, pixels, colorIndex == 0};
        if (nativePen == settings)
        {
            return true;
        }
        const COLORREF color = colorIndex == 0 ? RGB(0, 0, 0) : RGB(255, 255, 255);
        const LOGBRUSH brush{BS_SOLID, color, 0};
        constexpr DWORD shape = PS_GEOMETRIC | PS_ENDCAP_FLAT | PS_JOIN_ROUND;
        const HPEN pen = pixels == 1 ? CreatePen(style, 1, color)
            : ExtCreatePen(shape | static_cast<DWORD>(style), pixels, &brush, 0, nullptr);
        if (!selectPen(pen, true))
        {
            return false;
        }
        nativePen = settings;
        return true;
    }

    bool selectPen(HGDIOBJ pen, bool owned)
    {
        if (!pen)
        {
            return false;
        }
        if (selectedPen == pen)
        {
            return true;
        }
        ++penSelections;
        if (!SelectObject(backing, pen))
        {
            if (owned)
            {
                DeleteObject(pen);
            }
            return false;
        }
        if (ownedPen)
        {
            DeleteObject(ownedPen);
        }
        selectedPen = pen;
        ownedPen = owned ? pen : nullptr;
        return true;
    }

    bool selectStockBrush(int stock)
    {
        if (!selectBrush(GetStockObject(stock), false))
        {
            return false;
        }
        patternBrush.reset();
        return true;
    }

    bool selectPatternBrush(const gks::FillArea &area, const Gtran &transform, Gfloat scale)
    {
        const FillBitmap &pattern = selectFillBitmap(area.interior, area.styleIndex);
        const gks::RasterPattern geometry = area.indexedPattern
            ? gks::realizeIndexedPattern(area, transform, scale, height - 1)
            : (area.interior == GHATCH ? gks::RasterPattern{pattern.size, pattern.size, 0, 0}
                : gks::realizeRasterPattern(area, transform, scale, height - 1, pattern.size));
        const COLORREF color = area.colorIndex == 0 && !area.indexedPattern
            ? RGB(0, 0, 0) : RGB(255, 255, 255);
        if (!attributes.select(attributes.textColor, color, [&](COLORREF value) {
                return SetTextColor(backing, value) != CLR_INVALID;
            })
            || !attributes.select(attributes.backgroundColor, RGB(0, 0, 0), [&](COLORREF value) {
                return SetBkColor(backing, value) != CLR_INVALID;
            })
            || !attributes.selectBackgroundMode(backing, OPAQUE)
            || !attributes.select(brushOrigin, std::pair<int, int>{geometry.xOrigin, geometry.yOrigin},
                [&](const std::pair<int, int> &origin) {
                    return SetBrushOrgEx(backing, origin.first, origin.second, nullptr) != FALSE;
                }))
        {
            return false;
        }
        // GDI assigns the brush origin when realizing a selected brush.
        // A new origin needs a new realization even with the same bitmap.
        const BrushSettings desired{&pattern, area.indexedPattern, geometry.width, geometry.height,
            geometry.xOrigin, geometry.yOrigin, color};
        if (patternBrush == desired)
        {
            return true;
        }
        if (!selectBrush(createPatternBrush(area, pattern, geometry), true))
        {
            return false;
        }
        patternBrush = desired;
        return true;
    }

    bool selectBrush(HGDIOBJ brush, bool owned)
    {
        if (!brush)
        {
            return false;
        }
        if (selectedBrush == brush)
        {
            return true;
        }
        ++brushSelections;
        if (!SelectObject(backing, brush))
        {
            if (owned)
            {
                DeleteObject(brush);
            }
            return false;
        }
        if (ownedBrush)
        {
            DeleteObject(ownedBrush);
        }
        selectedBrush = brush;
        ownedBrush = owned ? brush : nullptr;
        return true;
    }

    void drawMappedPolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint softwareLineType)
    {
        const gks::PolylineVisitor drawRun = [&](const std::vector<Gpoint> &devicePoints)
        {
            std::vector<POINT> vertices;
            vertices.reserve(devicePoints.size());
            for (const Gpoint &point : devicePoints)
            {
                vertices.push_back({std::lround(point.x),
                    height - 1 - std::lround(point.y)});
            }
            Polyline(backing, vertices.data(), static_cast<int>(vertices.size()));
            markDrawn();
        };
        gks::forEachDevicePolyline(points, transform,
            [&](const std::vector<Gpoint> &devicePoints)
            {
                gks::forEachDashedPolyline(devicePoints, softwareLineType, drawRun);
            });
    }

    bool encodeFillVertices(const std::vector<Gpoint> &points, const Gtran &transform,
        Gfloat scale, std::vector<POINT> &vertices) const
    {
        if (points.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        {
            return false;
        }

        // Keep points within the signed range used by GDI regions.
        constexpr double coordinateLimit = (1L << 26) - 1;
        vertices.reserve(points.size());
        for (const Gpoint &point : points)
        {
            const Gpoint device = gks::mapWorkstationPoint(point, transform, scale);
            const double x = std::round(device.x);
            const double y = height - 1 - std::round(device.y);
            if (!(std::abs(x) <= coordinateLimit && std::abs(y) <= coordinateLimit))
            {
                return false;
            }
            vertices.push_back({static_cast<LONG>(x), static_cast<LONG>(y)});
        }
        return true;
    }

    void fillScanlines(const gks::FillArea &area, const Gtran &transform,
        const gks::MarkerPixelClip &bounds, Gfloat scale)
    {
        gks::forEachFillSpan(area.points, transform, area.clip ? &*area.clip : nullptr,
            [&](const std::vector<Gpoint> &span)
            {
                const Gpoint a = gks::mapWorkstationPoint(span.front(), transform, scale);
                const Gpoint b = gks::mapWorkstationPoint(span.back(), transform, scale);
                const double x = std::max(bounds.left, std::ceil(static_cast<double>(a.x)));
                const double end = std::min(bounds.right + 1, std::ceil(static_cast<double>(b.x)));
                const double y = height - 1 - std::round(a.y);
                if (x < end && y >= bounds.top && y <= bounds.bottom)
                {
                    PatBlt(backing, static_cast<int>(x), static_cast<int>(y),
                        static_cast<int>(end - x), 1, PATCOPY);
                }
            });
    }

    bool applyClip(const gks::MarkerPixelClip &bounds)
    {
        // GDI excludes the right and bottom edges.
        const std::array<int, 4> desired{static_cast<int>(bounds.left),
            static_cast<int>(bounds.top), static_cast<int>(bounds.right) + 1,
            static_cast<int>(bounds.bottom) + 1};
        return attributes.select(activeClip, desired, [&](const std::array<int, 4> &rectangle) {
            const HRGN region = CreateRectRgn(rectangle[0], rectangle[1], rectangle[2], rectangle[3]);
            if (!region)
            {
                return false;
            }
            const bool selected = SelectClipRgn(backing, region) != ERROR;
            DeleteObject(region);
            return selected;
        });
    }

    bool clearClip()
    {
        if (!activeClip)
        {
            return true;
        }
        ++attributes.changes;
        if (SelectClipRgn(backing, nullptr) == ERROR)
        {
            return false;
        }
        activeClip.reset();
        return true;
    }

    void markDrawn()
    {
        dirty = true;
        hasDrawing = true;
    }

    static bool registerWindowClass(HINSTANCE instance)
    {
        static const ATOM registered = [instance]
        {
            WNDCLASSW definition{};
            definition.lpfnWndProc = windowProc;
            definition.hInstance = instance;
            definition.lpszClassName = windowClass;
            return RegisterClassW(&definition);
        }();
        return registered != 0;
    }

    bool createBacking()
    {
        HDC device = GetDC(window);
        if (!device)
        {
            return false;
        }

        backing = CreateCompatibleDC(device);
        ReleaseDC(window, device);
        return backing && replaceBitmap(width, height) && clear(GALWAYS);
    }

    bool replaceBitmap(int newWidth, int newHeight)
    {
        HDC device = GetDC(window);
        if (!device)
        {
            return false;
        }
        HBITMAP replacement = CreateCompatibleBitmap(device, newWidth, newHeight);
        ReleaseDC(window, device);
        if (!replacement)
        {
            return false;
        }

        HGDIOBJ previous = SelectObject(backing, replacement);
        if (!previous)
        {
            DeleteObject(replacement);
            return false;
        }
        if (bitmap)
        {
            DeleteObject(bitmap);
        }
        else
        {
            originalBitmap = previous;
        }
        bitmap = replacement;
        return true;
    }

    static LRESULT CALLBACK windowProc(HWND handle, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const CREATESTRUCTW *creation = reinterpret_cast<const CREATESTRUCTW *>(lParam);
            const LONG_PTR owner = reinterpret_cast<LONG_PTR>(creation->lpCreateParams);
            SetWindowLongPtrW(handle, GWLP_USERDATA, owner);
        }

        Win32Workstation *owner =
            reinterpret_cast<Win32Workstation *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
        if (owner && owner->requestingInput)
        {
            if (message == WM_KILLFOCUS || message == WM_CAPTURECHANGED)
            {
                owner->interrupted = true;
                PostMessageW(handle, WM_NULL, 0, 0);
            }
        }
        if (owner && message == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT
            && (owner->requestCursor || owner->continuousModes.echoed()))
        {
            SetCursor(owner->requestCursor ? owner->requestCursor : LoadCursor(nullptr, IDC_CROSS));
            return TRUE;
        }
        if (owner && message == WM_PAINT)
        {
            owner->paint(handle);
            return 0;
        }
        if (owner && message == WM_NCDESTROY)
        {
            owner->window = nullptr;
            SetWindowLongPtrW(handle, GWLP_USERDATA, 0);
        }
        return DefWindowProcW(handle, message, wParam, lParam);
    }

    void paintInputEcho(HDC device, const gks::InputEcho &echo) const
    {
        const int saved = SaveDC(device);
        if (!saved)
        {
            return;
        }
        IntersectClipRect(device, static_cast<int>(std::ceil(echo.area.xmin)),
            height - 1 - static_cast<int>(std::floor(echo.area.ymax)),
            static_cast<int>(std::floor(echo.area.xmax)) + 1,
            height - static_cast<int>(std::ceil(echo.area.ymin)));
        for (const gks::EchoPath &path : echo.paths)
        {
            const DWORD pixels = static_cast<DWORD>(std::lround(std::clamp(path.line.width,
                1.0f, static_cast<Gfloat>(gks::win32MaxLineWidth))));
            const COLORREF color = path.line.color == 0 ? RGB(0, 0, 0) : RGB(255, 255, 255);
            if (path.filled)
            {
                const HBRUSH brush = CreateSolidBrush(color);
                if (brush)
                {
                    HGDIOBJ oldBrush = SelectObject(device, brush);
                    HGDIOBJ oldPen = SelectObject(device, GetStockObject(NULL_PEN));
                    std::vector<POINT> points;
                    points.reserve(path.points.size());
                    for (const Gpoint &point : path.points)
                    {
                        points.push_back({std::lround(point.x), height - 1 - std::lround(point.y)});
                    }
                    Polygon(device, points.data(), static_cast<int>(points.size()));
                    SelectObject(device, oldPen);
                    SelectObject(device, oldBrush);
                    DeleteObject(brush);
                }
                continue;
            }
            const int style = gdiPenStyle(path.line.type);
            const LOGBRUSH brush{BS_SOLID, color, 0};
            const HPEN pen = pixels == 1 ? CreatePen(style, 1, color)
                : ExtCreatePen(PS_GEOMETRIC | PS_ENDCAP_FLAT | PS_JOIN_ROUND | style,
                    pixels, &brush, 0, nullptr);
            if (!pen)
            {
                continue;
            }
            if (HGDIOBJ previous = SelectObject(device, pen))
            {
                SetBkMode(device, TRANSPARENT);
                gks::forEachClippedPolyline(path.points, echo.area, [&](const std::vector<Gpoint> &run) {
                    std::vector<POINT> points;
                    points.reserve(run.size());
                    for (const Gpoint &point : run)
                    {
                        points.push_back({std::lround(point.x), height - 1 - std::lround(point.y)});
                    }
                    Polyline(device, points.data(), static_cast<int>(points.size()));
                });
                SelectObject(device, previous);
            }
            DeleteObject(pen);
        }
        for (const gks::EchoRectangle &rectangle : echo.rectangles)
        {
            const gks::IndexedPattern tile = rectangle.fill.interior == GPATTERN && !rectangle.pattern
                ? gks::indexedRasterTile(rectangle.fill.style, gks::win32PredefinedPattern)
                : gks::IndexedPattern{};
            const gks::IndexedPattern *pattern = rectangle.pattern ? rectangle.pattern.get()
                : (tile.colors.empty() ? nullptr : &tile);
            gks::drawEchoRectangle(rectangle, pattern, echo.area, height - 1,
                [&](int x, int y, int length, Gint color) {
                    PatBlt(device, x, y, length, 1, color ? WHITENESS : BLACKNESS);
                });
        }
        if (!echo.labels.empty())
        {
            SelectObject(device, GetStockObject(DEFAULT_GUI_FONT));
            SetBkMode(device, TRANSPARENT);
            SetTextColor(device, RGB(255, 255, 255));
            for (const gks::EchoLabel &label : echo.labels)
            {
                TextOutA(device, static_cast<int>(std::lround(label.anchor.x)),
                    height - 1 - static_cast<int>(std::lround(label.anchor.y)),
                    label.text.data(), static_cast<int>(label.text.size()));
            }
        }
        RestoreDC(device, saved);
    }

    void paint(HWND handle)
    {
        const bool presentation = std::exchange(paintQueuedByGks, false);
        PAINTSTRUCT paintState{};
        HDC device = BeginPaint(handle, &paintState);
        if (device && originalBitmap)
        {
            BitBlt(device, 0, 0, width, height, backing, 0, 0, SRCCOPY);
            for (const std::optional<gks::InputEcho> &echo : inputEchoes.values())
            {
                if (echo)
                {
                    gks::paintDisplayEcho(*echo, deviceScale,
                        [&](const gks::InputEcho &projected) { paintInputEcho(device, projected); });
                }
            }
        }
        EndPaint(handle, &paintState);
        if (device && !presentation)
        {
            redraw.notify(*this, GREDRAW_EXPOSURE);
        }
    }

    std::optional<std::wstring> savedTitle;
    HCURSOR requestCursor = nullptr;
    HCURSOR previousCursor = nullptr;
    void restoreInputTitle()
    {
        if (window && savedTitle)
        {
            SetWindowTextW(window, savedTitle->c_str());
        }
        savedTitle.reset();
    }

    gks::InputEchoes inputEchoes;
    gks::ContinuousInputModes continuousModes;
    bool requestingInput = false;
    bool interrupted = false;
    bool pendingTrigger = false;
    HWND window = nullptr;
    using PenSettings = std::tuple<int, DWORD, bool>;
    std::optional<PenSettings> nativePen;
    HGDIOBJ selectedPen = nullptr;
    HGDIOBJ ownedPen = nullptr;
    using BrushSettings = std::tuple<const FillBitmap *,
        std::shared_ptr<const gks::IndexedPattern>, int, int, int, int, COLORREF>;
    std::optional<BrushSettings> patternBrush;
    std::optional<std::pair<int, int>> brushOrigin;
    HGDIOBJ selectedBrush = nullptr;
    HGDIOBJ ownedBrush = nullptr;
    unsigned penSelections = 0;
    unsigned brushSelections = 0;
    gks::Win32FontCache textFont;
    gks::Win32DcAttributes attributes;
    std::optional<std::array<int, 4>> activeClip;
    HDC backing = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ originalBitmap = nullptr;
    int width = gks::win32Width;
    int height = gks::win32Height;
    bool hasDrawing = false;
    bool dirty = false;
    bool paintQueuedByGks = false;
    gks::DisplayRedrawNotifier redraw;
    double deviceScale = 1;
};
} // namespace

Gwin32window gks::win32Window(const Workstation &workstation)
{
    return static_cast<const Win32Workstation &>(workstation).windowHandle();
}

void gks::setWin32DisplayScale(Workstation &workstation, double scale)
{
    if (Win32Workstation *target = dynamic_cast<Win32Workstation *>(&workstation))
    {
        target->setDisplayScale(scale);
    }
}

bool gks::setWin32Redraw(Workstation &workstation, Gint wsId, const Gdisplayredraw &registration)
{
    Win32Workstation *target = dynamic_cast<Win32Workstation *>(&workstation);
    return target && target->setRedraw(wsId, registration);
}

void gks::notifyWin32Regeneration(const Workstation &workstation)
{
    if (const Win32Workstation *target = dynamic_cast<const Win32Workstation *>(&workstation))
    {
        target->notifyRegeneration();
    }
}

bool gks::drawWin32Native(Workstation &workstation, const Gwin32drawing &drawing)
{
    return static_cast<Win32Workstation &>(workstation).drawNative(drawing);
}

unsigned gks::win32PenSelectionsForTest(void *window)
{
    const auto *owner = reinterpret_cast<const Win32Workstation *>(
        GetWindowLongPtrW(static_cast<HWND>(window), GWLP_USERDATA));
    return owner ? owner->penSelectionsForTest() : 0;
}

unsigned gks::win32DcChangesForTest(void *window)
{
    const Win32Workstation *owner = reinterpret_cast<const Win32Workstation *>(
        GetWindowLongPtrW(static_cast<HWND>(window), GWLP_USERDATA));
    return owner ? owner->dcChangesForTest() : 0;
}

unsigned gks::win32BrushSelectionsForTest(void *window)
{
    const Win32Workstation *owner = reinterpret_cast<const Win32Workstation *>(
        GetWindowLongPtrW(static_cast<HWND>(window), GWLP_USERDATA));
    return owner ? owner->brushSelectionsForTest() : 0;
}

Gint gks::win32PredefinedPatterns()
{
    return hatchOffset;
}

void gks::win32PredefinedPattern(Gint index, Gint buffSize, Gptbundl &value)
{
    const FillBitmap &pattern = selectFillBitmap(GPATTERN, index);
    const Gint size = static_cast<Gint>(pattern.size);
    value.dimensions = {static_cast<Guint>(size), static_cast<Guint>(size)};
    for (Gint offset = 0; offset < std::min(buffSize, size * size); ++offset)
    {
        const std::uint16_t row = pattern.rows[offset / size];
        const Gint column = offset % size;
        value.colors[offset] = (row & patternBit(column)) == 0;
    }
}

gks::FillFacilities gks::win32FillFacilities()
{
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN, GHATCH};
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11};
    return {4, interiors, {hatchCount, hatches}, 5};
}

std::unique_ptr<gks::Workstation> gks::openWin32([[maybe_unused]] const Gconn *connection)
{
    std::unique_ptr<Win32Workstation> workstation = std::make_unique<Win32Workstation>();
    if (!workstation->open())
    {
        return nullptr;
    }
    return workstation;
}

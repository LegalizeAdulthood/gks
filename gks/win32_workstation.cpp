#include <gks/marker.h>
#include <gks/stroke_text.h>
#include <gks/win32_workstation.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <gks/win32_text.h>

#include <cmath>
#include <limits>

namespace
{
constexpr wchar_t windowClass[] = L"GKS.Workstation";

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

    const HGDIOBJ pen = SelectObject(target,
        GetStockObject(colorIndex == 0 ? BLACK_PEN : WHITE_PEN));
    if (!pen)
    {
        return false;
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

class Win32Workstation : public gks::Workstation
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
        [[maybe_unused]] Gint lineType, Gint colorIndex) override
    {
        HGDIOBJ originalPen = SelectObject(backing,
            GetStockObject(colorIndex == 0 ? BLACK_PEN : WHITE_PEN));
        gks::forEachDevicePolyline(points, transform,
            [&](const std::vector<Gpoint> &devicePoints)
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
            });
        SelectObject(backing, originalPen);
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, Gfloat size, Gint colorIndex, Gfloat deviceRadius) override
    {
        if (type == GMK_DOT && size > 1.0f)
        {
            return false;
        }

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

        const int saved = SaveDC(backing);
        if (!saved)
        {
            return false;
        }
        const bool drawn = applyClip(bounds)
            && drawGliMarker(backing, {static_cast<LONG>(x), static_cast<LONG>(y)},
                type, deviceRadius, colorIndex);
        RestoreDC(backing, saved);
        if (drawn)
        {
            markDrawn();
        }
        return drawn;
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
        const int saved = SaveDC(backing);
        if (saved)
        {
            const bool drawn = applyClip(bounds)
                && gks::drawWin32Text(backing, text, transform, height);
            RestoreDC(backing, saved);
            if (drawn)
            {
                markDrawn();
                return;
            }
        }

        const gks::PolylineVisitor drawStroke = [&](const std::vector<Gpoint> &points)
        {
            polyline(points, transform, GLN_SOLID, text.colorIndex);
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

    bool clear(Gclrflag flag) override
    {
        if (flag == GCONDITIONALLY && !hasDrawing)
        {
            return true;
        }
        if (!PatBlt(backing, 0, 0, width, height, BLACKNESS))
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

    bool update() override
    {
        if (window && dirty)
        {
            InvalidateRect(window, nullptr, FALSE);
            dirty = false;
        }
        MSG message{};
        while (window && PeekMessageW(&message, window, 0, 0, PM_REMOVE))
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
    bool applyClip(const gks::MarkerPixelClip &bounds)
    {
        // GDI excludes the right and bottom edges.
        return IntersectClipRect(backing, static_cast<int>(bounds.left),
            static_cast<int>(bounds.top), static_cast<int>(bounds.right) + 1,
            static_cast<int>(bounds.bottom) + 1) != ERROR;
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

    void paint(HWND handle) const
    {
        PAINTSTRUCT paintState{};
        HDC device = BeginPaint(handle, &paintState);
        if (device && originalBitmap)
        {
            BitBlt(device, 0, 0, width, height, backing, 0, 0, SRCCOPY);
        }
        EndPaint(handle, &paintState);
    }

    HWND window = nullptr;
    HDC backing = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ originalBitmap = nullptr;
    int width = gks::win32Width;
    int height = gks::win32Height;
    bool hasDrawing = false;
    bool dirty = false;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openWin32([[maybe_unused]] const Gconn *connection)
{
    std::unique_ptr<Win32Workstation> workstation = std::make_unique<Win32Workstation>();
    if (!workstation->open())
    {
        return nullptr;
    }
    return workstation;
}

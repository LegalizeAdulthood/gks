#include <gks/polyline.h>
#include <gks/win32_workstation.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cmath>

namespace
{
constexpr wchar_t windowClass[] = L"GKS.Workstation";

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
                        gks::win32Height - 1 - std::lround(point.y)});
                }
                Polyline(backing, vertices.data(), static_cast<int>(vertices.size()));
                hasDrawing = true;
                dirty = true;
            });
        SelectObject(backing, originalPen);
    }

    bool clear(Gclrflag flag) override
    {
        if (flag == GCONDITIONALLY && !hasDrawing)
        {
            return true;
        }
        if (!PatBlt(backing, 0, 0, gks::win32Width, gks::win32Height, BLACKNESS))
        {
            return false;
        }
        hasDrawing = false;
        dirty = true;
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
        bitmap = CreateCompatibleBitmap(device, gks::win32Width, gks::win32Height);
        ReleaseDC(window, device);
        if (!backing || !bitmap)
        {
            return false;
        }
        originalBitmap = SelectObject(backing, bitmap);
        return originalBitmap && clear(GALWAYS);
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
            BitBlt(device, 0, 0, gks::win32Width, gks::win32Height, backing, 0, 0, SRCCOPY);
        }
        EndPaint(handle, &paintState);
    }

    HWND window = nullptr;
    HDC backing = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ originalBitmap = nullptr;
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

#include <gks/direct2d_workstation.h>

#include <wincodec.h>

#include <charconv>
#include <new>

namespace
{
template<typename Interface>
struct ReleaseInterface
{
    void operator()(Interface *value) const { value->Release(); }
};

template<typename Interface>
using ComPtr = std::unique_ptr<Interface, ReleaseInterface<Interface>>;

class ComApartment
{
public:
    ComApartment() = default;
    ComApartment(const ComApartment &) = delete;
    ComApartment &operator=(const ComApartment &) = delete;

    bool initialize()
    {
        const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        initialized = SUCCEEDED(result);
        return initialized || result == RPC_E_CHANGED_MODE;
    }

    ~ComApartment()
    {
        if (initialized)
        {
            CoUninitialize();
        }
    }

private:
    bool initialized = false;
};

std::optional<Gipoint> bitmapDimensions(std::string_view connection)
{
    constexpr std::string_view prefix = "wic:";
    if (connection.substr(0, prefix.size()) != prefix)
    {
        return std::nullopt;
    }
    connection.remove_prefix(prefix.size());
    const char *end = connection.data() + connection.size();
    Gipoint size{};
    const std::from_chars_result width = std::from_chars(connection.data(), end, size.x);
    if (width.ec != std::errc{} || width.ptr == end || *width.ptr != 'x')
    {
        return std::nullopt;
    }
    const std::from_chars_result height = std::from_chars(width.ptr + 1, end, size.y);
    constexpr Gint maxExtent = 4096;
    if (height.ec != std::errc{} || height.ptr != end || size.x < 2 || size.y < 2
        || size.x > maxExtent || size.y > maxExtent)
    {
        return std::nullopt;
    }
    return size;
}

class Direct2dWorkstation : public gks::Workstation
{
public:
    Direct2dWorkstation(gks::Direct2dTargetGate gate, void *gateContext)
        : gate(gate), gateContext(gateContext)
    {
    }

    ~Direct2dWorkstation() override
    {
        finishDrawing();
        if (window)
        {
            DestroyWindow(window);
        }
    }

    bool open(std::string_view connection)
    {
        ID2D1Factory *created = nullptr;
        const HRESULT status = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &created);
        factory.reset(created);
        if (FAILED(status))
        {
            return false;
        }
        if (!connection.empty())
        {
            const std::optional<Gipoint> requested = bitmapDimensions(connection);
            if (!requested)
            {
                return false;
            }
            size = *requested;
            return createWicTarget() && clear(GALWAYS) && finishDrawing();
        }

        window = gks::createDisplayWindow(L"GKS.Direct2D", windowProc, this, size.x, size.y);
        if (!window || (!createWindowTarget(D2D1_RENDER_TARGET_TYPE_HARDWARE)
                && !createWindowTarget(D2D1_RENDER_TARGET_TYPE_SOFTWARE))
            || !clear(GALWAYS) || !finishDrawing())
        {
            return false;
        }
        ShowWindow(window, SW_SHOWNOACTIVATE);
        UpdateWindow(window);
        return SUCCEEDED(drawStatus);
    }

    std::optional<Gipoint> rasterSize() const override { return size; }

    std::optional<std::uint32_t> pixel(Gint x, Gint y) const
    {
        if (!pixels || drawing || FAILED(drawStatus) || x < 0 || y < 0 || x >= size.x || y >= size.y)
        {
            return std::nullopt;
        }
        WICRect bounds{x, y, 1, 1};
        std::uint32_t value = 0;
        if (FAILED(pixels->CopyPixels(&bounds, sizeof(value), sizeof(value),
                reinterpret_cast<BYTE *>(&value))))
        {
            return std::nullopt;
        }
        return value & 0x00ffffffu;
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        if (!beginDrawing())
        {
            return false;
        }
        target()->Clear(D2D1::ColorF(D2D1::ColorF::Black));
        return true;
    }

    bool update() override
    {
        const bool changed = drawing;
        if (!finishDrawing())
        {
            return false;
        }
        if (window)
        {
            if (changed)
            {
                InvalidateRect(window, nullptr, FALSE);
            }
            UpdateWindow(window);
        }
        return SUCCEEDED(drawStatus);
    }

    bool close() override { return finishDrawing(); }

private:
    static constexpr D2D1_PIXEL_FORMAT pixelFormat{
        DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE};

    static D2D1_RENDER_TARGET_PROPERTIES targetProperties(D2D1_RENDER_TARGET_TYPE type)
    {
        return D2D1::RenderTargetProperties(type, pixelFormat, 96.0f, 96.0f);
    }

    bool createWicTarget()
    {
        if (!apartment.initialize())
        {
            return false;
        }
        IWICImagingFactory *wic = nullptr;
        const HRESULT wicStatus = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
            CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
        const ComPtr<IWICImagingFactory> imaging(wic);
        if (FAILED(wicStatus))
        {
            return false;
        }
        IWICBitmap *bitmap = nullptr;
        const HRESULT bitmapStatus = imaging->CreateBitmap(size.x, size.y,
            GUID_WICPixelFormat32bppBGR, WICBitmapCacheOnLoad, &bitmap);
        pixels.reset(bitmap);
        if (FAILED(bitmapStatus))
        {
            return false;
        }
        ID2D1RenderTarget *created = nullptr;
        const HRESULT status = factory->CreateWicBitmapRenderTarget(pixels.get(),
            targetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE), &created);
        wicTarget.reset(created);
        return SUCCEEDED(status);
    }

    bool createWindowTarget(D2D1_RENDER_TARGET_TYPE type)
    {
        if (gate && FAILED(gate(window, type, gateContext)))
        {
            return false;
        }
        const D2D1_SIZE_U extent = D2D1::SizeU(size.x, size.y);
        ID2D1HwndRenderTarget *created = nullptr;
        const HRESULT status = factory->CreateHwndRenderTarget(targetProperties(type),
            D2D1::HwndRenderTargetProperties(window, extent), &created);
        ComPtr<ID2D1HwndRenderTarget> surface(created);
        if (FAILED(status))
        {
            return false;
        }
        ID2D1BitmapRenderTarget *bitmap = nullptr;
        const HRESULT buffered = surface->CreateCompatibleRenderTarget(
            D2D1::SizeF(static_cast<float>(size.x), static_cast<float>(size.y)), extent,
            pixelFormat, &bitmap);
        ComPtr<ID2D1BitmapRenderTarget> compatible(bitmap);
        if (FAILED(buffered))
        {
            return false;
        }
        display = std::move(surface);
        backing = std::move(compatible);
        return true;
    }

    ID2D1RenderTarget *target() const { return wicTarget ? wicTarget.get() : backing.get(); }

    bool beginDrawing()
    {
        if (!target() || FAILED(drawStatus))
        {
            return false;
        }
        if (!drawing)
        {
            target()->BeginDraw();
            drawing = true;
        }
        return true;
    }

    bool finishDrawing()
    {
        if (drawing)
        {
            drawing = false;
            drawStatus = target()->EndDraw();
        }
        return SUCCEEDED(drawStatus);
    }

    void paint(HWND handle)
    {
        PAINTSTRUCT state{};
        BeginPaint(handle, &state);
        if (display && finishDrawing())
        {
            ID2D1Bitmap *bitmap = nullptr;
            const HRESULT status = backing->GetBitmap(&bitmap);
            const ComPtr<ID2D1Bitmap> image(bitmap);
            if (SUCCEEDED(status))
            {
                display->BeginDraw();
                display->DrawBitmap(image.get());
                drawStatus = display->EndDraw();
            }
            else
            {
                drawStatus = status;
            }
        }
        EndPaint(handle, &state);
    }

    static LRESULT CALLBACK windowProc(HWND handle, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const CREATESTRUCTW *creation = reinterpret_cast<const CREATESTRUCTW *>(lParam);
            SetWindowLongPtrW(handle, GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
        }
        Direct2dWorkstation *owner =
            reinterpret_cast<Direct2dWorkstation *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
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

    ComApartment apartment;
    ComPtr<ID2D1Factory> factory;
    ComPtr<IWICBitmap> pixels;
    ComPtr<ID2D1RenderTarget> wicTarget;
    ComPtr<ID2D1HwndRenderTarget> display;
    ComPtr<ID2D1BitmapRenderTarget> backing;
    Gipoint size{gks::direct2dWidth, gks::direct2dHeight};
    HWND window = nullptr;
    gks::Direct2dTargetGate gate;
    void *gateContext;
    HRESULT drawStatus = S_OK;
    bool drawing = false;
};
}

std::unique_ptr<gks::Workstation> gks::openDirect2dWithGateForTest(const Gconn *connection,
    Direct2dTargetGate gate, void *context)
{
    try
    {
        std::unique_ptr<Direct2dWorkstation> workstation =
            std::make_unique<Direct2dWorkstation>(gate, context);
        if (workstation->open(connection ? connection : ""))
        {
            return workstation;
        }
    }
    catch (const std::bad_alloc &)
    {
    }
    return {};
}

std::unique_ptr<gks::Workstation> gks::openDirect2d(const Gconn *connection)
{
    return openDirect2dWithGateForTest(connection, nullptr, nullptr);
}

std::optional<std::uint32_t> gks::direct2dPixelForTest(const Workstation &workstation, Gint x, Gint y)
{
    const Direct2dWorkstation *target = dynamic_cast<const Direct2dWorkstation *>(&workstation);
    return target ? target->pixel(x, y) : std::nullopt;
}

#include <gks/direct2d_workstation.h>
#include <gks/gdp.h>
#include <gks/marker.h>
#include <gks/postscript.h>
#include <gks/raster_pattern.h>

#include <wincodec.h>

#include <algorithm>
#include <charconv>
#include <cmath>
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

bool visible(const gks::MarkerPixelClip &bounds)
{
    return bounds.left <= bounds.right && bounds.top <= bounds.bottom;
}

class TargetClip
{
public:
    TargetClip(ID2D1RenderTarget &target, const gks::MarkerPixelClip &bounds) : target(target)
    {
        target.PushAxisAlignedClip(D2D1::RectF(static_cast<float>(bounds.left),
            static_cast<float>(bounds.top), static_cast<float>(bounds.right + 1),
            static_cast<float>(bounds.bottom + 1)), D2D1_ANTIALIAS_MODE_ALIASED);
    }

    ~TargetClip() { target.PopAxisAlignedClip(); }
    TargetClip(const TargetClip &) = delete;
    TargetClip &operator=(const TargetClip &) = delete;

private:
    ID2D1RenderTarget &target;
};

class Direct2dWorkstation : public gks::Workstation
{
public:
    Direct2dWorkstation(gks::Direct2dTargetGate gate, void *gateContext)
        : gate(gate), gateContext(gateContext)
    {
        std::transform(gks::direct2dColors.begin(), gks::direct2dColors.end(), palette.begin(), rgb);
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

    void setColor(Gint index, const Gcobundl &color) override
    {
        palette[index] = rgb(color);
    }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        for (std::size_t offset = 0; offset < count; ++offset)
        {
            const std::uint32_t value = palette[first + offset];
            colors[offset] = {((value >> 16) & 255) / 255.0f, ((value >> 8) & 255) / 255.0f,
                (value & 255) / 255.0f};
        }
        return gks::ColorRead::Complete;
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip, scale, size.x, size.y);
        if (points.size() < 2 || !visible(bounds))
        {
            return;
        }
        const ComPtr<ID2D1PathGeometry> path = makePolyline(points, transform, scale);
        if (path && beginDrawing() && selectBrush(colorIndex))
        {
            const TargetClip region(*target(), bounds);
            target()->DrawGeometry(path.get(), solidBrush.get(), nativeWidth(widthScale),
                strokeStyle(lineType));
        }
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip, Gint type,
        [[maybe_unused]] Gfloat markerSize, Gint colorIndex, Gfloat radius) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip, scale, size.x, size.y);
        const Gpoint device = gks::mapWorkstationPoint(center, transform, scale);
        if (!visible(bounds) || !bounds.intersects(device.x, size.y - 1 - device.y, radius))
        {
            return true;
        }
        if (!beginDrawing() || !selectBrush(colorIndex))
        {
            return false;
        }

        const TargetClip region(*target(), bounds);
        const D2D1_POINT_2F pixel = devicePoint(device);
        switch (type)
        {
        case GMK_DOT:
            target()->FillRectangle(D2D1::RectF(pixel.x - 0.5f, pixel.y - 0.5f,
                pixel.x + 0.5f, pixel.y + 0.5f), solidBrush.get());
            break;
        case GMK_CIRCLE:
            target()->DrawEllipse(D2D1::Ellipse(pixel, radius, radius), solidBrush.get());
            break;
        default:
            gks::forEachMarkerStroke(device, type, radius,
                [&](const std::vector<Gpoint> &ray)
                {
                    target()->DrawLine(devicePoint(ray.front()), devicePoint(ray.back()),
                        solidBrush.get());
                });
            break;
        }
        return true;
    }

    bool drawGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip) override
    {
        return paintCurve(curve, transform, stroke, clip, false);
    }

    bool fillGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area) override
    {
        return (area.interior == GSOLID || area.interior == GHOLLOW)
            && paintCurve(curve, transform, {GLN_SOLID, area.colorIndex, 1},
                area.clip ? &*area.clip : nullptr, area.interior == GSOLID);
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        if (area.points.size() < 3)
        {
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip, scale, size.x, size.y);
        if (!visible(bounds) || !beginDrawing() || !selectBrush(area.colorIndex))
        {
            return;
        }
        const TargetClip region(*target(), bounds);
        switch (area.interior)
        {
        case GHATCH:
            gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
                [&](const std::vector<Gpoint> &span)
                {
                    target()->DrawLine(map(span.front(), transform, scale),
                        map(span.back(), transform, scale), solidBrush.get());
                });
            return;
        case GPATTERN:
            drawPattern(area, transform, scale, bounds);
            return;
        default:
            break;
        }
        const bool filled = area.interior == GSOLID;
        const ComPtr<ID2D1PathGeometry> path = makePolyline(area.points, transform, scale, true, filled);
        if (path)
        {
            paintGeometry(*path, {GLN_SOLID, area.colorIndex, 1}, filled);
        }
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        if (!beginDrawing())
        {
            return false;
        }
        target()->Clear(D2D1::ColorF(palette[0]));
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

    static std::uint32_t rgb(const Gcobundl &color)
    {
        const std::uint32_t red = static_cast<std::uint32_t>(std::lround(color.red * 255));
        const std::uint32_t green = static_cast<std::uint32_t>(std::lround(color.green * 255));
        const std::uint32_t blue = static_cast<std::uint32_t>(std::lround(color.blue * 255));
        return (red << 16) | (green << 8) | blue;
    }

    bool selectBrush(Gint index)
    {
        const std::uint32_t value = palette[index];
        if (!solidBrush)
        {
            ID2D1SolidColorBrush *brush = nullptr;
            const HRESULT status = target()->CreateSolidColorBrush(D2D1::ColorF(value), &brush);
            solidBrush.reset(brush);
            if (FAILED(status))
            {
                drawStatus = status;
                return false;
            }
        }
        else if (brushColor != value)
        {
            solidBrush->SetColor(D2D1::ColorF(value));
        }
        brushColor = value;
        return true;
    }

    ID2D1StrokeStyle *strokeStyle(Gint lineType)
    {
        if (lineType < GLN_DASHED || lineType > GLN_DASHDOT)
        {
            return nullptr;
        }
        ComPtr<ID2D1StrokeStyle> &style = strokes[lineType - GLN_DASHED];
        if (!style)
        {
            const std::initializer_list<Gint> pattern = gks::lineDashPattern(lineType);
            std::array<float, 4> dashes{};
            std::transform(pattern.begin(), pattern.end(), dashes.begin(),
                [](Gint length) { return static_cast<float>(length); });
            ID2D1StrokeStyle *created = nullptr;
            const HRESULT status = factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(
                D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_CUSTOM),
                dashes.data(), static_cast<UINT32>(pattern.size()), &created);
            if (SUCCEEDED(status))
            {
                style.reset(created);
            }
        }
        return style.get();
    }

    static Gfloat nativeWidth(Gfloat width)
    {
        return std::clamp(width, 1.0f, static_cast<Gfloat>(gks::direct2dMaxLineWidth));
    }

    D2D1_POINT_2F devicePoint(const Gpoint &point) const
    {
        return D2D1::Point2F(point.x + 0.5f, size.y - 0.5f - point.y);
    }

    D2D1_POINT_2F map(const Gpoint &point, const Gtran &transform, Gfloat scale) const
    {
        return devicePoint(gks::mapWorkstationPoint(point, transform, scale));
    }

    static bool finite(D2D1_POINT_2F point)
    {
        return std::isfinite(point.x) && std::isfinite(point.y);
    }

    template<typename Figure>
    ComPtr<ID2D1PathGeometry> makePath(const Figure &figure) const
    {
        ID2D1PathGeometry *geometry = nullptr;
        const HRESULT created = factory->CreatePathGeometry(&geometry);
        ComPtr<ID2D1PathGeometry> path(geometry);
        if (FAILED(created))
        {
            return {};
        }
        ID2D1GeometrySink *writer = nullptr;
        const HRESULT opened = path->Open(&writer);
        const ComPtr<ID2D1GeometrySink> sink(writer);
        if (FAILED(opened) || !figure(*sink) || FAILED(sink->Close()))
        {
            return {};
        }
        return path;
    }

    ComPtr<ID2D1PathGeometry> makePolyline(const std::vector<Gpoint> &points,
        const Gtran &transform, Gfloat scale, bool closed = false, bool filled = false) const
    {
        return makePath([&](ID2D1GeometrySink &sink)
        {
            const D2D1_POINT_2F first = map(points.front(), transform, scale);
            if (!finite(first))
            {
                return false;
            }
            sink.BeginFigure(first, filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
            for (std::size_t index = 1; index < points.size(); ++index)
            {
                const D2D1_POINT_2F point = map(points[index], transform, scale);
                if (!finite(point))
                {
                    return false;
                }
                sink.AddLine(point);
            }
            sink.EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
            return true;
        });
    }

    void paintGeometry(ID2D1Geometry &geometry, const gks::GdpStroke &stroke, bool filled)
    {
        if (filled)
        {
            target()->FillGeometry(&geometry, solidBrush.get());
        }
        else
        {
            target()->DrawGeometry(&geometry, solidBrush.get(), nativeWidth(stroke.width),
                strokeStyle(stroke.type));
        }
    }

    bool paintCurve(const gks::GdpPath &curve, const Gtran &transform, const gks::GdpStroke &stroke,
        const Glimit *clip, bool filled)
    {
        const Gfloat scale = gks::workstationScale(transform);
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip, scale, size.x, size.y);
        if (!visible(bounds))
        {
            return true;
        }
        const ComPtr<ID2D1PathGeometry> path = makeCurve(curve, transform, scale, filled);
        if (!path || !beginDrawing() || !selectBrush(stroke.color))
        {
            return false;
        }
        const TargetClip region(*target(), bounds);
        paintGeometry(*path, stroke, filled);
        return true;
    }

    ComPtr<ID2D1PathGeometry> makeCurve(const gks::GdpPath &curve, const Gtran &transform,
        Gfloat scale, bool filled) const
    {
        if (!gks::finiteGdp(curve))
        {
            return {};
        }
        const bool closed = curve.identifier != GGDP_ARC && curve.identifier != GGDP_OPEN_CURVE;
        const bool sector = curve.identifier == GGDP_SECTOR;
        const std::optional<gks::AxisAlignedGdp> ellipse = gks::axisAlignedGdp(curve);
        if (!ellipse && curve.cubics.empty())
        {
            return {};
        }
        return makePath([&](ID2D1GeometrySink &sink)
        {
            const Gpoint first = curve.cubics.empty() ? curve.start : curve.cubics.front().front();
            const D2D1_POINT_2F start = map(first, transform, scale);
            const D2D1_POINT_2F origin = map(curve.center, transform, scale);
            if (!finite(start) || (sector && !finite(origin)))
            {
                return false;
            }
            sink.BeginFigure(sector ? origin : start,
                filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
            if (sector)
            {
                sink.AddLine(start);
            }
            const bool valid = ellipse ? addArcs(sink, curve, *ellipse, transform, scale)
                : addCubics(sink, curve, transform, scale);
            sink.EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
            return valid;
        });
    }

    bool addArcs(ID2D1GeometrySink &sink, const gks::GdpPath &curve,
        const gks::AxisAlignedGdp &ellipse, const Gtran &transform, Gfloat scale) const
    {
        const D2D1_SIZE_F radii = D2D1::SizeF(static_cast<float>(ellipse.radiusX * scale),
            static_cast<float>(ellipse.radiusY * scale));
        const double angle = ellipse.start + ellipse.sweep / 2;
        const Gpoint halfway{static_cast<Gfloat>(curve.center.x + ellipse.radiusX * std::cos(angle)),
            static_cast<Gfloat>(curve.center.y + ellipse.radiusY * std::sin(angle))};
        const D2D1_POINT_2F middle = map(halfway, transform, scale);
        const D2D1_POINT_2F end = map(curve.end, transform, scale);
        if (!finite(middle) || !finite(end) || !std::isfinite(radii.width)
            || !std::isfinite(radii.height))
        {
            return false;
        }
        const D2D1_SWEEP_DIRECTION direction = ellipse.sweep > 0
            ? D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE : D2D1_SWEEP_DIRECTION_CLOCKWISE;
        sink.AddArc(D2D1::ArcSegment(middle, radii, 0, direction, D2D1_ARC_SIZE_SMALL));
        sink.AddArc(D2D1::ArcSegment(end, radii, 0, direction, D2D1_ARC_SIZE_SMALL));
        return true;
    }

    bool addCubics(ID2D1GeometrySink &sink, const gks::GdpPath &curve,
        const Gtran &transform, Gfloat scale) const
    {
        for (const std::array<Gpoint, 4> &cubic : curve.cubics)
        {
            const D2D1_BEZIER_SEGMENT segment = D2D1::BezierSegment(
                map(cubic[1], transform, scale), map(cubic[2], transform, scale),
                map(cubic[3], transform, scale));
            if (!finite(segment.point1) || !finite(segment.point2) || !finite(segment.point3))
            {
                return false;
            }
            sink.AddBezier(segment);
        }
        return true;
    }

    void drawPattern(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        const gks::MarkerPixelClip &bounds)
    {
        const gks::IndexedPattern predefined = area.indexedPattern ? gks::IndexedPattern{}
            : gks::indexedRasterTile(area.styleIndex, gks::postScriptPredefinedPattern);
        const gks::IndexedPattern &tile = area.indexedPattern ? *area.indexedPattern : predefined;
        if (!gks::drawAffinePattern(area, tile, transform, scale, size.y - 1, bounds,
            [&](int x, int y, int length, Gint color)
            {
                fillPixels(x, y, x + length, y + 1,
                    area.indexedPattern || color == 0 ? color : area.colorIndex);
            }))
        {
            const ComPtr<ID2D1PathGeometry> path = makePolyline(area.points, transform, scale, true, true);
            if (path)
            {
                target()->FillGeometry(path.get(), solidBrush.get());
            }
        }
    }

    void fillPixels(int left, int top, int right, int bottom, Gint color)
    {
        if (selectBrush(color))
        {
            target()->FillRectangle(D2D1::RectF(static_cast<float>(left), static_cast<float>(top),
                static_cast<float>(right), static_cast<float>(bottom)), solidBrush.get());
        }
    }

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
            const HRESULT status = target()->EndDraw();
            if (SUCCEEDED(drawStatus))
            {
                drawStatus = status;
            }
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
    std::array<std::uint32_t, gks::direct2dColorCount> palette{};
    std::array<ComPtr<ID2D1StrokeStyle>, 3> strokes;
    ComPtr<ID2D1SolidColorBrush> solidBrush;
    std::uint32_t brushColor = 0;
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

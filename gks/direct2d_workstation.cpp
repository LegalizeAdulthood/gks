#include <gks/direct2d_workstation.h>
#include <gks/display_redraw.h>
#include <gks/gdp.h>
#include <gks/marker.h>
#include <gks/postscript.h>
#include <gks/raster_cell.h>
#include <gks/raster_pattern.h>
#include <gks/stroke_text.h>
#include <gks/outline_path.h>
#include <gks/win32_input.h>

#include <dwrite.h>
#include <wincodec.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <new>
#include <unordered_map>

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

bool copyDcPixels(HDC source, Gipoint origin, Gipoint size, Gint *pixels)
{
    const HDC staging = CreateCompatibleDC(source);
    if (!staging)
    {
        return false;
    }

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size.x;
    info.bmiHeader.biHeight = -size.y;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    const HBITMAP bitmap = CreateDIBSection(source, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HGDIOBJ prior = bitmap ? SelectObject(staging, bitmap) : nullptr;
    const bool selected = prior && prior != HGDI_ERROR;
    const bool copied = selected
        && BitBlt(staging, 0, 0, size.x, size.y, source, origin.x, origin.y, SRCCOPY)
        && GdiFlush();
    if (copied)
    {
        const std::uint32_t *first = static_cast<const std::uint32_t *>(bits);
        std::transform(first, first + static_cast<std::size_t>(size.x) * size.y, pixels,
            [](std::uint32_t pixel) { return static_cast<Gint>(pixel & 0x00ffffffu); });
    }
    if (selected)
    {
        SelectObject(staging, prior);
    }
    DeleteDC(staging);
    if (bitmap)
    {
        DeleteObject(bitmap);
    }
    return copied;
}

class Direct2dWorkstation : public gks::Workstation, public gks::OutlineOutput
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
            return apartment.initialize() && createWicTarget() && clear(GALWAYS) && finishDrawing();
        }

        window = gks::createDisplayWindow(L"GKS.Direct2D", windowProc, this, size.x, size.y);
        if (!window || !createWindowTargets()
            || !clear(GALWAYS) || !finishDrawing())
        {
            return false;
        }
        ShowWindow(window, SW_SHOWNOACTIVATE);
        UpdateWindow(window);
        return SUCCEEDED(drawStatus);
    }

    std::optional<Gipoint> rasterSize() const override { return size; }

    Gwin32window handles() const { return {window}; }

    void setDisplayScale(double scale) { input.setScale(scale); }

    bool setRedraw(Gint wsId, const Gdisplayredraw &registration)
    {
        if (!window)
        {
            return false;
        }
        redraw.set(wsId, registration);
        return true;
    }

    void notifyRegeneration() const
    {
        if (window)
        {
            redraw.notify(*this, GREDRAW_REGENERATION);
        }
    }

    bool supportsInteractiveInput() const override { return window != nullptr; }

    gks::RequestInput *requestInput() override { return window ? &input : nullptr; }

    bool message(const Gchar *text) override
    {
        return !window || SetWindowTextA(window, text) != FALSE;
    }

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

    bool fillOutline(const gks::OutlineShape &shape, const Gtran &transform,
        Gint colorIndex, const Glimit *clip) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip, scale, size.x, size.y);
        if (!visible(bounds))
        {
            return true;
        }
        const ComPtr<ID2D1PathGeometry> path = makePath([&](ID2D1GeometrySink &sink) {
            return addOutline(sink, shape, transform, scale);
        });
        if (!path || !beginDrawing() || !selectBrush(colorIndex))
        {
            return false;
        }
        const TargetClip region(*target(), bounds);
        target()->FillGeometry(path.get(), solidBrush.get());
        return true;
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const std::optional<WriteLayout> layout = layoutText(text, transform);
        if (!layout)
        {
            const bool filled = gks::usesGliFilledFont(text);
            forEachTextStroke(text, [&](const std::vector<Gpoint> &path)
            {
                if (filled && path.size() > 2)
                {
                    fillArea({path, text.clip, GSOLID, 1, text.colorIndex}, transform);
                }
                polyline(path, transform, GLN_SOLID, text.colorIndex, 1,
                    text.clip ? &*text.clip : nullptr);
            }, filled);
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform,
            text.clip ? &*text.clip : nullptr, scale, size.x, size.y);
        if (!visible(bounds) || !beginDrawing() || !selectBrush(text.colorIndex))
        {
            return;
        }
        const TargetClip region(*target(), bounds);
        const D2D1_POINT_2F anchor = map(text.anchor, transform, scale);
        const Gpoint base{layout->base.x * scale, layout->base.y * scale};
        const Gpoint up{layout->up.x * scale, layout->up.y * scale};
        target()->SetTransform(D2D1::Matrix3x2F(base.x, -base.y, -up.x, up.y, anchor.x, anchor.y));
        target()->DrawTextLayout(D2D1::Point2F(layout->left, layout->top),
            layout->layout.get(), solidBrush.get());
        target()->SetTransform(D2D1::Matrix3x2F::Identity());
    }

    bool textExtent(const gks::Text &text, const Gtran &transform, Gextent &extent) const override
    {
        const std::optional<WriteLayout> layout = layoutText(text, transform);
        extent = layout ? layout->extent(text) : gks::strokeTextExtent(text,
            gks::usesGliFilledFont(text));
        return true;
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        if (!beginDrawing())
        {
            return;
        }
        // Each destination pixel belongs to exactly one original indexed cell.
        gks::forEachRasterCell(array, transform, size,
            [&](const gks::CellPixelRect &cell, Gint color)
            {
                fillPixels(cell.left, cell.top, cell.right, cell.bottom, color);
            });
    }

    bool drawNative(const Gdirect2ddrawing &command)
    {
        ID2D1DrawingStateBlock *created = nullptr;
        const HRESULT status = factory->CreateDrawingStateBlock(&created);
        ComPtr<ID2D1DrawingStateBlock> saved(created);
        if (FAILED(status) || !beginDrawing())
        {
            return false;
        }

        ID2D1RenderTarget *buffer = target();
        buffer->SaveDrawingState(saved.get());
        try
        {
            command.draw(buffer, command.context);
        }
        catch (...)
        {
            buffer->RestoreDrawingState(saved.get());
            finishDrawing();
            return false;
        }
        buffer->RestoreDrawingState(saved.get());
        return true;
    }

    bool supportsPixelReadback() const override { return pixels != nullptr; }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        return format == GPIXEL_RGB && (pixels != nullptr || windowReadback != nullptr);
    }

    bool readDevicePixels(const Gpixelread &request, Gint *output) override
    {
        if (window)
        {
            return readWindowPixels(request, output);
        }
        return readBackingPixels(request.upperLeft, request.dimensions, output,
            request.dimensions.x, true);
    }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        return readBackingPixels(upperLeft, dimensions, colors, stride, false);
    }

    bool readBackingPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride, bool rgb) const
    {
        if (!pixels || !colors || upperLeft.x < 0 || upperLeft.y >= size.y
            || dimensions.x <= 0 || dimensions.y <= 0 || dimensions.y > size.y
            || upperLeft.y < dimensions.y - 1 || dimensions.x > size.x - upperLeft.x
            || stride < static_cast<std::size_t>(dimensions.x) || !finishDrawing())
        {
            return false;
        }
        try
        {
            const WICRect bounds{upperLeft.x, size.y - 1 - upperLeft.y, dimensions.x, dimensions.y};
            const std::size_t columns = static_cast<std::size_t>(dimensions.x);
            std::vector<std::uint32_t> samples(columns * dimensions.y);
            if (FAILED(pixels->CopyPixels(&bounds, static_cast<UINT>(columns * sizeof(samples[0])),
                    static_cast<UINT>(samples.size() * sizeof(samples[0])),
                    reinterpret_cast<BYTE *>(samples.data()))))
            {
                return false;
            }
            if (rgb)
            {
                for (Gint row = 0; row < dimensions.y; ++row)
                {
                    for (std::size_t column = 0; column < columns; ++column)
                    {
                        colors[row * stride + column] =
                            static_cast<Gint>(samples[row * columns + column] & 0x00ffffffu);
                    }
                }
                return true;
            }

            std::unordered_map<std::uint32_t, Gint> realized;
            for (const std::uint32_t sample : samples)
            {
                const std::uint32_t value = sample & 0x00ffffffu;
                std::pair<std::unordered_map<std::uint32_t, Gint>::iterator, bool> entry =
                    realized.try_emplace(value, 0);
                if (entry.second)
                {
                    entry.first->second = nearestIndex(value);
                }
            }
            for (Gint row = 0; row < dimensions.y; ++row)
            {
                for (std::size_t column = 0; column < columns; ++column)
                {
                    colors[row * stride + column] = realized.at(samples[row * columns + column] & 0x00ffffffu);
                }
            }
            return true;
        }
        catch (const std::bad_alloc &)
        {
            return false;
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
                paintQueuedByGks = InvalidateRect(window, nullptr, FALSE) != FALSE;
            }
            input.dispatchPending();
            if (window)
            {
                UpdateWindow(window);
            }
        }
        return SUCCEEDED(drawStatus);
    }

    bool needsRecovery() const { return drawStatus == D2DERR_RECREATE_TARGET; }

    void loseTargetForTest() { drawStatus = D2DERR_RECREATE_TARGET; }

    bool prepareRegeneration(Gipoint &newSize) override
    {
        Gipoint requested = size;
        if (window && !IsIconic(window))
        {
            RECT client{};
            if (!GetClientRect(window, &client))
            {
                return false;
            }
            if (client.right > 1 && client.bottom > 1)
            {
                requested = {client.right, client.bottom};
            }
        }
        if (!needsRecovery() && requested.x == size.x && requested.y == size.y)
        {
            return SUCCEEDED(drawStatus);
        }

        finishDrawing();
        solidBrush.reset();
        echoBrush.reset();
        windowReadback.reset();
        backing.reset();
        display.reset();
        wicTarget.reset();
        const Gipoint previous = size;
        size = requested;
        const bool created = window ? createWindowTargets() : createWicTarget();
        if (!created)
        {
            size = previous;
            drawStatus = D2DERR_RECREATE_TARGET;
            return false;
        }
        drawStatus = S_OK;
        newSize = size;
        return true;
    }

    bool close() override { return finishDrawing(); }

private:
    bool readWindowPixels(const Gpixelread &request, Gint *output)
    {
        const auto &[x, y] = request.upperLeft;
        const auto &[width, height] = request.dimensions;
        if (!windowReadback || !output || x < 0 || x >= size.x || y >= size.y
            || width <= 0 || width > size.x - x || height <= 0 || y < height - 1
            || !update() || !beginDrawing())
        {
            return false;
        }

        HDC device = nullptr;
        const HRESULT locked = windowReadback->GetDC(D2D1_DC_INITIALIZE_MODE_COPY, &device);
        bool copied = false;
        if (SUCCEEDED(locked))
        {
            copied = copyDcPixels(device, {x, size.y - 1 - y}, request.dimensions, output);
            const RECT unchanged{};
            const HRESULT released = windowReadback->ReleaseDC(&unchanged);
            if (FAILED(released))
            {
                drawStatus = released;
            }
        }
        else if (locked == D2DERR_RECREATE_TARGET)
        {
            drawStatus = locked;
        }
        return finishDrawing() && copied;
    }

    static constexpr D2D1_PIXEL_FORMAT pixelFormat{
        DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE};

    Gint nearestIndex(std::uint32_t value) const
    {
        const auto distance = [value](std::uint32_t color)
        {
            const auto difference = [value, color](unsigned shift)
            {
                return static_cast<int>((value >> shift) & 255) - static_cast<int>((color >> shift) & 255);
            };
            const int red = difference(16);
            const int green = difference(8);
            const int blue = difference(0);
            return red * red + green * green + blue * blue;
        };
        Gint best = 0;
        int least = distance(palette[0]);
        for (Gint index = 1; index < gks::direct2dColorCount && least != 0; ++index)
        {
            const int candidate = distance(palette[index]);
            if (candidate < least)
            {
                best = index;
                least = candidate;
            }
        }
        return best;
    }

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

    bool addOutline(ID2D1GeometrySink &sink, const gks::OutlineShape &shape,
        const Gtran &transform, Gfloat scale) const
    {
        sink.SetFillMode(shape.evenOdd ? D2D1_FILL_MODE_ALTERNATE : D2D1_FILL_MODE_WINDING);
        bool open = false;
        for (const gks::OutlineCommand &command : shape.commands)
        {
            const D2D1_POINT_2F first = map(command.points[0], transform, scale);
            if (!finite(first))
            {
                return false;
            }
            switch (command.verb)
            {
            case gks::OutlineVerb::Move:
                if (open)
                {
                    sink.EndFigure(D2D1_FIGURE_END_CLOSED);
                }
                sink.BeginFigure(first, D2D1_FIGURE_BEGIN_FILLED);
                open = true;
                break;
            case gks::OutlineVerb::Line:
                sink.AddLine(first);
                break;
            case gks::OutlineVerb::Cubic:
            {
                const D2D1_POINT_2F second = map(command.points[1], transform, scale);
                const D2D1_POINT_2F end = map(command.points[2], transform, scale);
                if (!finite(second) || !finite(end))
                {
                    return false;
                }
                sink.AddBezier(D2D1::BezierSegment(first, second, end));
                break;
            }
            }
        }
        if (open)
        {
            sink.EndFigure(D2D1_FIGURE_END_CLOSED);
        }
        return true;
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

    struct WriteLayout
    {
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS metrics{};
        DWRITE_OVERHANG_METRICS ink{};
        Gpoint base{};
        Gpoint up{};
        float left = 0;
        float top = 0;

        Gextent extent(const gks::Text &text) const
        {
            const auto position = [&](float x, float y)
            {
                return Gpoint{text.anchor.x + x * base.x - y * up.x,
                    text.anchor.y + x * base.y - y * up.y};
            };
            const float xmin = left + std::min(0.0f, -ink.left);
            const float xmax = left + std::max(metrics.widthIncludingTrailingWhitespace,
                metrics.layoutWidth + ink.right);
            const float ymin = top + std::min(0.0f, -ink.top);
            const float ymax = top + std::max(metrics.height, metrics.layoutHeight + ink.bottom);
            const float advance = text.alignment.hor == GAH_CENTER || text.alignment.hor == GAH_RIGHT
                ? 0.0f : metrics.widthIncludingTrailingWhitespace;
            return {position(advance, 0), position(xmin, ymax), position(xmax, ymax),
                position(xmax, ymin), position(xmin, ymin)};
        }
    };

    bool ensureWriteFactory() const
    {
        if (!writeFactory)
        {
            IDWriteFactory *created = nullptr;
            const HRESULT status = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&created));
            if (FAILED(status))
            {
                return false;
            }
            writeFactory.reset(created);
        }
        return true;
    }

    float writeCapFraction() const
    {
        if (capFraction > 0 || !ensureWriteFactory())
        {
            return capFraction;
        }
        IDWriteFontCollection *rawCollection = nullptr;
        const HRESULT collected = writeFactory->GetSystemFontCollection(&rawCollection);
        const ComPtr<IDWriteFontCollection> collection(rawCollection);
        UINT32 index = 0;
        BOOL found = FALSE;
        if (FAILED(collected) || FAILED(collection->FindFamilyName(L"Arial", &index, &found))
            || !found)
        {
            return 0;
        }
        IDWriteFontFamily *rawFamily = nullptr;
        const HRESULT selected = collection->GetFontFamily(index, &rawFamily);
        const ComPtr<IDWriteFontFamily> family(rawFamily);
        if (FAILED(selected))
        {
            return 0;
        }
        IDWriteFont *rawFont = nullptr;
        const HRESULT matched = family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &rawFont);
        const ComPtr<IDWriteFont> font(rawFont);
        if (FAILED(matched))
        {
            return 0;
        }
        DWRITE_FONT_METRICS metrics{};
        font->GetMetrics(&metrics);
        if (metrics.designUnitsPerEm != 0)
        {
            capFraction = static_cast<float>(metrics.capHeight) / metrics.designUnitsPerEm;
        }
        return capFraction;
    }

    IDWriteTextFormat *writeFormat(float emSize) const
    {
        if (!ensureWriteFactory())
        {
            return nullptr;
        }
        if (!textFormat || emSize != formatSize)
        {
            IDWriteTextFormat *created = nullptr;
            const HRESULT status = writeFactory->CreateTextFormat(L"Arial", nullptr,
                DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                emSize, L"en-us", &created);
            ComPtr<IDWriteTextFormat> format(created);
            if (FAILED(status) || FAILED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)))
            {
                return nullptr;
            }
            textFormat = std::move(format);
            formatSize = emSize;
        }
        return textFormat.get();
    }

    static float alignedBaseline(Gtxver alignment, const DWRITE_LINE_METRICS &line, float cap)
    {
        switch (alignment)
        {
        case GAV_TOP: return line.baseline;
        case GAV_CAP: return cap;
        case GAV_HALF: return cap / 2;
        case GAV_BOTTOM: return line.baseline - line.height;
        default: return 0;
        }
    }

    std::optional<WriteLayout> layoutText(const gks::Text &text, const Gtran &transform) const
    {
        if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
            || text.expansion != 1 || text.spacing != 0 || text.string.empty()
            || text.string.size() > 8192 || std::any_of(text.string.begin(), text.string.end(),
                [](unsigned char value) { return value < 32 || value > 126; }))
        {
            return std::nullopt;
        }
        const float scale = gks::workstationScale(transform);
        const float height = std::hypot(text.up.x, text.up.y);
        const float baseLength = std::hypot(text.base.x, text.base.y);
        const float cap = height * scale;
        const float dot = text.up.x * text.base.x + text.up.y * text.base.y;
        constexpr float tolerance = 1e-5f;
        if (!(cap > 0 && cap <= 1024 && baseLength > 0)
            || std::abs(dot) > tolerance * baseLength * height
            || std::abs(height - baseLength) > tolerance * height)
        {
            return std::nullopt;
        }
        const float fraction = writeCapFraction();
        if (fraction <= 0)
        {
            return std::nullopt;
        }
        IDWriteTextFormat *format = writeFormat(cap / fraction);
        if (!format)
        {
            return std::nullopt;
        }

        const std::wstring printable(text.string.begin(), text.string.end());
        IDWriteTextLayout *created = nullptr;
        const HRESULT status = writeFactory->CreateTextLayout(printable.data(),
            static_cast<UINT32>(printable.size()), format, 32768, 4096, &created);
        WriteLayout result;
        result.layout.reset(created);
        DWRITE_LINE_METRICS line{};
        UINT32 lines = 0;
        if (FAILED(status) || FAILED(result.layout->GetMetrics(&result.metrics))
            || FAILED(result.layout->SetMaxWidth(result.metrics.widthIncludingTrailingWhitespace))
            || FAILED(result.layout->SetMaxHeight(result.metrics.height))
            || FAILED(result.layout->GetMetrics(&result.metrics))
            || FAILED(result.layout->GetOverhangMetrics(&result.ink))
            || FAILED(result.layout->GetLineMetrics(&line, 1, &lines)) || lines != 1)
        {
            return std::nullopt;
        }
        result.base = {text.base.x / (baseLength * scale), text.base.y / (baseLength * scale)};
        result.up = {text.up.x / cap, text.up.y / cap};
        const float advance = result.metrics.widthIncludingTrailingWhitespace;
        switch (text.alignment.hor)
        {
        case GAH_CENTER: result.left = -advance / 2; break;
        case GAH_RIGHT: result.left = -advance; break;
        default: break;
        }
        result.top = alignedBaseline(text.alignment.ver, line, cap) - line.baseline;
        return result;
    }

    static D2D1_RENDER_TARGET_PROPERTIES targetProperties(D2D1_RENDER_TARGET_TYPE type)
    {
        return D2D1::RenderTargetProperties(type, pixelFormat, 96.0f, 96.0f);
    }

    bool createWicTarget()
    {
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

    bool createWindowTargets()
    {
        return createWindowTarget(D2D1_RENDER_TARGET_TYPE_HARDWARE)
            || createWindowTarget(D2D1_RENDER_TARGET_TYPE_SOFTWARE);
    }

    bool createWindowTarget(D2D1_RENDER_TARGET_TYPE type)
    {
        if (gate && FAILED(gate(window, type, gateContext)))
        {
            return false;
        }
        return createWindowTarget(type, true) || createWindowTarget(type, false);
    }

    bool createWindowTarget(D2D1_RENDER_TARGET_TYPE type, bool capture)
    {
        const D2D1_SIZE_U extent = D2D1::SizeU(size.x, size.y);
        ID2D1HwndRenderTarget *created = nullptr;
        D2D1_RENDER_TARGET_PROPERTIES properties = targetProperties(type);
        if (capture)
        {
            properties.usage = D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE;
        }
        const HRESULT status = factory->CreateHwndRenderTarget(properties,
            D2D1::HwndRenderTargetProperties(window, extent), &created);
        ComPtr<ID2D1HwndRenderTarget> surface(created);
        if (FAILED(status))
        {
            return false;
        }
        ID2D1BitmapRenderTarget *bitmap = nullptr;
        const HRESULT buffered = surface->CreateCompatibleRenderTarget(
            D2D1::SizeF(static_cast<float>(size.x), static_cast<float>(size.y)), extent,
            pixelFormat, capture ? D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_GDI_COMPATIBLE
                : D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &bitmap);
        ComPtr<ID2D1BitmapRenderTarget> compatible(bitmap);
        if (FAILED(buffered))
        {
            return false;
        }
        ID2D1GdiInteropRenderTarget *interop = nullptr;
        if (capture && FAILED(compatible->QueryInterface(IID_PPV_ARGS(&interop))))
        {
            return false;
        }
        windowReadback.reset(interop);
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

    bool finishDrawing() const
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

    bool selectEchoBrush(Gint index)
    {
        const std::uint32_t value = palette[index];
        if (!echoBrush)
        {
            ID2D1SolidColorBrush *created = nullptr;
            const HRESULT status = display->CreateSolidColorBrush(D2D1::ColorF(value), &created);
            echoBrush.reset(created);
            if (FAILED(status))
            {
                return false;
            }
        }
        else if (echoColor != value)
        {
            echoBrush->SetColor(D2D1::ColorF(value));
        }
        echoColor = value;
        return true;
    }

    void paintEchoPaths(const gks::InputEcho &echo, const Gtran &projection)
    {
        for (const gks::EchoPath &path : echo.paths)
        {
            if (path.points.size() < 2 || !selectEchoBrush(path.line.color))
            {
                continue;
            }
            const ComPtr<ID2D1PathGeometry> geometry = makePolyline(path.points, projection,
                1, path.filled, path.filled);
            if (!geometry)
            {
                continue;
            }
            if (path.filled)
            {
                display->FillGeometry(geometry.get(), echoBrush.get());
            }
            else
            {
                display->DrawGeometry(geometry.get(), echoBrush.get(),
                    nativeWidth(path.line.width), strokeStyle(path.line.type));
            }
        }
    }

    void paintEchoRectangles(const gks::InputEcho &echo)
    {
        for (const gks::EchoRectangle &rectangle : echo.rectangles)
        {
            const gks::IndexedPattern tile = rectangle.fill.interior == GPATTERN && !rectangle.pattern
                ? gks::indexedRasterTile(rectangle.fill.style, gks::postScriptPredefinedPattern)
                : gks::IndexedPattern{};
            const gks::IndexedPattern *pattern = rectangle.pattern ? rectangle.pattern.get()
                : (tile.colors.empty() ? nullptr : &tile);
            gks::drawEchoRectangle(rectangle, pattern, echo.area, size.y - 1,
                [&](int x, int y, int length, Gint color)
                {
                    if (selectEchoBrush(color))
                    {
                        display->FillRectangle(D2D1::RectF(static_cast<float>(x),
                            static_cast<float>(y), static_cast<float>(x + length),
                            static_cast<float>(y + 1)), echoBrush.get());
                    }
                });
        }
    }

    void paintEchoLabels(const gks::InputEcho &echo)
    {
        if (echo.labels.empty() || !selectEchoBrush(1))
        {
            return;
        }
        IDWriteTextFormat *format = writeFormat(12);
        if (!format)
        {
            return;
        }
        for (const gks::EchoLabel &label : echo.labels)
        {
            const std::wstring text(label.text.begin(), label.text.end());
            IDWriteTextLayout *created = nullptr;
            const HRESULT status = writeFactory->CreateTextLayout(text.data(),
                static_cast<UINT32>(text.size()), format, 32768, 256, &created);
            const ComPtr<IDWriteTextLayout> layout(created);
            if (SUCCEEDED(status))
            {
                display->DrawTextLayout(devicePoint(label.anchor), layout.get(), echoBrush.get());
            }
        }
    }

    void paintInputEcho(const gks::InputEcho &echo)
    {
        const Glimit viewport{0, size.x - 1.0f, 0, size.y - 1.0f};
        const Gtran projection{viewport, viewport};
        const gks::MarkerPixelClip bounds =
            gks::markerPixelClip(projection, &echo.area, 1, size.x, size.y);
        if (!visible(bounds))
        {
            return;
        }
        const TargetClip region(*display, bounds);
        paintEchoPaths(echo, projection);
        paintEchoRectangles(echo);
        paintEchoLabels(echo);
    }

    void paint(HWND handle)
    {
        const bool presentation = std::exchange(paintQueuedByGks, false);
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
                for (const std::optional<gks::InputEcho> &frame : input.echoes().values())
                {
                    if (frame)
                    {
                        gks::paintDisplayEcho(*frame, input.scale(),
                            [&](const gks::InputEcho &projected) { paintInputEcho(projected); });
                    }
                }
                drawStatus = display->EndDraw();
            }
            else
            {
                drawStatus = status;
            }
        }
        EndPaint(handle, &state);
        if (!presentation && SUCCEEDED(drawStatus))
        {
            redraw.notify(*this, GREDRAW_EXPOSURE);
        }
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
        if (owner)
        {
            if (const std::optional<LRESULT> result = owner->input.windowMessage(handle, message, wParam, lParam))
            {
                return *result;
            }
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

    ComApartment apartment;
    ComPtr<ID2D1Factory> factory;
    mutable ComPtr<IDWriteFactory> writeFactory;
    mutable ComPtr<IDWriteTextFormat> textFormat;
    mutable float formatSize = 0;
    mutable float capFraction = 0;
    ComPtr<IWICBitmap> pixels;
    ComPtr<ID2D1RenderTarget> wicTarget;
    ComPtr<ID2D1HwndRenderTarget> display;
    ComPtr<ID2D1BitmapRenderTarget> backing;
    ComPtr<ID2D1GdiInteropRenderTarget> windowReadback;
    std::array<std::uint32_t, gks::direct2dColorCount> palette{};
    std::array<ComPtr<ID2D1StrokeStyle>, 3> strokes;
    ComPtr<ID2D1SolidColorBrush> solidBrush;
    std::uint32_t brushColor = 0;
    Gipoint size{gks::direct2dWidth, gks::direct2dHeight};
    HWND window = nullptr;
    gks::Win32Input input{window};
    ComPtr<ID2D1SolidColorBrush> echoBrush;
    std::uint32_t echoColor = 0;
    bool paintQueuedByGks = false;
    gks::DisplayRedrawNotifier redraw;
    gks::Direct2dTargetGate gate;
    void *gateContext;
    mutable HRESULT drawStatus = S_OK;
    mutable bool drawing = false;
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

bool gks::drawDirect2dNative(Workstation &workstation, const Gdirect2ddrawing &drawing)
{
    Direct2dWorkstation *target = dynamic_cast<Direct2dWorkstation *>(&workstation);
    return target && target->drawNative(drawing);
}

Gwin32window gks::direct2dWindow(const Workstation &workstation)
{
    const Direct2dWorkstation *target = dynamic_cast<const Direct2dWorkstation *>(&workstation);
    return target ? target->handles() : Gwin32window{};
}

bool gks::setDirect2dRedraw(Workstation &workstation, Gint wsId, const Gdisplayredraw &registration)
{
    Direct2dWorkstation *target = dynamic_cast<Direct2dWorkstation *>(&workstation);
    return target && target->setRedraw(wsId, registration);
}

void gks::setDirect2dDisplayScale(Workstation &workstation, double scale)
{
    if (Direct2dWorkstation *target = dynamic_cast<Direct2dWorkstation *>(&workstation))
    {
        target->setDisplayScale(scale);
    }
}

void gks::notifyDirect2dRegeneration(const Workstation &workstation)
{
    if (const Direct2dWorkstation *target = dynamic_cast<const Direct2dWorkstation *>(&workstation))
    {
        target->notifyRegeneration();
    }
}

bool gks::direct2dNeedsRecovery(const Workstation &workstation)
{
    const Direct2dWorkstation *target = dynamic_cast<const Direct2dWorkstation *>(&workstation);
    return target && target->needsRecovery();
}

void gks::loseDirect2dTargetForTest(Workstation &workstation)
{
    static_cast<Direct2dWorkstation &>(workstation).loseTargetForTest();
}

std::optional<std::uint32_t> gks::direct2dPixelForTest(const Workstation &workstation, Gint x, Gint y)
{
    const Direct2dWorkstation *target = dynamic_cast<const Direct2dWorkstation *>(&workstation);
    return target ? target->pixel(x, y) : std::nullopt;
}

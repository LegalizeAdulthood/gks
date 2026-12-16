#include <gks/display_projection.h>
#include <gks/display_redraw.h>
#include <gks/gdp.h>
#include <gks/marker.h>
#include <gks/request_input.h>
#include <gks/raster_cell.h>
#include <gks/raster_pattern.h>
#include <gks/stroke_text.h>
#include <gks/x11_workstation.h>
#include <gks/x11_dials.h>
#include <gks/xinput_version.h>

#ifdef GKS_HAVE_XINPUT2
#include <gks/x11_pen_input.h>
#endif
#ifdef GKS_HAVE_XINPUT1
#include <X11/extensions/XInput.h>
#endif

#include <X11/Xlib.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrender.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <charconv>
#include <thread>
#include <cstdint>
#include <optional>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <tuple>

namespace
{
using DisplayConnection = std::unique_ptr<Display, decltype(&XCloseDisplay)>;

constexpr int fullArc = 360 * 64;
constexpr unsigned x11PointerTargets = (1u << (GFN_REQUEST_LOCATOR - GFN_REQUEST_LOCATOR))
    | (1u << (GFN_REQUEST_STROKE - GFN_REQUEST_LOCATOR))
    | (1u << (GFN_REQUEST_CHOICE - GFN_REQUEST_LOCATOR))
    | (1u << (GFN_REQUEST_PICK - GFN_REQUEST_LOCATOR));

std::string_view xgksLineDashes(Gint lineType)
{
    // One period of each corresponding entry in Xgks's xgksDASHES.
    switch (lineType)
    {
    case GLN_DASHED: return "\x04\x04";
    case GLN_DOTTED: return "\x01\x01";
    case GLN_DASHDOT: return "\x01\x02\x03\x02";
    default: return {};
    }
}

struct FillPattern
{
    unsigned int size;
    std::uint16_t rows[16];
};

#include <gks/x11_fill_patterns.inc>

constexpr Gint fillPatternCount = sizeof(fillPatterns) / sizeof(fillPatterns[0]);

const FillPattern &fillPattern(Gflinter style, Gint index)
{
    if (style == GHATCH)
    {
        return fillPatterns[index <= -1 && index >= -fillPatternCount ? -index - 1 : 0];
    }
    return fillPatterns[index >= 1 && index <= fillPatternCount ? index - 1 : 0];
}

XSegment markerSegment(int x, int y, int dx, int dy)
{
    return {static_cast<short>(x + dx), static_cast<short>(y + dy),
        static_cast<short>(x - dx), static_cast<short>(y - dy)};
}

bool supportsNativeMarker(Gint type, Gfloat radius)
{
    switch (type)
    {
    case GMK_DOT:
    case GMK_PLUS:
    case GMK_CIRCLE:
        return true;
    case GMK_STAR:
    case GMK_DIAGONAL_CROSS:
        // Xgks truncates offsets. Fall back if both diagonals would coincide.
        return radius >= 2.0f;
    default:
        return false;
    }
}

void drawXgksMarker(Display *display, Drawable target, GC gc, Gint type,
    int x, int y, Gfloat radius)
{
    const int left = static_cast<int>(x - radius);
    const int top = static_cast<int>(y - radius);
    const unsigned int diameter = static_cast<unsigned int>(2 * radius);
    switch (type)
    {
    case GMK_DOT:
        XDrawPoint(display, target, gc, x, y);
        break;
    case GMK_CIRCLE:
        XDrawArc(display, target, gc, left, top, diameter, diameter, 0, fullArc);
        break;
    case GMK_PLUS:
    {
        const int offset = static_cast<int>(radius);
        XSegment segments[]{markerSegment(x, y, -offset, 0), markerSegment(x, y, 0, offset)};
        XDrawSegments(display, target, gc, segments, 2);
        break;
    }
    default:
    {
        // Xgks uses 60-degree diagonals for both the star and the cross.
        const int dx = static_cast<int>(0.5f * radius);
        const int dy = static_cast<int>(0.866f * radius);
        XSegment segments[]{markerSegment(x, y, -static_cast<int>(radius), 0),
            markerSegment(x, y, dx, dy), markerSegment(x, y, dx, -dy)};
        if (type == GMK_STAR)
        {
            XDrawSegments(display, target, gc, segments, 3);
        }
        else
        {
            XDrawSegments(display, target, gc, segments + 1, 2);
        }
        break;
    }
    }
}

class X11Workstation : public gks::Workstation, public gks::RequestInput
{
public:
    explicit X11Workstation(DisplayConnection connection)
        : display(std::move(connection)), screen(DefaultScreen(display.get())),
          background(BlackPixel(display.get(), screen)), foreground(WhitePixel(display.get(), screen)),
          dialInput(display.get())
    {
    }

    ~X11Workstation() override
    {
        releaseRenderTarget();
        for (Picture source : renderSources)
        {
            if (source != None)
            {
                XRenderFreePicture(display.get(), source);
            }
        }
        if (nativeFont)
        {
            XFreeFont(display.get(), nativeFont);
        }
        if (graphics)
        {
            XFreeGC(display.get(), graphics);
        }
        if (presentation)
        {
            XFreeGC(display.get(), presentation);
        }
        if (patternPixmap != None)
        {
            XFreePixmap(display.get(), patternPixmap);
        }
        if (backing != None)
        {
            XFreePixmap(display.get(), backing);
        }
        if (window != None)
        {
            XDestroyWindow(display.get(), window);
        }
    }

    Gx11handles handles() const { return {display.get(), window}; }
    unsigned changesForTest() const { return gcChanges; }

    bool setRedraw(Gint wsId, const Gdisplayredraw &registration)
    {
        if (window == None)
        {
            return false;
        }
        redraw.set(wsId, registration);
        return true;
    }

    void setDisplayScale(double scale) { deviceScale = scale; }

    void notifyRegeneration() const
    {
        if (window != None)
        {
            redraw.notify(*this, GREDRAW_REGENERATION);
        }
    }

    bool drawNative(const Gx11drawing &drawing)
    {
        if (window == None)
        {
            return false;
        }

        Display *connection = display.get();
        XGCValues values{};
        values.graphics_exposures = False;
        const auto freeGc = [connection](GC native) { XFreeGC(connection, native); };
        const std::unique_ptr<_XGC, decltype(freeGc)> native{
            XCreateGC(connection, backing, GCGraphicsExposures, &values), freeGc};
        if (!native)
        {
            return false;
        }

        drawing.draw(connection, backing, native.get(), drawing.context);
        markDrawn();
        return true;
    }

    bool open(bool useRender, int pen, bool numbered, std::vector<int> sources)
    {
        Display *connection = display.get();
        window = XCreateSimpleWindow(connection, RootWindow(connection, screen), 0, 0,
            gks::x11Width, gks::x11Height, 0, foreground, background);
        if (window == None)
        {
            return false;
        }

        backing = XCreatePixmap(connection, window, gks::x11Width, gks::x11Height,
            DefaultDepth(connection, screen));
        if (backing == None)
        {
            return false;
        }

        XGCValues values{};
        values.graphics_exposures = False;
        graphics = XCreateGC(connection, backing, GCGraphicsExposures, &values);
        presentation = XCreateGC(connection, backing, GCGraphicsExposures, &values);
        if (!graphics || !presentation)
        {
            return false;
        }

        if (useRender)
        {
            initializeRender();
        }
        configurePen(pen);
        numberedValuators = numbered;
        if (!sources.empty())
        {
            dialInput.configure(inputExtension(), std::move(sources));
        }
        XStoreName(connection, window, "GKS");
        XSelectInput(connection, window, ExposureMask | StructureNotifyMask);
        clear(GALWAYS);
        XMapWindow(connection, window);
        XSync(connection, False);
        return true;
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        if (lineType != GLN_SOLID || !renderLine(points, transform, colorIndex, widthScale, clip))
        {
            drawPolyline(points, transform, lineType, colorIndex, widthScale, clip, false);
        }
    }

    void drawPolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip,
        bool keepClip)
    {
        Display *connection = display.get();
        const unsigned int pixels = static_cast<unsigned int>(std::lround(
            std::clamp(widthScale, 1.0f, static_cast<Gfloat>(gks::x11MaxLineWidth))));
        const bool wide = pixels > 1;
        if (wide)
        {
            const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip,
                gks::workstationScale(transform), width, height);
            if (bounds.left > bounds.right || bounds.top > bounds.bottom
                || !fitsXCoordinate(bounds.left) || !fitsXCoordinate(bounds.top))
            {
                return;
            }
            setGraphicsClip(bounds);
        }
        else if (!keepClip)
        {
            clearGraphicsClip();
        }

        selectStroke(lineType, widthScale);
        selectFill(FillSolid);
        selectForeground(colorIndex == 0 ? background : foreground);
        gks::forEachDevicePolyline(points, transform,
            [&](const std::vector<Gpoint> &path)
            {
                std::vector<XPoint> vertices;
                vertices.reserve(path.size());
                for (const Gpoint &point : path)
                {
                    vertices.push_back({static_cast<short>(std::lround(point.x)),
                        static_cast<short>(height - 1 - std::lround(point.y))});
                }
                XDrawLines(connection, backing, graphics, vertices.data(),
                    static_cast<int>(vertices.size()), CoordModeOrigin);
                markDrawn();
            });

    }

    bool drawGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const std::optional<XArc> arc = encodeArc(curve, transform, scale);
        if (!arc)
        {
            return false;
        }
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip, scale, width, height);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return true;
        }
        if (!validArcClip(bounds))
        {
            return false;
        }
        setGraphicsClip(bounds);
        selectStroke(stroke.type, stroke.width);
        selectFill(FillSolid);
        selectForeground(stroke.color == 0 ? background : foreground);
        drawArc(*arc);
        markDrawn();
        return true;
    }

    bool fillGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area) override
    {
        if (area.interior != GSOLID && area.interior != GHOLLOW)
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const std::optional<XArc> arc = encodeArc(curve, transform, scale);
        if (!arc)
        {
            return false;
        }
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform, clip, scale, width, height);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return true;
        }
        if (!validArcClip(bounds))
        {
            return false;
        }
        setGraphicsClip(bounds);
        selectFill(FillSolid);
        selectForeground(area.colorIndex == 0 ? background : foreground);
        if (area.interior == GHOLLOW)
        {
            selectLine(0, LineSolid);
            drawArc(*arc);
            if (curve.identifier == GGDP_CHORD || curve.identifier == GGDP_SECTOR)
            {
                XPoint closure[]{arcPoint(curve.end, transform, scale),
                    arcPoint(curve.identifier == GGDP_SECTOR ? curve.center : curve.start, transform, scale),
                    arcPoint(curve.start, transform, scale)};
                XDrawLines(display.get(), backing, graphics, closure,
                    curve.identifier == GGDP_SECTOR ? 3 : 2, CoordModeOrigin);
            }
        }
        else
        {
            const int mode = curve.identifier == GGDP_CHORD ? ArcChord : ArcPieSlice;
            selectGc(activeArcMode, mode, [&](int desired) { XSetArcMode(display.get(), graphics, desired); });
            XFillArc(display.get(), backing, graphics, arc->x, arc->y,
                arc->width, arc->height, arc->angle1, arc->angle2);
        }
        markDrawn();
        return true;
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex, Gfloat deviceRadius) override
    {
        if (!supportsNativeMarker(type, deviceRadius))
        {
            return false;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint device = gks::mapWorkstationPoint(center, transform, scale);
        const double x = std::round(device.x);
        const double y = height - 1 - std::round(device.y);
        const double extent = type == GMK_DOT ? 0.0 : std::ceil(deviceRadius);
        if (!fitsXCoordinate(x - extent) || !fitsXCoordinate(x + extent)
            || !fitsXCoordinate(y - extent) || !fitsXCoordinate(y + extent))
        {
            return false;
        }

        const gks::MarkerPixelClip bounds =
            gks::markerPixelClip(transform, clip, scale, width, height);
        if (!bounds.intersects(x, y, extent))
        {
            return true;
        }
        if (!fitsXCoordinate(bounds.left) || !fitsXCoordinate(bounds.top))
        {
            return false;
        }

        Display *connection = display.get();
        setGraphicsClip(bounds);
        selectLine(0, LineSolid);
        selectFill(FillSolid);
        selectForeground(colorIndex == 0 ? background : foreground);
        drawXgksMarker(connection, backing, graphics, type, static_cast<int>(x),
            static_cast<int>(y), deviceRadius);
        markDrawn();
        return true;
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

        if (area.interior == GSOLID && renderShape(area.points, transform, area.colorIndex, bounds))
        {
            return;
        }

        if (gks::needsAffinePattern(area))
        {
            const gks::IndexedPattern predefined = area.indexedPattern ? gks::IndexedPattern{}
                : gks::indexedRasterTile(area.styleIndex, gks::x11PredefinedPattern);
            const gks::IndexedPattern &tile = area.indexedPattern ? *area.indexedPattern : predefined;
            clearGraphicsClip();
            selectFill(FillSolid);
            if (gks::drawAffinePattern(area, tile, transform, scale, height - 1, bounds,
                [&](int x, int y, int length, Gint color) {
                    if ((!color && !area.indexedPattern) || !fitsXCoordinate(x) || !fitsXCoordinate(y))
                    {
                        return;
                    }
                    selectForeground(color && (area.indexedPattern || area.colorIndex != 0)
                        ? foreground : background);
                    XFillRectangle(display.get(), backing, graphics, x, y, static_cast<unsigned>(length), 1);
                }))
            {
                markDrawn();
                return;
            }
        }

        std::vector<XPoint> vertices;
        const bool encoded = encodeFillVertices(area.points, transform, scale, vertices);
        const bool nativeClip = fitsXCoordinate(bounds.left) && fitsXCoordinate(bounds.top);
        const bool hollow = area.interior == GHOLLOW
            || (area.interior != GSOLID && area.interior != GPATTERN && area.interior != GHATCH);
        if (hollow && (!encoded || !nativeClip))
        {
            std::vector<Gpoint> outline = area.points;
            outline.push_back(outline.front());
            const gks::PolylineVisitor draw = [&](const std::vector<Gpoint> &path)
            {
                polyline(path, transform, GLN_SOLID, area.colorIndex, 1.0f, nullptr);
            };
            if (clip)
            {
                gks::forEachClippedPolyline(outline, *clip, draw);
            }
            else
            {
                draw(outline);
            }
            return;
        }

        Display *connection = display.get();
        selectForeground(area.colorIndex == 0 ? background : foreground);
        applyFillPattern(area, transform, scale);
        if (nativeClip)
        {
            setGraphicsClip(bounds);
        }
        else
        {
            clearGraphicsClip();
        }
        if (hollow)
        {
            selectLine(0, LineSolid);
            vertices.push_back(vertices.front());
            XDrawLines(connection, backing, graphics, vertices.data(),
                static_cast<int>(vertices.size()), CoordModeOrigin);
        }
        else if (encoded && nativeClip)
        {
            selectGc(activeFillRule, EvenOddRule,
                [&](int rule) { XSetFillRule(connection, graphics, rule); });
            XFillPolygon(connection, backing, graphics, vertices.data(),
                static_cast<int>(vertices.size()), Complex, CoordModeOrigin);
        }
        else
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
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return;
        }

        clearGraphicsClip();
        selectFill(FillSolid);
        bool drew = false;
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                drew |= fillCell(array.cellRectangle(column, row), array.colorAt(column, row),
                    transform, scale, bounds);
            }
        }
        if (drew)
        {
            markDrawn();
        }
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const gks::MarkerPixelClip bounds = textClip(text, transform);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return;
        }

        const bool nativeClip = fitsXCoordinate(bounds.left) && fitsXCoordinate(bounds.top);
        if (nativeClip)
        {
            setGraphicsClip(bounds);
        }
        else
        {
            clearGraphicsClip();
        }
        if (const std::optional<NativeText> layout = realizeText(text, transform, nativeClip))
        {
            Display *connection = display.get();
            selectForeground(text.colorIndex == 0 ? background : foreground);
            selectFill(FillSolid);
            selectGc(activeFont, layout->font->fid,
                [&](Font font) { XSetFont(connection, graphics, font); });
            XDrawString(connection, backing, graphics, layout->x, layout->y,
                text.string.data(), static_cast<int>(text.string.size()));
            markDrawn();
            return;
        }
        const gks::PolylineVisitor drawStroke = [&](const std::vector<Gpoint> &points)
        {
            drawPolyline(points, transform, GLN_SOLID, text.colorIndex, 1.0f, nullptr, true);
        };
        gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &points)
        {
            if (nativeClip || !clip)
            {
                drawStroke(points);
            }
            else
            {
                gks::forEachClippedPolyline(points, *clip, drawStroke);
            }
        });
    }

    bool textExtent(const gks::Text &text, const Gtran &transform,
        Gextent &extent) const override
    {
        const gks::MarkerPixelClip bounds = textClip(text, transform);
        const bool nativeClip = fitsXCoordinate(bounds.left) && fitsXCoordinate(bounds.top);
        const std::optional<NativeText> layout = realizeText(text, transform, nativeClip);
        extent = layout ? layout->extent : gks::strokeTextExtent(text);
        return true;
    }

    bool supportsPixelReadback() const override { return true; }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        return format == GPIXEL_RGB;
    }

    bool readDevicePixels(const Gpixelread &request, Gint *pixels) override
    {
        return readBackingPixels(request.upperLeft, request.dimensions, pixels,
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
        const auto destroy = [](XImage *image) { XDestroyImage(image); };
        const std::unique_ptr<XImage, decltype(destroy)> image(XGetImage(display.get(),
            backing, upperLeft.x, height - 1 - upperLeft.y, dimensions.x,
            dimensions.y, AllPlanes, ZPixmap), destroy);
        if (!image)
        {
            return false;
        }
        if (!rgb)
        {
            for (Gint row = 0; row < dimensions.y; ++row)
            {
                for (Gint column = 0; column < dimensions.x; ++column)
                {
                    colors[row * stride + column] =
                        XGetPixel(image.get(), column, row) == background ? 0 : 1;
                }
            }
            return true;
        }
        return readPixmapRgb(*image, dimensions, colors, stride);
    }

    bool clear(Gclrflag flag) override
    {
        if (flag == GALWAYS || hasDrawing)
        {
            clearGraphicsClip();
            selectFill(FillSolid);
            selectForeground(background);
            XFillRectangle(display.get(), backing, graphics, 0, 0, width, height);
            dirty = true;
            hasDrawing = false;
        }
        return true;
    }

    bool prepareRegeneration(Gipoint &newSize) override
    {
        pollEvents();
        if (window == None || (width == requestedWidth && height == requestedHeight))
        {
            return true;
        }

        Display *connection = display.get();
        Pixmap replacement = XCreatePixmap(connection, window, requestedWidth, requestedHeight,
            DefaultDepth(connection, screen));
        if (replacement == None)
        {
            return false;
        }

        releaseRenderTarget();
        XFreePixmap(connection, backing);
        backing = replacement;
        if (renderFormat)
        {
            renderTarget = XRenderCreatePicture(connection, backing, renderFormat, 0, nullptr);
        }
        width = requestedWidth;
        height = requestedHeight;
        newSize = {width, height};
        return true;
    }

    bool message(const Gchar *text) override
    {
        pollEvents();
        if (window == None || !XStoreName(display.get(), window, text))
        {
            return false;
        }
        XFlush(display.get());
        return true;
    }

    bool supportsInteractiveInput() const override { return window != None; }
    gks::RequestInput *requestInput() override { return this; }

    Gint valuatorCount(Gint profileCount) const override
    {
        return numberedValuators ? gks::dialCount : profileCount;
    }

    GError changeMode(GFunction function, Gint device, Gimode mode, Gesw echo) override
    {
        if (function == GFN_SET_VALUATOR_MODE && device > 1 && device <= gks::dialCount)
        {
            std::optional<Gesw> &slot = dialModes[device - 2];
            const std::optional<Gesw> previous = slot;
            slot = mode == GREQUEST ? std::nullopt : std::optional<Gesw>{echo};
            if (!syncInputSubscription())
            {
                slot = previous;
                return GERROR_IO_ERROR_WHILE_READING_WS;
            }
            return GERROR_NONE;
        }
        const gks::ContinuousInputModes previous = continuousModes;
        continuousModes.set(function, mode, echo);
        if (!syncInputSubscription())
        {
            continuousModes = previous;
            return GERROR_IO_ERROR_WHILE_READING_WS;
        }
        return GERROR_NONE;
    }

    void waitForEcho() override
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }

    void setEcho(GFunction request, std::optional<gks::InputEcho> echo) override
    {
        repaintInputEcho(inputEchoes.set(request, std::move(echo)));
    }

    void setDeviceEcho(GFunction function, Gint device, std::optional<gks::InputEcho> echo) override
    {
        if (function == GFN_REQUEST_VALUATOR && device > 1 && device <= gks::dialCount)
        {
            std::optional<gks::InputEcho> &slot = dialEchoes[device - 2];
            const bool changed = slot || echo;
            slot = std::move(echo);
            repaintInputEcho(changed);
        }
        else
        {
            setEcho(function, std::move(echo));
        }
    }

    void repaintInputEcho(bool changed)
    {
        if (changed && window != None)
        {
            present();
            XFlush(display.get());
        }
    }

    void stopContinuousInput() override
    {
        continuousModes = {};
        dialModes = {};
        for (Gint device = 2; device <= gks::dialCount; ++device)
        {
            setDeviceEcho(GFN_REQUEST_VALUATOR, device, std::nullopt);
        }
        for (GFunction request : gks::inputRequests)
        {
            setEcho(request, std::nullopt);
        }
        syncInputSubscription();
    }

    bool begin(const gks::InputPrompt &prompt) override
    {
        pollEvents();
        requestingInput = true;
        requestingDial = numberedValuators && prompt.function == GFN_REQUEST_VALUATOR;
        requestEcho = prompt.echo == GECHO;
        if (!syncInputSubscription())
        {
            return false;
        }
        if (requestEcho && !prompt.initialText.empty())
        {
            echoText(prompt.initialText, prompt.initialText.size());
        }
        return true;
    }

    void selectPollDevice(std::optional<GFunction> request, Gint device) override
    {
        polledDial = numberedValuators && request == GFN_REQUEST_VALUATOR ? device : 0;
    }

    gks::InputEvent read() override { return nextInput(true); }
    gks::InputEvent poll() override { return nextInput(false); }

    gks::InputEvent nextInput(bool blocking)
    {
        using gks::InputEventKind;
        if (pendingTrigger)
        {
            pendingTrigger = false;
            gks::InputEvent trigger{InputEventKind::Trigger, {}};
            if (numberedValuators)
            {
                trigger.targets = x11PointerTargets;
            }
            if (requestingDial)
            {
                trigger.target = GFN_REQUEST_LOCATOR;
            }
            return trigger;
        }
        while (window != None)
        {
            if (!blocking && XPending(display.get()) == 0)
            {
                return {InputEventKind::Idle, {}};
            }
            XEvent event{};
            XNextEvent(display.get(), &event);
#ifdef GKS_HAVE_XINPUT1
            if (dialInput.isLegacyMotion(event.type))
            {
                if (dialFocused)
                {
                    if (const std::optional<gks::InputEvent> input = makeDialEvent(dialInput.readLegacy(event)))
                    {
                        return *input;
                    }
                }
                continue;
            }
#endif
            switch (event.type)
            {
#ifdef GKS_HAVE_XINPUT2
            case GenericEvent:
                if (const std::optional<gks::InputEvent> input = readXInputEvent(event.xcookie))
                {
                    return *input;
                }
                break;
#endif
            case ButtonPress:
                if (penControlsPointer() && !event.xbutton.send_event)
                {
                    break;
                }
                if (event.xbutton.button != Button1)
                {
                    if (requestingDial)
                    {
                        break;
                    }
                    return {InputEventKind::Break, {}};
                }
                pendingTrigger = true;
                return displayPositionEvent(event.xbutton.x, event.xbutton.y);
            case MotionNotify:
                if (!penControlsPointer() || event.xmotion.send_event)
                {
                    return displayPositionEvent(event.xmotion.x, event.xmotion.y);
                }
                break;
            case FocusIn:
                if (event.xfocus.mode == NotifyNormal && event.xfocus.window == window)
                {
                    dialFocused = true;
                }
                break;
            case FocusOut:
                if (event.xfocus.mode == NotifyNormal && event.xfocus.window == window)
                {
                    dialFocused = false;
                    return {InputEventKind::Break, {}};
                }
                break;
            case KeyPress:
            {
                KeySym key = NoSymbol;
                char text[8]{};
                const int length = XLookupString(&event.xkey, text, sizeof(text), &key, nullptr);
                switch (key)
                {
                case XK_Return:
                case XK_KP_Enter: return keyboardEvent(InputEventKind::Trigger);
                case XK_Escape: return {InputEventKind::Break, {}};
                case XK_Left: return keyboardEvent(InputEventKind::CursorLeft);
                case XK_Right: return keyboardEvent(InputEventKind::CursorRight);
                default:
                    if (length == 1)
                    {
                        return keyboardEvent(InputEventKind::Key, text[0]);
                    }
                }
                break;
            }
            default:
                handleWindowEvent(event);
                if (event.type == Expose && !update())
                {
                    return {InputEventKind::Failed, {}};
                }
            }
        }
        return {InputEventKind::Closed, {}};
    }

    void echoText(std::string_view text, std::size_t cursor) override
    {
        if (window == None)
        {
            return;
        }
        if (!savedTitle)
        {
            char *name = nullptr;
            XFetchName(display.get(), window, &name);
            const std::unique_ptr<char, decltype(&XFree)> ownedName(name, XFree);
            savedTitle = name ? name : "";
        }
        std::string title(text);
        title.insert(cursor, 1, '|');
        XStoreName(display.get(), window, title.c_str());
        XFlush(display.get());
    }

    void end() override
    {
        requestingInput = false;
        requestingDial = false;
        requestEcho = false;
        restoreInputTitle();
        pendingTrigger = false;
        syncInputSubscription();
    }

    bool update() override
    {
        pollEvents();
        Display *connection = display.get();
        if (window != None && dirty)
        {
            present();
        }
        XSync(connection, False);
        if (std::exchange(exposurePending, false) && window != None)
        {
            redraw.notify(*this, GREDRAW_EXPOSURE);
        }
        return true;
    }

    bool close() override
    {
        redraw.set(0, {});
        // Consume a server-side destruction notification before teardown.
        return update();
    }

private:
    bool readPixmapRgb(XImage &image, Gipoint size, Gint *pixels, std::size_t stride) const
    {
        std::unordered_map<unsigned long, std::size_t> indices;
        std::vector<XColor> values;
        for (Gint y = 0; y < size.y; ++y)
        {
            for (Gint x = 0; x < size.x; ++x)
            {
                const unsigned long pixel = XGetPixel(&image, x, y);
                if (indices.try_emplace(pixel, values.size()).second)
                {
                    XColor color{};
                    color.pixel = pixel;
                    values.push_back(color);
                }
            }
        }

        const Colormap colormap = DefaultColormap(display.get(), screen);
        constexpr std::size_t maxBatch = 256;
        for (std::size_t first = 0; first < values.size(); first += maxBatch)
        {
            const int count = static_cast<int>(std::min(maxBatch, values.size() - first));
            if (!XQueryColors(display.get(), colormap, values.data() + first, count))
            {
                return false;
            }
        }
        for (Gint y = 0; y < size.y; ++y)
        {
            for (Gint x = 0; x < size.x; ++x)
            {
                Gint &pixel = pixels[y * stride + x];
                const XColor &color = values[indices.at(XGetPixel(&image, x, y))];
                pixel = ((color.red >> 8) << 16) | ((color.green >> 8) << 8) | (color.blue >> 8);
            }
        }
        return true;
    }

    gks::InputEvent displayPositionEvent(double x, double y) const
    {
        const Gpoint position{static_cast<Gfloat>(x), static_cast<Gfloat>(requestedHeight - 1 - y)};
        gks::InputEvent event{gks::InputEventKind::Position, gks::scaleDisplayPoint(position, 1 / deviceScale)};
        if (numberedValuators)
        {
            event.targets = x11PointerTargets;
        }
        return event;
    }

    gks::InputEvent keyboardEvent(gks::InputEventKind kind, Gchar key = {}) const
    {
        gks::InputEvent event{kind, {}, key};
        if (!requestingInput && polledDial > 0)
        {
            event.target = GFN_REQUEST_VALUATOR;
            event.valuatorDevice = polledDial;
        }
        return event;
    }

    void paintInputEcho(const gks::InputEcho &echo) const
    {
        Display *connection = display.get();
        const int left = static_cast<int>(std::ceil(echo.area.xmin));
        const int right = static_cast<int>(std::floor(echo.area.xmax));
        const int top = height - 1 - static_cast<int>(std::floor(echo.area.ymax));
        const int bottom = height - 1 - static_cast<int>(std::ceil(echo.area.ymin));
        if (left > right || top > bottom)
        {
            return;
        }
        XRectangle bounds{static_cast<short>(left), static_cast<short>(top),
            static_cast<unsigned short>(right - left + 1), static_cast<unsigned short>(bottom - top + 1)};
        XSetClipRectangles(connection, presentation, 0, 0, &bounds, 1, Unsorted);
        for (const gks::EchoPath &path : echo.paths)
        {
            const unsigned pixels = static_cast<unsigned>(std::lround(std::clamp(path.line.width,
                1.0f, static_cast<Gfloat>(gks::x11MaxLineWidth))));
            const std::string_view dashes = xgksLineDashes(path.line.type);
            XSetLineAttributes(connection, presentation, pixels,
                dashes.empty() ? LineSolid : LineOnOffDash, CapButt, JoinRound);
            if (!dashes.empty())
            {
                XSetDashes(connection, presentation, 0, dashes.data(), static_cast<int>(dashes.size()));
            }
            XSetForeground(connection, presentation, path.line.color == 0 ? background : foreground);
            if (path.filled)
            {
                std::vector<XPoint> points;
                points.reserve(path.points.size());
                for (const Gpoint &point : path.points)
                {
                    points.push_back({static_cast<short>(std::lround(point.x)),
                        static_cast<short>(height - 1 - std::lround(point.y))});
                }
                XFillPolygon(connection, window, presentation, points.data(),
                    static_cast<int>(points.size()), Complex, CoordModeOrigin);
                continue;
            }
            gks::forEachClippedPolyline(path.points, echo.area, [&](const std::vector<Gpoint> &run) {
                std::vector<XPoint> points;
                points.reserve(run.size());
                for (const Gpoint &point : run)
                {
                    points.push_back({static_cast<short>(std::lround(point.x)),
                        static_cast<short>(height - 1 - std::lround(point.y))});
                }
                XDrawLines(connection, window, presentation, points.data(),
                    static_cast<int>(points.size()), CoordModeOrigin);
            });
        }
        for (const gks::EchoRectangle &rectangle : echo.rectangles)
        {
            const gks::IndexedPattern tile = rectangle.fill.interior == GPATTERN && !rectangle.pattern
                ? gks::indexedRasterTile(rectangle.fill.style, gks::x11PredefinedPattern)
                : gks::IndexedPattern{};
            const gks::IndexedPattern *pattern = rectangle.pattern ? rectangle.pattern.get()
                : (tile.colors.empty() ? nullptr : &tile);
            gks::drawEchoRectangle(rectangle, pattern, echo.area, height - 1,
                [&](int x, int y, int length, Gint color) {
                    XSetForeground(connection, presentation, color ? foreground : background);
                    XFillRectangle(connection, window, presentation, x, y, static_cast<unsigned>(length), 1);
                });
        }
        if (!echo.labels.empty())
        {
            XSetForeground(connection, presentation, foreground);
            for (const gks::EchoLabel &label : echo.labels)
            {
                XDrawString(connection, window, presentation, static_cast<int>(std::lround(label.anchor.x)),
                    height - 1 - static_cast<int>(std::lround(label.anchor.y)) + 12,
                    label.text.data(), static_cast<int>(label.text.size()));
            }
        }
        XSetClipMask(connection, presentation, None);
    }

    void present()
    {
        XCopyArea(display.get(), backing, window, presentation, 0, 0, width, height, 0, 0);
        const auto paint = [this](const std::optional<gks::InputEcho> &echo) {
            if (echo)
            {
                gks::paintDisplayEcho(*echo, deviceScale,
                    [this](const gks::InputEcho &projected) { paintInputEcho(projected); });
            }
        };
        for (const std::optional<gks::InputEcho> &echo : inputEchoes.values())
        {
            paint(echo);
        }
        for (const std::optional<gks::InputEcho> &echo : dialEchoes)
        {
            paint(echo);
        }
        dirty = false;
    }

    bool fillCell(const Grect &cell, Gint colorIndex, const Gtran &transform,
        Gfloat scale, const gks::MarkerPixelClip &bounds)
    {
        const std::optional<gks::CellPixelRect> pixels =
            gks::mapCellToPixels(cell, transform, scale, height - 1, bounds);
        if (!pixels || !fitsXCoordinate(pixels->left) || !fitsXCoordinate(pixels->top))
        {
            return false;
        }

        Display *connection = display.get();
        selectForeground(colorIndex == 0 ? background : foreground);
        if (fitsXCoordinate(pixels->right) && fitsXCoordinate(pixels->bottom))
        {
            const short x1 = static_cast<short>(pixels->left);
            const short y1 = static_cast<short>(pixels->top);
            const short x2 = static_cast<short>(pixels->right);
            const short y2 = static_cast<short>(pixels->bottom);
            // Each Xgks-style cell polygon is a fixed four-point request.
            XPoint vertices[]{{x1, y1}, {x2, y1}, {x2, y2}, {x1, y2}};
            XFillPolygon(connection, backing, graphics, vertices, 4, Convex, CoordModeOrigin);
        }
        else
        {
            // The rectangle request encodes the extent independently of the origin.
            XFillRectangle(connection, backing, graphics, pixels->left, pixels->top,
                static_cast<unsigned int>(pixels->width()),
                static_cast<unsigned int>(pixels->height()));
        }
        return true;
    }

    bool encodeFillVertices(const std::vector<Gpoint> &points, const Gtran &transform,
        Gfloat scale, std::vector<XPoint> &vertices) const
    {
        // Leave room for the request header and the closing line vertex.
        const long requestSize = XMaxRequestSize(display.get());
        if (requestSize <= 4 || points.size() > static_cast<std::size_t>(requestSize - 4))
        {
            return false;
        }
        vertices.reserve(points.size() + 1);
        for (const Gpoint &point : points)
        {
            const Gpoint device = gks::mapWorkstationPoint(point, transform, scale);
            const double x = std::round(device.x);
            const double y = height - 1 - std::round(device.y);
            if (!fitsXCoordinate(x) || !fitsXCoordinate(y))
            {
                return false;
            }
            vertices.push_back({static_cast<short>(x), static_cast<short>(y)});
        }
        return true;
    }

    void applyFillPattern(const gks::FillArea &area, const Gtran &transform, Gfloat scale)
    {
        if (area.interior != GHATCH && area.interior != GPATTERN)
        {
            selectFill(FillSolid);
            return;
        }

        const FillPattern &pattern = fillPattern(area.interior, area.styleIndex);
        const int size = static_cast<int>(pattern.size);
        const bool hatch = area.interior == GHATCH;
        const gks::RasterPattern geometry = area.indexedPattern
            ? gks::realizeIndexedPattern(area, transform, scale, height - 1)
            : (hatch ? gks::RasterPattern{size, size, 0, 0}
                : gks::realizeRasterPattern(area, transform, scale, height - 1, size));
        Display *connection = display.get();
        selectGc(activeOrigin, std::pair<int, int>{geometry.xOrigin, geometry.yOrigin},
            [&](const std::pair<int, int> &origin) {
                XSetTSOrigin(connection, graphics, origin.first, origin.second);
            });
        const PatternSettings desired{&pattern, area.indexedPattern,
            geometry.width, geometry.height, hatch};
        if (patternSettings == desired)
        {
            selectFill(hatch ? FillStippled : FillTiled);
            return;
        }

        const int stride = (geometry.width + 7) / 8;
        std::vector<char> bits(stride * geometry.height);
        for (int y = 0; y < geometry.height; ++y)
        {
            const std::uint16_t row = pattern.rows[y * size / geometry.height];
            for (int x = 0; x < geometry.width; ++x)
            {
                const bool painted = area.indexedPattern
                    ? gks::indexedPatternColor(*area.indexedPattern, geometry, x, y) != 0
                    : (row & (1u << (x * size / geometry.width))) != 0;
                if (painted)
                {
                    bits[y * stride + x / 8] |= static_cast<char>(1u << (x % 8));
                }
            }
        }

        const Pixmap pixmap = hatch
            ? XCreateBitmapFromData(connection, backing, bits.data(), geometry.width, geometry.height)
            : XCreatePixmapFromBitmapData(connection, backing, bits.data(), geometry.width,
                geometry.height, foreground, background, DefaultDepth(connection, screen));
        if (pixmap == None)
        {
            selectFill(FillSolid);
            return;
        }
        ++gcChanges;
        if (hatch)
        {
            XSetStipple(connection, graphics, pixmap);
        }
        else
        {
            XSetTile(connection, graphics, pixmap);
        }
        if (patternPixmap != None)
        {
            XFreePixmap(connection, patternPixmap);
        }
        patternPixmap = pixmap;
        patternSettings = desired;
        selectFill(hatch ? FillStippled : FillTiled);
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
                if (x < end && y >= bounds.top && y <= bounds.bottom
                    && fitsXCoordinate(x) && fitsXCoordinate(y))
                {
                    XFillRectangle(display.get(), backing, graphics, static_cast<int>(x),
                        static_cast<int>(y), static_cast<unsigned int>(end - x), 1);
                }
            });
    }

    struct NativeText
    {
        XFontStruct *font;
        int x;
        int y;
        Gextent extent;
    };

    gks::MarkerPixelClip textClip(const gks::Text &text, const Gtran &transform) const
    {
        return gks::markerPixelClip(transform, text.clip ? &*text.clip : nullptr,
            gks::workstationScale(transform), width, height);
    }

    XFontStruct *selectTextFont(const gks::Text &text, Gfloat scale) const
    {
        if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
            || text.expansion != 1 || text.spacing != 0 || text.base.y != 0 || text.up.x != 0
            || text.base.x <= 0 || text.base.x != text.up.y || text.string.empty()
            || text.string.size() > 4096
            || text.alignment.ver == GAV_CAP || text.alignment.ver == GAV_HALF
            || !std::all_of(text.string.begin(), text.string.end(), [](unsigned char code)
                { return code >= 32 && code <= 126; }))
        {
            return nullptr;
        }

        if (!fontQueried)
        {
            nativeFont = XLoadQueryFont(display.get(), "fixed");
            fontQueried = true;
        }
        if (nativeFont && nativeFont->min_byte1 == 0 && nativeFont->max_byte1 == 0
            && nativeFont->min_char_or_byte2 <= 32 && nativeFont->max_char_or_byte2 >= 126
            && nativeFont->max_bounds.width > 0
            && text.string.size() * nativeFont->max_bounds.width <= std::numeric_limits<short>::max()
            && std::abs(text.up.y * scale - nativeFont->ascent) <= 0.0001f)
        {
            return nativeFont;
        }
        return nullptr;
    }

    std::optional<NativeText> realizeText(const gks::Text &text, const Gtran &transform,
        bool nativeClip) const
    {
        const Gfloat scale = gks::workstationScale(transform);
        XFontStruct *font = nativeClip ? selectTextFont(text, scale) : nullptr;
        if (!font)
        {
            return std::nullopt;
        }

        int direction = 0;
        int ascent = 0;
        int descent = 0;
        XCharStruct glyphs{};
        XTextExtents(font, text.string.data(), static_cast<int>(text.string.size()),
            &direction, &ascent, &descent, &glyphs);
        if (direction != FontLeftToRight)
        {
            return std::nullopt;
        }

        const Gfloat advance = glyphs.width;
        const Gfloat horizontal = text.alignment.hor == GAH_CENTER ? advance / 2
            : text.alignment.hor == GAH_RIGHT ? advance : 0;
        Gfloat vertical = 0;
        switch (text.alignment.ver)
        {
        case GAV_TOP: vertical = static_cast<Gfloat>(ascent); break;
        case GAV_BOTTOM: vertical = -static_cast<Gfloat>(descent); break;
        default: break;
        }
        const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
        const double x = std::round(anchor.x - horizontal);
        const double y = height - 1 - std::round(anchor.y - vertical);
        if (!fitsXCoordinate(x) || !fitsXCoordinate(x + advance) || !fitsXCoordinate(y))
        {
            return std::nullopt;
        }

        const auto point = [&](double px, double py) -> Gpoint
        {
            return {
                transform.w.xmin + static_cast<Gfloat>((px - transform.v.xmin) / scale),
                transform.w.ymin + static_cast<Gfloat>((height - 1 - py - transform.v.ymin) / scale)
            };
        };
        const double left = x + std::min(0, static_cast<int>(glyphs.lbearing));
        const double right = x + std::max(glyphs.width, glyphs.rbearing);
        const double bottom = y + std::max(descent, static_cast<int>(glyphs.descent));
        const double top = y - std::max(ascent, static_cast<int>(glyphs.ascent));
        const double concat = horizontal == 0 ? x + advance : x + horizontal;
        return NativeText{font, static_cast<int>(x), static_cast<int>(y),
            {point(concat, y - vertical), point(left, bottom), point(right, bottom),
                point(right, top), point(left, top)}};
    }

    XPoint arcPoint(Gpoint point, const Gtran &transform, Gfloat scale) const
    {
        const Gpoint pixels = gks::mapWorkstationPoint(point, transform, scale);
        return {static_cast<short>(std::lround(pixels.x)),
            static_cast<short>(height - 1 - std::lround(pixels.y))};
    }

    static bool validArcClip(const gks::MarkerPixelClip &bounds)
    {
        return fitsXCoordinate(bounds.left) && fitsXCoordinate(bounds.top)
            && bounds.right - bounds.left + 1 <= std::numeric_limits<unsigned short>::max()
            && bounds.bottom - bounds.top + 1 <= std::numeric_limits<unsigned short>::max();
    }

    std::optional<XArc> encodeArc(const gks::GdpPath &curve, const Gtran &transform, Gfloat scale) const
    {
        const std::optional<gks::AxisAlignedGdp> ellipse = gks::axisAlignedGdp(curve);
        if (!ellipse)
        {
            return std::nullopt;
        }
        const Gpoint center = gks::mapWorkstationPoint(curve.center, transform, scale);
        const double rx = ellipse->radiusX * scale;
        const double ry = ellipse->radiusY * scale;
        const double left = std::round(center.x - rx);
        const double right = std::round(center.x + rx);
        const double top = height - 1 - std::round(center.y + ry);
        const double bottom = height - 1 - std::round(center.y - ry);
        if (!fitsXCoordinate(left) || !fitsXCoordinate(right) || !fitsXCoordinate(top)
            || !fitsXCoordinate(bottom) || right <= left || bottom <= top)
        {
            return std::nullopt;
        }
        constexpr double radiansPerTurn = 6.28318530717958647692;
        constexpr double unitsPerRadian = fullArc / radiansPerTurn;
        const long sweep = std::lround(ellipse->sweep * unitsPerRadian);
        if (sweep == 0)
        {
            return std::nullopt;
        }
        return XArc{static_cast<short>(left), static_cast<short>(top),
            static_cast<unsigned short>(right - left), static_cast<unsigned short>(bottom - top),
            static_cast<short>(std::lround(ellipse->start * unitsPerRadian)), static_cast<short>(sweep)};
    }

    void drawArc(const XArc &arc)
    {
        XDrawArc(display.get(), backing, graphics, arc.x, arc.y, arc.width, arc.height,
            arc.angle1, arc.angle2);
    }

    void selectStroke(Gint type, Gfloat widthScale)
    {
        const unsigned int pixels = static_cast<unsigned int>(std::lround(
            std::clamp(widthScale, 1.0f, static_cast<Gfloat>(gks::x11MaxLineWidth))));
        const std::string_view dashes = xgksLineDashes(type);
        const bool styled = !dashes.empty();
        if (styled)
        {
            selectGc(activeDashes, dashes, [&](std::string_view value) {
                XSetDashes(display.get(), graphics, 0, value.data(), static_cast<int>(value.size()));
            });
        }
        selectLine(pixels > 1 || styled ? pixels : 0u, styled ? LineOnOffDash : LineSolid);
    }

    template<typename Value, typename Setter>
    void selectGc(std::optional<Value> &current, Value desired, const Setter &setter)
    {
        if (current != desired)
        {
            ++gcChanges;
            setter(desired);
            current = desired;
        }
    }

    void selectForeground(unsigned long pixel)
    {
        selectGc(activeForeground, pixel,
            [&](unsigned long value) { XSetForeground(display.get(), graphics, value); });
    }

    void selectFill(int fill)
    {
        selectGc(activeFillStyle, fill,
            [&](int mode) { XSetFillStyle(display.get(), graphics, mode); });
    }

    void selectLine(unsigned width, int style)
    {
        selectGc(activeLine, std::pair<unsigned, int>{width, style},
            [&](const std::pair<unsigned, int> &line) {
                XSetLineAttributes(display.get(), graphics, line.first, line.second,
                    CapButt, JoinMiter);
            });
    }

    void setGraphicsClip(const gks::MarkerPixelClip &bounds)
    {
        const std::array<int, 4> desired{static_cast<int>(bounds.left),
            static_cast<int>(bounds.top), static_cast<int>(bounds.right - bounds.left + 1),
            static_cast<int>(bounds.bottom - bounds.top + 1)};
        selectGc(activeClip, desired, [&](const std::array<int, 4> &value) {
            XRectangle rectangle{static_cast<short>(value[0]), static_cast<short>(value[1]),
                static_cast<unsigned short>(value[2]), static_cast<unsigned short>(value[3])};
            XSetClipRectangles(display.get(), graphics, 0, 0, &rectangle, 1, Unsorted);
        });
    }

    void clearGraphicsClip()
    {
        if (activeClip)
        {
            ++gcChanges;
            XSetClipMask(display.get(), graphics, None);
            activeClip.reset();
        }
    }

    void markDrawn()
    {
        dirty = true;
        hasDrawing = true;
    }

    void initializeRender()
    {
        Display *connection = display.get();
        int event = 0;
        int error = 0;
        int major = 0;
        int minor = 0;
        if (!XRenderQueryExtension(connection, &event, &error)
            || !XRenderQueryVersion(connection, &major, &minor)
            || (major == 0 && minor < 10))
        {
            return;
        }
        XRenderPictFormat *const format = XRenderFindVisualFormat(connection,
            DefaultVisual(connection, screen));
        renderMask = XRenderFindStandardFormat(connection, PictStandardA8);
        if (!format || format->type != PictTypeDirect || !renderMask
            || DefaultVisual(connection, screen)->c_class != TrueColor)
        {
            return;
        }
        renderFormat = format;
        renderTarget = XRenderCreatePicture(connection, backing, format, 0, nullptr);
        constexpr XRenderColor colors[]{{0, 0, 0, 0xffff}, {0xffff, 0xffff, 0xffff, 0xffff}};
        for (std::size_t index = 0; index < renderSources.size(); ++index)
        {
            renderSources[index] = XRenderCreateSolidFill(connection, &colors[index]);
        }
    }

    void releaseRenderTarget()
    {
        if (renderTarget != None)
        {
            XRenderFreePicture(display.get(), renderTarget);
            renderTarget = None;
            renderClip.reset();
        }
    }

    bool renderLine(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint color, Gfloat widthScale, const Glimit *clip)
    {
        if (renderTarget == None || points.size() != 2 || !std::isfinite(widthScale))
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint start = gks::mapWorkstationPoint(points[0], transform, scale);
        const Gpoint end = gks::mapWorkstationPoint(points[1], transform, scale);
        const double length = std::hypot(end.x - start.x, end.y - start.y);
        if (!(length > 0) || !std::isfinite(length))
        {
            return false;
        }
        const double width = std::round(std::clamp(widthScale, 1.0f,
            static_cast<Gfloat>(gks::x11MaxLineWidth)));
        const double dx = (start.y - end.y) * width / (2 * length);
        const double dy = (start.x - end.x) * width / (2 * length);
        const double top = height - 0.5 - start.y;
        const double bottom = height - 0.5 - end.y;
        const XPointDouble corners[]{
            {start.x + 0.5 + dx, top + dy}, {end.x + 0.5 + dx, bottom + dy},
            {end.x + 0.5 - dx, bottom - dy}, {start.x + 0.5 - dx, top - dy}};
        return renderPolygon(corners, 4, color,
            gks::markerPixelClip(transform, clip, scale, this->width, height));
    }

    bool renderShape(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint color, const gks::MarkerPixelClip &clip)
    {
        // Bound the client tessellator work. Complex polygons still use Xlib.
        if (renderTarget == None || points.size() < 3 || points.size() > 64)
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        std::vector<XPointDouble> vertices;
        vertices.reserve(points.size());
        for (Gpoint point : points)
        {
            const Gpoint device = gks::mapWorkstationPoint(point, transform, scale);
            vertices.push_back({device.x + 0.5, height - 0.5 - device.y});
        }
        return renderPolygon(vertices.data(), static_cast<int>(vertices.size()), color, clip);
    }

    bool renderPolygon(const XPointDouble *points, int count, Gint color,
        const gks::MarkerPixelClip &clip)
    {
        const Picture source = renderSources[color == 0 ? 0 : 1];
        if (source == None || !fitsXCoordinate(clip.left) || !fitsXCoordinate(clip.top)
            || !std::all_of(points, points + count, [](const XPointDouble &point) {
                return fitsXCoordinate(point.x) && fitsXCoordinate(point.y);
            }))
        {
            return false;
        }
        if (clip.left > clip.right || clip.top > clip.bottom)
        {
            return true;
        }
        const std::array<int, 4> bounds{static_cast<int>(clip.left), static_cast<int>(clip.top),
            static_cast<int>(clip.right - clip.left + 1), static_cast<int>(clip.bottom - clip.top + 1)};
        if (renderClip != bounds)
        {
            const XRectangle rectangle{static_cast<short>(bounds[0]), static_cast<short>(bounds[1]),
                static_cast<unsigned short>(bounds[2]), static_cast<unsigned short>(bounds[3])};
            XRenderSetPictureClipRectangles(display.get(), renderTarget, 0, 0, &rectangle, 1);
            renderClip = bounds;
        }
        XRenderCompositeDoublePoly(display.get(), PictOpOver, source, renderTarget, renderMask,
            0, 0, 0, 0, points, count, EvenOddRule);
        markDrawn();
        return true;
    }

    static bool fitsXCoordinate(double coordinate)
    {
        return coordinate >= std::numeric_limits<short>::min()
            && coordinate <= std::numeric_limits<short>::max();
    }

    gks::XInputVersion inputExtension()
    {
        if (!xiVersion)
        {
            int event = 0;
            int error = 0;
            const bool available = XQueryExtension(display.get(), "XInputExtension", &xiOpcode, &event, &error);
            xiVersion = gks::negotiateXInput(available, [this] { return queryModernInput(); },
                [this] { return queryLegacyInput(); });
        }
        return *xiVersion;
    }

    std::optional<gks::XInputVersion> queryModernInput()
    {
#ifdef GKS_HAVE_XINPUT2
        int major = 2;
        int minor = 1;
        const Status status = XIQueryVersion(display.get(), &major, &minor);
        if (status == Success && major >= 2)
        {
            return gks::XInputVersion{gks::XInputProtocol::Modern, minor};
        }
        if (status != BadRequest || major != 1)
        {
            return gks::XInputVersion{gks::XInputProtocol::Unavailable, 0, true};
        }
#endif
        return std::nullopt;
    }

    bool queryLegacyInput()
    {
#ifdef GKS_HAVE_XINPUT1
        const std::unique_ptr<XExtensionVersion, decltype(&XFree)> version(
            XGetExtensionVersion(display.get(), INAME), XFree);
        return version && version->present && version->major_version >= 1;
#else
        return false;
#endif
    }

    void configurePen(int requested)
    {
#ifdef GKS_HAVE_XINPUT2
        if (requested >= 0 && inputExtension().protocol == gks::XInputProtocol::Modern)
        {
            xiDevice = requested;
        }
#else
        static_cast<void>(requested);
#endif
    }

    bool penControlsPointer() const
    {
#ifdef GKS_HAVE_XINPUT2
        return xiPointerSelected;
#else
        return false;
#endif
    }

    bool selectPen(bool enable)
    {
#ifdef GKS_HAVE_XINPUT2
        if ((!xiDevice && !dialInput.usesModernPointer()) || window == None)
        {
            return false;
        }
        if (enable && xiDevice)
        {
            const Atom pressure = XInternAtom(display.get(), "Abs Pressure", True);
            int count = 0;
            const std::unique_ptr<XIDeviceInfo, decltype(&XIFreeDeviceInfo)> devices(
                XIQueryDevice(display.get(), XIAllDevices, &count), XIFreeDeviceInfo);
            pressureAxis = devices ? gks::x11PressureAxis(devices.get(), count, pressure, *xiDevice)
                : std::nullopt;
            if (!pressureAxis && !dialInput.usesModernPointer())
            {
                return false;
            }
        }
        else if (!enable && !xiPointerSelected)
        {
            return false;
        }
        unsigned char bits[XIMaskLen(XI_LASTEVENT)]{};
        if (enable)
        {
            XISetMask(bits, XI_Motion);
            XISetMask(bits, XI_ButtonPress);
        }
        XIEventMask mask{XIAllMasterDevices, static_cast<int>(sizeof(bits)), bits};
        const bool selected = XISelectEvents(display.get(), window, &mask, 1) == Success;
        xiPointerSelected = enable && selected;
        if (!xiPointerSelected)
        {
            pressureAxis.reset();
            lastPenPressure.reset();
        }
        return selected;
#else
        static_cast<void>(enable);
        return false;
#endif
    }

    static std::optional<gks::InputEvent> makeDialEvent(gks::DialReport report)
    {
        if (report.empty())
        {
            return std::nullopt;
        }
        gks::InputEvent event{gks::InputEventKind::DialMotion, {}};
        event.dials = std::move(report);
        return event;
    }

#ifdef GKS_HAVE_XINPUT2
    std::optional<gks::InputEvent> readXInputEvent(XGenericEventCookie &cookie)
    {
        if (cookie.extension != xiOpcode)
        {
            return std::nullopt;
        }
        const gks::X11InputCookie packet(display.get(), cookie);
        if (!packet.data())
        {
            return std::nullopt;
        }
        switch (cookie.evtype)
        {
        case XI_RawMotion:
            if (dialFocused)
            {
                return makeDialEvent(dialInput.readRaw(*static_cast<const XIRawEvent *>(packet.data())));
            }
            break;
        case XI_HierarchyChanged:
            dialInput.hierarchyChanged(*static_cast<const XIHierarchyEvent *>(packet.data()));
            break;
        case XI_DeviceChanged:
            dialInput.deviceChanged(*static_cast<const XIDeviceChangedEvent *>(packet.data()));
            break;
        case XI_Motion:
        case XI_ButtonPress:
            if (xiPointerSelected)
            {
                return translatePenEvent(*static_cast<const XIDeviceEvent *>(packet.data()));
            }
            break;
        }
        return std::nullopt;
    }

    std::optional<gks::InputEvent> translatePenEvent(const XIDeviceEvent &pointer)
    {
        using gks::InputEventKind;
        if (pointer.event != window || dialInput.bindsSource(pointer.sourceid)
            || (pressureAxis && !gks::x11AcceptPointer(pointer, *pressureAxis)))
        {
            return std::nullopt;
        }
        if (pointer.evtype == XI_ButtonPress && pointer.detail != Button1)
        {
            lastPenPressure.reset();
            if (requestingDial)
            {
                return std::nullopt;
            }
            return gks::InputEvent{InputEventKind::Break, {}};
        }
        pendingTrigger = pointer.evtype == XI_ButtonPress;
        gks::InputEvent event = displayPositionEvent(pointer.event_x, pointer.event_y);
        if (pressureAxis && pointer.sourceid == pressureAxis->device)
        {
            if (const std::optional<Gfloat> pressure = gks::x11PointerPressure(pointer, *pressureAxis))
            {
                lastPenPressure = pressure;
            }
            event.pressure = lastPenPressure;
        }
        return event;
    }

#endif

    void pollEvents()
    {
        XEvent event{};
        while (window != None
            && XCheckWindowEvent(display.get(), window, ExposureMask | StructureNotifyMask, &event))
        {
            handleWindowEvent(event);
        }
    }

    void handleWindowEvent(const XEvent &event)
    {
        switch (event.type)
        {
        case DestroyNotify:
            dialInput.activate(false);
            dialFocused = false;
            window = None;
            break;
        case Expose:
            dirty = true;
            exposurePending = true;
            break;
        case ConfigureNotify:
            requestedWidth = event.xconfigure.width;
            requestedHeight = event.xconfigure.height;
            break;
        }
    }

    void restoreInputTitle()
    {
        if (window != None && savedTitle)
        {
            XStoreName(display.get(), window, savedTitle->c_str());
        }
        savedTitle.reset();
    }

    bool syncInputSubscription()
    {
        const bool dialActive = std::any_of(dialModes.begin(), dialModes.end(),
            [](const std::optional<Gesw> &mode) { return mode.has_value(); });
        const bool active = requestingInput || continuousModes.active() || dialActive;
        const bool echo = requestEcho || continuousModes.echoed()
            || std::find(dialModes.begin(), dialModes.end(), GECHO) != dialModes.end();
        if (window != None)
        {
            if (active && !requestEventMask)
            {
                XWindowAttributes attributes{};
                if (!XGetWindowAttributes(display.get(), window, &attributes))
                {
                    return false;
                }
                requestEventMask = attributes.your_event_mask;
                const long pointerMask = selectPen(true) ? 0 : ButtonPressMask | PointerMotionMask;
                XSelectInput(display.get(), window, *requestEventMask
                    | pointerMask | KeyPressMask | FocusChangeMask);
                if (numberedValuators)
                {
                    Window focused = None;
                    int revert = 0;
                    XGetInputFocus(display.get(), &focused, &revert);
                    dialFocused = focused == window;
                    dialInput.activate(true);
                }
            }
            else if (!active && requestEventMask)
            {
                dialInput.activate(false);
#ifdef GKS_HAVE_XINPUT2
                if (numberedValuators)
                {
                    dialInput.drainRawEvents(xiOpcode);
                }
#endif
                dialFocused = false;
                selectPen(false);
                XSelectInput(display.get(), window, *requestEventMask);
                requestEventMask.reset();
                pendingTrigger = false;
            }
            if (echo && inputCursor == None)
            {
                inputCursor = XCreateFontCursor(display.get(), XC_crosshair);
                XDefineCursor(display.get(), window, inputCursor);
            }
        }
        if ((!echo || window == None) && inputCursor != None)
        {
            if (window != None)
            {
                XUndefineCursor(display.get(), window);
            }
            XFreeCursor(display.get(), inputCursor);
            inputCursor = None;
        }
        if (!echo)
        {
            restoreInputTitle();
        }
        XFlush(display.get());
        return window != None;
    }

    gks::InputEchoes inputEchoes;
    gks::ContinuousInputModes continuousModes;
    bool requestingInput = false;
    bool requestingDial = false;
    bool numberedValuators = false;
    bool dialFocused = false;
    Gint polledDial = 0;
    std::array<std::optional<Gesw>, gks::dialCount - 1> dialModes{};
    std::array<std::optional<gks::InputEcho>, gks::dialCount - 1> dialEchoes;
    bool requestEcho = false;
    std::optional<long> requestEventMask;
    std::optional<std::string> savedTitle;
    Cursor inputCursor = None;
    bool pendingTrigger = false;
    int xiOpcode = 0;
    std::optional<gks::XInputVersion> xiVersion;
#ifdef GKS_HAVE_XINPUT2
    bool xiPointerSelected = false;
    std::optional<int> xiDevice;
    std::optional<gks::X11PressureAxis> pressureAxis;
    std::optional<Gfloat> lastPenPressure;
#endif
    DisplayConnection display;
    int screen;
    unsigned long background;
    unsigned long foreground;
    gks::X11Dials dialInput;
    Window window = None;
    Pixmap backing = None;
    XRenderPictFormat *renderFormat = nullptr;
    XRenderPictFormat *renderMask = nullptr;
    Picture renderTarget = None;
    std::array<Picture, 2> renderSources{};
    std::optional<std::array<int, 4>> renderClip;
    GC graphics = nullptr;
    GC presentation = nullptr;
    std::optional<unsigned long> activeForeground;
    std::optional<std::pair<unsigned, int>> activeLine;
    std::optional<std::string_view> activeDashes;
    std::optional<Font> activeFont;
    std::optional<std::array<int, 4>> activeClip;
    std::optional<int> activeFillStyle;
    std::optional<int> activeArcMode;
    std::optional<int> activeFillRule;
    std::optional<std::pair<int, int>> activeOrigin;
    using PatternSettings = std::tuple<const FillPattern *,
        std::shared_ptr<const gks::IndexedPattern>, int, int, bool>;
    std::optional<PatternSettings> patternSettings;
    Pixmap patternPixmap = None;
    unsigned gcChanges = 0;
    mutable XFontStruct *nativeFont = nullptr;
    mutable bool fontQueried = false;
    int width = gks::x11Width;
    int height = gks::x11Height;
    int requestedWidth = gks::x11Width;
    int requestedHeight = gks::x11Height;
    bool dirty = false;
    bool hasDrawing = false;
    bool exposurePending = false;
    gks::DisplayRedrawNotifier redraw;
    double deviceScale = 1;
};
} // namespace

Gint gks::x11PredefinedPatterns()
{
    return fillPatternCount;
}

void gks::x11PredefinedPattern(Gint index, Gint buffSize, Gptbundl &value)
{
    const FillPattern &pattern = fillPattern(GPATTERN, index);
    const Gint size = static_cast<Gint>(pattern.size);
    value.dimensions = {static_cast<Guint>(size), static_cast<Guint>(size)};
    for (Gint offset = 0; offset < std::min(buffSize, size * size); ++offset)
    {
        const std::uint16_t row = pattern.rows[offset / size];
        const Gint column = offset % size;
        value.colors[offset] = (row & (1u << column)) != 0;
    }
}

gks::FillFacilities gks::x11FillFacilities()
{
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN, GHATCH};
    static std::array<Gint, fillPatternCount> hatchStyles = []
    {
        std::array<Gint, fillPatternCount> styles{};
        for (Gint i = 0; i < fillPatternCount; ++i)
        {
            styles[i] = -1 - i;
        }
        return styles;
    }();
    return {4, interiors, {fillPatternCount, hatchStyles.data()}, 5};
}

Gtxfac gks::x11TextFacilities()
{
    static Gtxfp fonts[]{{1, GP_STROKE}, {2, GP_STROKE}, {3, GP_STROKE},
        {4, GP_STROKE}, {5, GP_STROKE}, {6, GP_STROKE}, {7, GP_STROKE},
        {8, GP_STROKE}, {9, GP_STROKE}, {1, GP_STRING}, {1, GP_CHAR}};
    return {static_cast<Gint>(std::size(fonts)), fonts, 0, 0.01f, 1024.0f, 0, 0.001f, 1024.0f, 6};
}

Gx11handles gks::x11Handles(const Workstation &workstation)
{
    return static_cast<const X11Workstation &>(workstation).handles();
}

void gks::setX11DisplayScale(Workstation &workstation, double scale)
{
    if (X11Workstation *target = dynamic_cast<X11Workstation *>(&workstation))
    {
        target->setDisplayScale(scale);
    }
}

bool gks::setX11Redraw(Workstation &workstation, Gint wsId, const Gdisplayredraw &registration)
{
    X11Workstation *target = dynamic_cast<X11Workstation *>(&workstation);
    return target && target->setRedraw(wsId, registration);
}

void gks::notifyX11Regeneration(const Workstation &workstation)
{
    if (const X11Workstation *target = dynamic_cast<const X11Workstation *>(&workstation))
    {
        target->notifyRegeneration();
    }
}

bool gks::drawX11Native(Workstation &workstation, const Gx11drawing &drawing)
{
    return static_cast<X11Workstation &>(workstation).drawNative(drawing);
}

unsigned gks::x11GcChangesForTest(const Workstation &workstation)
{
    const X11Workstation *target = dynamic_cast<const X11Workstation *>(&workstation);
    return target ? target->changesForTest() : 0;
}

static std::optional<std::vector<int>> x11DialSources(std::string_view &name)
{
    constexpr std::string_view prefix = "dials=";
    if (name.substr(0, prefix.size()) != prefix)
    {
        return std::vector<int>{};
    }
    name.remove_prefix(prefix.size());
    const std::size_t separator = name.find(':');
    if (separator == std::string_view::npos)
    {
        return std::nullopt;
    }

    std::string_view list = name.substr(0, separator);
    name.remove_prefix(separator + 1);
    std::vector<int> sources;
    while (true)
    {
        const std::size_t comma = list.find(',');
        const std::string_view field = list.substr(0, comma);
        const char *end = field.data() + field.size();
        int id = 0;
        const std::from_chars_result parsed = std::from_chars(field.data(), end, id);
        if (parsed.ec != std::errc{} || parsed.ptr != end
            || id == std::numeric_limits<int>::min() || sources.size() >= gks::dialRowCount)
        {
            return std::nullopt;
        }
        sources.push_back(id);
        if (comma == std::string_view::npos)
        {
            break;
        }
        list.remove_prefix(comma + 1);
    }
    if (sources.size() != gks::dialRowCount && (sources.size() != 1 || sources.front() == 0))
    {
        return std::nullopt;
    }
    return sources;
}

static std::unique_ptr<gks::Workstation> openX11Display(const Gconn *connection, bool numbered)
{
    std::string_view name = connection ? connection : "";
    constexpr std::string_view renderPrefix = "xrender:";
    const bool render = name.substr(0, renderPrefix.size()) == renderPrefix;
    if (render)
    {
        name.remove_prefix(renderPrefix.size());
    }
    int pen = -1;
    if (name.substr(0, 8) == "xinput2:")
    {
        pen = 0;
        name.remove_prefix(8);
    }
    else if (name.substr(0, 8) == "xinput2=")
    {
        name.remove_prefix(8);
        const std::size_t separator = name.find(':');
        if (separator == std::string_view::npos)
        {
            return nullptr;
        }
        const char *end = name.data() + separator;
        const std::from_chars_result parsed = std::from_chars(name.data(), end, pen);
        if (parsed.ec != std::errc{} || parsed.ptr != end || pen <= 1)
        {
            return nullptr;
        }
        name.remove_prefix(separator + 1);
    }
    std::optional<std::vector<int>> sources = numbered ? x11DialSources(name) : std::vector<int>{};
    if (!sources)
    {
        return nullptr;
    }
    DisplayConnection display{
        XOpenDisplay(name.empty() ? nullptr : name.data()), XCloseDisplay
    };
    if (!display)
    {
        return nullptr;
    }

    std::unique_ptr<X11Workstation> workstation = std::make_unique<X11Workstation>(std::move(display));
    if (!workstation->open(render, pen, numbered, std::move(*sources)))
    {
        return nullptr;
    }
    return workstation;
}

std::unique_ptr<gks::Workstation> gks::openX11(const Gconn *connection)
{
    return openX11Display(connection, false);
}

std::unique_ptr<gks::Workstation> gks::openX11Dials(const Gconn *connection)
{
    return openX11Display(connection, true);
}

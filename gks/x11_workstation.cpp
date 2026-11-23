#include <gks/polyline.h>
#include <gks/x11_workstation.h>

#include <X11/Xlib.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace
{
using DisplayConnection = std::unique_ptr<Display, decltype(&XCloseDisplay)>;

constexpr int fullArc = 360 * 64;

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
        XFillArc(display, target, gc, left, top, diameter, diameter, 0, fullArc);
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

class X11Workstation : public gks::Workstation
{
public:
    explicit X11Workstation(DisplayConnection connection)
        : display(std::move(connection)), screen(DefaultScreen(display.get())),
          background(BlackPixel(display.get(), screen)), foreground(WhitePixel(display.get(), screen))
    {
    }

    ~X11Workstation() override
    {
        if (graphics)
        {
            XFreeGC(display.get(), graphics);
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

    bool open()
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
        if (!graphics)
        {
            return false;
        }

        XStoreName(connection, window, "GKS");
        XSelectInput(connection, window, ExposureMask | StructureNotifyMask);
        clear(GALWAYS);
        XMapWindow(connection, window);
        XSync(connection, False);
        return true;
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, Gint colorIndex) override
    {
        XSetForeground(display.get(), graphics, colorIndex == 0 ? background : foreground);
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
                XDrawLines(display.get(), backing, graphics, vertices.data(),
                    static_cast<int>(vertices.size()), CoordModeOrigin);
                markDrawn();
            });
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
        const double extent = std::ceil(deviceRadius);
        if (!fitsXCoordinate(x - extent) || !fitsXCoordinate(x + extent)
            || !fitsXCoordinate(y - extent) || !fitsXCoordinate(y + extent))
        {
            return false;
        }

        const MarkerClip bounds = markerClip(transform, clip, scale);
        if (!bounds.intersects(x, y, extent))
        {
            return true;
        }
        if (!fitsXCoordinate(bounds.left) || !fitsXCoordinate(bounds.top))
        {
            return false;
        }

        XRectangle rectangle{static_cast<short>(bounds.left), static_cast<short>(bounds.top),
            static_cast<unsigned short>(bounds.right - bounds.left + 1),
            static_cast<unsigned short>(bounds.bottom - bounds.top + 1)};
        Display *connection = display.get();
        XSetClipRectangles(connection, graphics, 0, 0, &rectangle, 1, Unsorted);
        XSetForeground(connection, graphics, colorIndex == 0 ? background : foreground);
        drawXgksMarker(connection, backing, graphics, type, static_cast<int>(x),
            static_cast<int>(y), deviceRadius);
        XSetClipMask(connection, graphics, None);
        markDrawn();
        return true;
    }

    bool clear(Gclrflag flag) override
    {
        if (flag == GALWAYS || hasDrawing)
        {
            XSetForeground(display.get(), graphics, background);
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

        XFreePixmap(connection, backing);
        backing = replacement;
        width = requestedWidth;
        height = requestedHeight;
        newSize = {width, height};
        return true;
    }

    bool update() override
    {
        pollEvents();
        Display *connection = display.get();
        if (window != None && dirty)
        {
            XCopyArea(connection, backing, window, graphics, 0, 0, width, height, 0, 0);
            dirty = false;
        }
        XSync(connection, False);
        return true;
    }

    bool close() override
    {
        // Consume a server-side destruction notification before teardown.
        return update();
    }

private:
    struct MarkerClip
    {
        double left;
        double right;
        double top;
        double bottom;

        bool intersects(double x, double y, double radius) const
        {
            return left <= right && top <= bottom
                && x + radius >= left && x - radius <= right
                && y + radius >= top && y - radius <= bottom;
        }
    };

    MarkerClip markerClip(const Gtran &transform, const Glimit *clip, Gfloat scale) const
    {
        const Glimit &windowClip = transform.w;
        const Glimit bounds = clip ? Glimit{
            std::max(windowClip.xmin, clip->xmin), std::min(windowClip.xmax, clip->xmax),
            std::max(windowClip.ymin, clip->ymin), std::min(windowClip.ymax, clip->ymax)}
            : windowClip;
        const Gpoint lower = gks::mapWorkstationPoint({bounds.xmin, bounds.ymin}, transform, scale);
        const Gpoint upper = gks::mapWorkstationPoint({bounds.xmax, bounds.ymax}, transform, scale);
        return {
            std::max(0.0, std::ceil(static_cast<double>(lower.x))),
            std::min<double>(width - 1, std::floor(upper.x)),
            std::max(0.0, height - 1 - std::floor(static_cast<double>(upper.y))),
            std::min<double>(height - 1, height - 1 - std::ceil(lower.y))
        };
    }

    void markDrawn()
    {
        dirty = true;
        hasDrawing = true;
    }

    static bool fitsXCoordinate(double coordinate)
    {
        return coordinate >= std::numeric_limits<short>::min()
            && coordinate <= std::numeric_limits<short>::max();
    }

    void pollEvents()
    {
        XEvent event{};
        while (window != None
            && XCheckWindowEvent(display.get(), window, ExposureMask | StructureNotifyMask, &event))
        {
            switch (event.type)
            {
            case DestroyNotify:
                window = None;
                break;
            case Expose:
                dirty = true;
                break;
            case ConfigureNotify:
                requestedWidth = event.xconfigure.width;
                requestedHeight = event.xconfigure.height;
                break;
            }
        }
    }

    DisplayConnection display;
    int screen;
    unsigned long background;
    unsigned long foreground;
    Window window = None;
    Pixmap backing = None;
    GC graphics = nullptr;
    int width = gks::x11Width;
    int height = gks::x11Height;
    int requestedWidth = gks::x11Width;
    int requestedHeight = gks::x11Height;
    bool dirty = false;
    bool hasDrawing = false;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openX11(const Gconn *connection)
{
    DisplayConnection display{
        XOpenDisplay(connection && *connection ? connection : nullptr), XCloseDisplay
    };
    if (!display)
    {
        return nullptr;
    }

    std::unique_ptr<X11Workstation> workstation = std::make_unique<X11Workstation>(std::move(display));
    if (!workstation->open())
    {
        return nullptr;
    }
    return workstation;
}

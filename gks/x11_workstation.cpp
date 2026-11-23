#include <gks/polyline.h>
#include <gks/x11_workstation.h>

#include <X11/Xlib.h>

#include <cmath>
#include <utility>

namespace
{
using DisplayConnection = std::unique_ptr<Display, decltype(&XCloseDisplay)>;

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
                dirty = true;
                hasDrawing = true;
            });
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

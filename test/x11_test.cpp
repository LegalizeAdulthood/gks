#include <TestGKSOpen.h>
#include <error.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <chrono>
#include <cstring>
#include <memory>
#include <thread>

namespace
{
// The window manager can remove a window while the observer queries it.
class ObserveWindowErrors
{
public:
    ObserveWindowErrors()
        : previous(XSetErrorHandler(
            []([[maybe_unused]] Display *connection, XErrorEvent *event)
            {
                if (event->error_code != BadWindow)
                {
                    ADD_FAILURE() << "Unexpected X11 error " << +event->error_code;
                }
                return 0;
            }))
    {
    }

    ~ObserveWindowErrors()
    {
        XSetErrorHandler(previous);
    }

private:
    XErrorHandler previous;
};

Window findGksWindow(Display *display, Window parent)
{
    Window root = None;
    Window owner = None;
    Window *children = nullptr;
    unsigned int count = 0;
    if (!XQueryTree(display, parent, &root, &owner, &children, &count))
    {
        return None;
    }

    const std::unique_ptr<Window, decltype(&XFree)> ownedChildren(children, XFree);
    for (unsigned int i = 0; i < count; ++i)
    {
        char *name = nullptr;
        XFetchName(display, children[i], &name);
        const std::unique_ptr<char, decltype(&XFree)> ownedName(name, XFree);
        if (name && std::strcmp(name, "GKS") == 0)
        {
            return children[i];
        }

        const Window nested = findGksWindow(display, children[i]);
        if (nested != None)
        {
            return nested;
        }
    }
    return None;
}

class TestX11 : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    static constexpr int lineX = 100;
    int lineY = 0;
    Window window = None;
    std::unique_ptr<Display, decltype(&XCloseDisplay)> observer{nullptr, XCloseDisplay};

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        observer.reset(XOpenDisplay(nullptr));
        if (!observer)
        {
            GTEST_SKIP() << "No X11 display";
        }

        ASSERT_EQ(GERROR_NONE, gopenws(wsId, nullptr, GWSTYPE_X11));
        const ObserveWindowErrors observeErrors;
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            Display *display = observer.get();
            window = findGksWindow(display, DefaultRootWindow(display));
            XWindowAttributes attributes{};
            if (window != None && XGetWindowAttributes(display, window, &attributes)
                && attributes.map_state == IsViewable)
            {
                lineY = attributes.height - 1;
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        FAIL() << "GKS window did not become viewable";
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }

        TestGKSOpen::TearDown();
    }

    Gint plotLine()
    {
        Gpoint points[]{{0.0f, 0.0f}, {1.0f, 0.0f}};
        return gpolyline(numOf(points), points);
    }

    unsigned long pixelAt(int x, int y)
    {
        XImage *image = XGetImage(observer.get(), window, x, y, 1, 1, AllPlanes, ZPixmap);
        if (!image)
        {
            ADD_FAILURE() << "Cannot read the X11 window pixel";
            return 0;
        }
        const unsigned long pixel = XGetPixel(image, 0, 0);
        XDestroyImage(image);
        return pixel;
    }

    unsigned long foreground() const
    {
        Display *display = observer.get();
        return WhitePixel(display, DefaultScreen(display));
    }

    unsigned long background() const
    {
        Display *display = observer.get();
        return BlackPixel(display, DefaultScreen(display));
    }
};

TEST_F(TestX11, updatePresentsLinePixels)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(foreground(), pixelAt(lineX, lineY));
    EXPECT_EQ(background(), pixelAt(lineX, lineY - 1));
}

TEST_F(TestX11, updateRepaintsExposedPixels)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    XClearArea(observer.get(), window, lineX, lineY, 1, 1, True);
    ASSERT_EQ(background(), pixelAt(lineX, lineY));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(foreground(), pixelAt(lineX, lineY));
}

TEST_F(TestX11, updateReplaysLineAfterWindowResize)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Display *display = observer.get();
    XResizeWindow(display, window, 400, 240);
    XWindowAttributes attributes{};
    for (int attempt = 0; attempt < 100; ++attempt)
    {
        ASSERT_TRUE(XGetWindowAttributes(display, window, &attributes));
        if (attributes.width == 400 && attributes.height == 240)
        {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ASSERT_EQ(240, attributes.height);

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(foreground(), pixelAt(lineX, attributes.height - 1));
}

TEST_F(TestX11, closeDestroysTheWindow)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    Display *display = observer.get();
    const ObserveWindowErrors observeErrors;
    XWindowAttributes attributes{};
    const Status exists = XGetWindowAttributes(display, window, &attributes);
    EXPECT_EQ(0, exists);
}
} // namespace

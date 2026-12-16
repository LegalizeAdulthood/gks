#include <TestGKSOpen.h>
#include <error.h>
#include <gks/gdp.h>
#include <gks/request_input.h>
#include <gks/x11_workstation.h>
#ifdef GKS_HAVE_XINPUT2
#include <gks/x11_pen_input.h>
#endif

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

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

Gint inquireX11Handles(Gint wsId, Gx11handles &handles)
{
    Gescin input{};
    input.workstation = {wsId, nullptr, 0};
    Gescout output{};
    output.extension = &handles;
    return gescape(GESC_X11_INQUIRE_HANDLES, &input, sizeof(handles), &output, nullptr);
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
        Gx11handles handles{};
        ASSERT_EQ(GERROR_NONE, inquireX11Handles(wsId, handles));
        ASSERT_NE(None, handles.window);
        window = handles.window;

        const ObserveWindowErrors observeErrors;
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            XWindowAttributes attributes{};
            if (XGetWindowAttributes(observer.get(), window, &attributes)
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

    void sendButton(int x, int y)
    {
        Display *connection = observer.get();
        XEvent event{};
        event.xbutton.type = ButtonPress;
        event.xbutton.display = connection;
        event.xbutton.window = window;
        event.xbutton.button = Button1;
        event.xbutton.x = x;
        event.xbutton.y = y;
        ASSERT_NE(0, XSendEvent(connection, window, False, NoEventMask, &event));
        XSync(connection, False);
    }

    void sendKey(KeySym symbol)
    {
        Display *connection = observer.get();
        XEvent event{};
        event.xkey.type = KeyPress;
        event.xkey.display = connection;
        event.xkey.window = window;
        event.xkey.keycode = XKeysymToKeycode(connection, symbol);
        ASSERT_NE(0, event.xkey.keycode);
        ASSERT_NE(0, XSendEvent(connection, window, False, NoEventMask, &event));
        XSync(connection, False);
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

    bool waitForPixel(int x, int y, unsigned long color)
    {
        for (int attempt = 0; attempt < 50; ++attempt)
        {
            if (pixelAt(x, y) == color)
            {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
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

#ifdef GKS_HAVE_XINPUT2
class TestX11Pen : public testing::Test
{
protected:
    static constexpr Atom pressureLabel = 123;

    TestX11Pen()
    {
        for (int index = 0; index < 2; ++index)
        {
            const int id = 12 + index;
            axes[index].type = XIValuatorClass;
            axes[index].sourceid = id;
            axes[index].number = 4;
            axes[index].label = pressureLabel;
            axes[index].min = 100;
            axes[index].max = 600;
            axes[index].mode = XIModeAbsolute;
            descriptions[index] = reinterpret_cast<XIAnyClassInfo *>(&axes[index]);
            devices[index].deviceid = id;
            devices[index].enabled = True;
            devices[index].use = XISlavePointer;
            devices[index].num_classes = 1;
            devices[index].classes = &descriptions[index];
        }
    }

    XIValuatorClassInfo axes[2]{};
    XIAnyClassInfo *descriptions[2]{};
    XIDeviceInfo devices[2]{};
};

TEST_F(TestX11Pen, choosesTheRequestedPressureCapableDevice)
{
    const std::optional<gks::X11PressureAxis> axis =
        gks::x11PressureAxis(devices, 2, pressureLabel, 13);

    ASSERT_TRUE(axis);
    EXPECT_EQ(13, axis->device);
}

TEST_F(TestX11Pen, fallsBackWhenAutomaticSelectionIsAmbiguous)
{
    const std::optional<gks::X11PressureAxis> axis =
        gks::x11PressureAxis(devices, 2, pressureLabel, 0);

    EXPECT_FALSE(axis);
}

TEST_F(TestX11Pen, readsThePressureFromThePackedValuatorOrder)
{
    const gks::X11PressureAxis axis{12, 4, 100, 600};
    unsigned char mask{0b00010101};
    double values[]{80, 2000, 350};
    XIDeviceEvent event{};
    event.sourceid = 12;
    event.valuators = {1, &mask, values};

    const std::optional<Gfloat> pressure = gks::x11PointerPressure(event, axis);

    ASSERT_TRUE(pressure);
    EXPECT_FLOAT_EQ(0.5f, *pressure);
}

TEST_F(TestX11Pen, ignoresTheEmulatedCopyFromTheSelectedPen)
{
    XIDeviceEvent event{};
    event.sourceid = 12;
    event.flags = XIPointerEmulated;

    const bool accepted = gks::x11AcceptPointer(event, {12, 4, 100, 600});

    EXPECT_FALSE(accepted);
}

#endif

TEST(TestX11PenFallback, fallsBackToCoreInputForAnUnavailableDevice)
{
    if (!std::getenv("DISPLAY"))
    {
        GTEST_SKIP() << "No X11 display";
    }
    const std::unique_ptr<gks::Workstation> ws = gks::openX11("xinput2=99999:");
    ASSERT_TRUE(ws);
    gks::RequestInput *const input = ws->requestInput();
    ASSERT_TRUE(input->begin({GNOECHO, {0, 200, 0, 200}}));
    const Gx11handles handles = gks::x11Handles(*ws);
    XEvent event{};
    event.xmotion.type = MotionNotify;
    event.xmotion.display = handles.display;
    event.xmotion.window = handles.window;
    event.xmotion.x = 30;
    event.xmotion.y = 40;
    ASSERT_NE(0, XSendEvent(handles.display, handles.window, False, PointerMotionMask, &event));
    XSync(handles.display, False);

    const gks::InputEvent result = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, result.kind);
    EXPECT_FLOAT_EQ(30.0f, result.position.x);
    input->end();
}

class TestX11Render : public testing::TestWithParam<bool>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
        if (!display)
        {
            GTEST_SKIP() << "No X11 display";
        }
        int opcode = 0, event = 0, error = 0;
        if (!XQueryExtension(display.get(), "RENDER", &opcode, &event, &error))
        {
            GTEST_SKIP() << "No XRender extension";
        }
        workstation = gks::openX11(GetParam() ? "xrender:" : nullptr);
        ASSERT_TRUE(workstation);
    }

    std::vector<Gint> colors(Gipoint origin, Gipoint size)
    {
        std::vector<Gint> result(static_cast<std::size_t>(size.x) * size.y);
        const Gpixelread request{origin, size, GPIXEL_RGB};
        EXPECT_TRUE(workstation->readDevicePixels(request, result.data()));
        return result;
    }

    bool hasIntermediateColors(const std::vector<Gint> &pixels) const
    {
        return std::any_of(pixels.begin(), pixels.end(),
            [](Gint pixel) { return pixel != 0 && pixel != 0xffffff; });
    }

    const Gtran identity{{0, 100, 0, 100}, {0, 100, 0, 100}};
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_P(TestX11Render, smoothsAnEligibleDiagonalLineOnlyWhenSelected)
{
    workstation->polyline({{10, 10}, {75, 65}}, identity, GLN_SOLID, 1, 3, nullptr);

    const std::vector<Gint> samples = colors({0, 90}, {90, 90});

    EXPECT_EQ(GetParam(), hasIntermediateColors(samples));
}

TEST_P(TestX11Render, smoothsTheEdgesOfASolidTriangleOnlyWhenSelected)
{
    const gks::FillArea triangle{{{12, 12}, {73, 16}, {31, 69}}, {}, GSOLID, 1, 1};
    workstation->fillArea(triangle, identity);

    const std::vector<Gint> samples = colors({0, 90}, {90, 90});

    EXPECT_EQ(GetParam(), hasIntermediateColors(samples));
}

TEST_P(TestX11Render, keepsDashedGeometryOnTheCoreRenderer)
{
    workstation->polyline({{10, 10}, {75, 65}}, identity, GLN_DASHED, 1, 3, nullptr);

    const std::vector<Gint> samples = colors({0, 90}, {90, 90});

    EXPECT_FALSE(hasIntermediateColors(samples));
}

TEST_P(TestX11Render, leavesThePixelsOutsideTheClipUntouched)
{
    const Glimit clip{0, 40, 0, 100};
    workstation->polyline({{10, 40}, {76, 48}}, identity, GLN_SOLID, 1, 3, &clip);

    const std::vector<Gint> samples = colors({41, 50}, {35, 15});

    EXPECT_TRUE(std::all_of(samples.begin(), samples.end(), [](Gint pixel) { return pixel == 0; }));
}

INSTANTIATE_TEST_SUITE_P(Renderer, TestX11Render, testing::Values(false, true));

TEST_F(TestX11, inquiresBorrowedHandlesForTheOpenWorkstation)
{
    Gx11handles handles{};

    const Gint status = inquireX11Handles(wsId, handles);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(window, handles.window);
    ASSERT_NE(nullptr, handles.display);
    XWindowAttributes attributes{};
    EXPECT_NE(0, XGetWindowAttributes(handles.display, handles.window, &attributes));
}

TEST_F(TestGKSOpen, rejectsMissingX11EscapeInput)
{
    Gx11handles handles{};
    Gescout output{};
    output.extension = &handles;

    const Gint status =
        gescape(GESC_X11_INQUIRE_HANDLES, nullptr, sizeof(handles), &output, nullptr);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

TEST_F(TestGKSOpen, rejectsX11HandleInquiryForAClosedWorkstation)
{
    Gx11handles handles{};

    const Gint status = inquireX11Handles(17, handles);

    EXPECT_EQ(GERROR_WS_NOT_OPEN, status);
}

TEST_F(TestGKSOpen, rejectsX11HandleInquiryForAnotherWorkstationType)
{
    constexpr Gint wsId = 17;
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, nullptr, GWSTYPE_WISS));
    Gx11handles handles{};

    const Gint status = inquireX11Handles(wsId, handles);

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);

    EXPECT_EQ(GERROR_NONE, gclosews(wsId));
}

namespace
{
struct NativeDot
{
    int x;
    int y;
    unsigned long color;
};

Gint drawDot(Gint wsId, NativeDot &dot)
{
    const Gx11drawing drawing{[](Display *display, Drawable target, GC graphics, void *context)
        {
            const NativeDot &value = *static_cast<const NativeDot *>(context);
            XSetForeground(display, graphics, value.color);
            XDrawPoint(display, target, graphics, value.x, value.y);
        }, &dot};
    Gescin input{};
    input.workstation = {wsId, &drawing, sizeof(drawing)};
    return gescape(GESC_X11_DRAW, &input, 0, nullptr, nullptr);
}
}

TEST_F(TestX11, presentsDrawingMadeInTheNativeCallback)
{
    NativeDot dot{24, 32, foreground()};

    const Gint status = drawDot(wsId, dot);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(waitForPixel(dot.x, dot.y, dot.color));
}

TEST_F(TestX11, keepsGksDrawingAttributesAfterNativeDrawing)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    NativeDot dot{lineX, lineY, background()};
    ASSERT_EQ(GERROR_NONE, drawDot(wsId, dot));
    ASSERT_TRUE(waitForPixel(dot.x, dot.y, dot.color));

    const Gint status = plotLine();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(waitForPixel(lineX, lineY, foreground()));
}

TEST_F(TestX11, discardsNativeDrawingWhenGksRegenerates)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    NativeDot dot{24, 32, foreground()};
    ASSERT_EQ(GERROR_NONE, drawDot(wsId, dot));
    ASSERT_TRUE(waitForPixel(dot.x, dot.y, dot.color));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Glimit viewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(waitForPixel(dot.x, dot.y, background()));
}

namespace
{
Gint registerX11Redraw(Gint wsId, const Gdisplayredraw &registration)
{
    Gescin input{};
    input.workstation = {wsId, &registration, sizeof(registration)};
    return gescape(GESC_X11_NOTIFY_REDRAW, &input, 0, nullptr, nullptr);
}

struct RedrawProbe
{
    Gint workstation = -1;
    std::vector<Gredrawreason> reasons;
    NativeDot *dot = nullptr;
    Gint drawStatus = GERROR_NONE;
};

void observeRedraw(Gint workstation, Gredrawreason reason, void *context)
{
    RedrawProbe &probe = *static_cast<RedrawProbe *>(context);
    probe.workstation = workstation;
    probe.reasons.push_back(reason);
    if (probe.dot)
    {
        probe.drawStatus = drawDot(workstation, *probe.dot);
    }
}
}

class TestX11Redraw : public TestX11
{
protected:
    void exposeWindow()
    {
        XClearArea(observer.get(), window, 0, 0, 0, 0, True);
        XSync(observer.get(), False);
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    }
};

TEST_F(TestX11Redraw, reportsAnExposureAfterRepaintingTheWindow)
{
    RedrawProbe probe;
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    ASSERT_EQ(GERROR_NONE, registerX11Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_NO_FATAL_FAILURE(exposeWindow());

    EXPECT_EQ(wsId, probe.workstation);
    EXPECT_EQ((std::vector<Gredrawreason>{GREDRAW_EXPOSURE}), probe.reasons);
}

TEST_F(TestX11Redraw, unregistersTheRedrawHandler)
{
    RedrawProbe probe;
    ASSERT_EQ(GERROR_NONE, registerX11Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_EQ(GERROR_NONE, registerX11Redraw(wsId, {nullptr, nullptr}));
    ASSERT_NO_FATAL_FAILURE(exposeWindow());

    EXPECT_TRUE(probe.reasons.empty());
}

TEST_F(TestX11Redraw, presentsNativeDrawingFromAnExposureHandler)
{
    NativeDot dot{24, 32, foreground()};
    RedrawProbe probe;
    probe.dot = &dot;
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    ASSERT_EQ(GERROR_NONE, registerX11Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_NO_FATAL_FAILURE(exposeWindow());

    EXPECT_EQ(GERROR_NONE, probe.drawStatus);
    EXPECT_TRUE(waitForPixel(dot.x, dot.y, dot.color));
}

TEST_F(TestX11Redraw, doesNotNotifyRecursivelyWhenTheHandlerDraws)
{
    NativeDot dot{24, 32, foreground()};
    RedrawProbe probe;
    probe.dot = &dot;
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    ASSERT_EQ(GERROR_NONE, registerX11Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_NO_FATAL_FAILURE(exposeWindow());

    EXPECT_EQ((std::vector<Gredrawreason>{GREDRAW_EXPOSURE}), probe.reasons);
}

TEST_F(TestX11Redraw, reportsRetainedRegeneration)
{
    RedrawProbe probe;
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Glimit viewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, registerX11Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((std::vector<Gredrawreason>{GREDRAW_REGENERATION}), probe.reasons);
}

class TestX11LogicalExtent : public TestX11
{
protected:
    void setExtent(Gfloat width, Gfloat height)
    {
        const Gdisplayextent extent{width, height};
        Gescin input{};
        input.workstation = {wsId, &extent, sizeof(extent)};
        ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_SET_LOGICAL_EXTENT, &input, 0, nullptr, nullptr));
    }

    void sendMotion(int x, int y)
    {
        XEvent motion{};
        motion.xmotion.type = MotionNotify;
        motion.xmotion.display = observer.get();
        motion.xmotion.window = window;
        motion.xmotion.x = x;
        motion.xmotion.y = y;
        ASSERT_NE(0, XSendEvent(observer.get(), window, False, NoEventMask, &motion));
        XSync(observer.get(), False);
    }
};

TEST_F(TestX11LogicalExtent, projectsALogicalViewportIntoTheNativeDrawable)
{
    ASSERT_NO_FATAL_FAILURE(setExtent(100, 100));
    Glimit viewport{0, 50, 0, 50};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    ASSERT_EQ(GERROR_NONE, plotLine());

    EXPECT_TRUE(waitForPixel(200, lineY, foreground()));
    EXPECT_EQ(background(), pixelAt(300, lineY));
}

TEST_F(TestX11LogicalExtent, mapsNativeLocatorEventsThroughTheLogicalViewport)
{
    ASSERT_NO_FATAL_FAILURE(setExtent(100, 100));
    Glimit viewport{0, 50, 0, 50};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const Gloc initial{0, {0, 0}};
    const Gdefloc setup{1, {0, 100, 0, 100}, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    ASSERT_NO_FATAL_FAILURE(sendMotion(120, lineY - 120));
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_NEAR(0.5f, result.position.x, 0.01f);
    EXPECT_NEAR(0.5f, result.position.y, 0.01f);
}

TEST_F(TestX11LogicalExtent, clipsLocatorEchoInTheProjectedLogicalArea)
{
    ASSERT_NO_FATAL_FAILURE(setExtent(100, 100));
    const Gloc initial{0, {0, 0}};
    const Gdefloc setup{3, {15, 35, 15, 35}, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    ASSERT_NO_FATAL_FAILURE(sendMotion(120, lineY - 120));
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_TRUE(waitForPixel(120, lineY - 120, foreground()));
}

TEST_F(TestX11LogicalExtent, keepsPixelArrayDimensionsInNativePixels)
{
    ASSERT_NO_FATAL_FAILURE(setExtent(100, 100));
    const Grect rectangle{{0, 1}, {1, 0}};
    Gipoint size{};

    ASSERT_EQ(GERROR_NONE, ginqpixelarraydim(wsId, &rectangle, &size));

    EXPECT_EQ(lineY + 1, size.x);
    EXPECT_EQ(lineY + 1, size.y);
}

TEST_F(TestX11LogicalExtent, retainsTheLogicalExtentWhenTheBackingPixmapResizes)
{
    ASSERT_NO_FATAL_FAILURE(setExtent(100, 100));
    XResizeWindow(observer.get(), window, 400, 240);
    XSync(observer.get(), False);
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(100, transform.current.v.xmax);
    EXPECT_FLOAT_EQ(100, transform.current.v.ymax);
}

TEST_F(TestX11LogicalExtent, restoresTheNativeExtent)
{
    ASSERT_NO_FATAL_FAILURE(setExtent(100, 100));
    Gwsti transform{};

    ASSERT_NO_FATAL_FAILURE(setExtent(0, 0));
    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(static_cast<Gfloat>(lineY), transform.current.v.ymax);
}

TEST_F(TestX11, omitsUnretainedNonsegmentOutputFromRegeneration)
{
    const Gdisplayretention retention = GDISPLAY_DISCARD_NONSEGMENT;
    Gescin input{};
    input.workstation = {wsId, &retention, sizeof(retention)};
    ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_SET_NONSEGMENT_RETENTION, &input, 0, nullptr, nullptr));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_TRUE(waitForPixel(lineX, lineY, foreground()));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Glimit viewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_TRUE(waitForPixel(lineX, lineY, background()));
}

TEST_F(TestX11, reusesTheGcForAnEquivalentNativeCurve)
{
    std::unique_ptr<gks::Workstation> target = gks::openX11(nullptr);
    ASSERT_TRUE(target);
    const Gpoint points[]{{0.75f, 0.5f}, {0.5f, 0.25f}, {0.25f, 0.5f}};
    const std::optional<gks::GdpPath> curve = gks::circularGdp(GGDP_ARC, points);
    ASSERT_TRUE(curve);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const Glimit clip{0.25f, 0.75f, 0.1f, 0.9f};
    const gks::GdpStroke stroke{GLN_DASHED, 1, 3};
    ASSERT_TRUE(target->drawGdp(*curve, transform, stroke, &clip));
    ASSERT_TRUE(target->update());
    const unsigned first = gks::x11GcChangesForTest(*target);

    ASSERT_TRUE(target->drawGdp(*curve, transform, stroke, &clip));
    ASSERT_TRUE(target->update());

    EXPECT_EQ(first, gks::x11GcChangesForTest(*target));
}

TEST_F(TestX11, drawsTheClockwiseSweepOnTheLowerHalf)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const Gpoint start{0.75f, 0.5f};
    const Gpoint bottom{0.5f, 0.25f};
    const Gpoint end{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, garc(&start, &bottom, &end));

    int lowerPixels = 0;
    int upperPixels = 0;
    for (Gint row = 24; row <= 26; ++row)
    {
        const Gpoint lower{0.5f, static_cast<Gfloat>(row) / 100};
        const Gpoint upper{0.5f, 1 - lower.y};
        Gint color = -1;
        ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &lower, &color));
        lowerPixels += color;
        ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &upper, &color));
        upperPixels += color;
    }
    EXPECT_GT(lowerPixels, 0);
    EXPECT_EQ(0, upperPixels);
}

TEST_F(TestX11, selectsDifferentGcArcModesForChordsAndSectors)
{
    std::unique_ptr<gks::Workstation> target = gks::openX11(nullptr);
    ASSERT_TRUE(target);
    const Gpoint points[]{{0.75f, 0.5f}, {0.5f, 0.75f}, {0.25f, 0.5f}};
    std::optional<gks::GdpPath> curve = gks::circularGdp(GGDP_CHORD, points);
    ASSERT_TRUE(curve);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::FillArea area{{}, {}, GSOLID, 1, 1};
    ASSERT_TRUE(target->fillGdp(*curve, transform, area));
    const unsigned before = gks::x11GcChangesForTest(*target);
    curve->identifier = GGDP_SECTOR;

    ASSERT_TRUE(target->fillGdp(*curve, transform, area));

    EXPECT_EQ(before + 1, gks::x11GcChangesForTest(*target));
}

TEST_F(TestX11, leavesRotatedUnequalEllipsesForTheSharedRenderer)
{
    std::unique_ptr<gks::Workstation> target = gks::openX11(nullptr);
    ASSERT_TRUE(target);
    const Gpoint axisTips[]{{0.5f, 0.5f}, {0.7f, 0.6f}, {0.45f, 0.6f}};
    const std::optional<gks::GdpPath> curve = gks::ellipseGdp(axisTips);
    ASSERT_TRUE(curve);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::FillArea area{{}, {}, GSOLID, 1, 1};

    const bool native = target->fillGdp(*curve, transform, area);

    EXPECT_FALSE(native);
}

TEST_F(TestX11, reusesGcAttributesAcrossPresentedDashedLines)
{
    std::unique_ptr<gks::Workstation> target = gks::openX11(nullptr);
    ASSERT_NE(nullptr, target);
    const std::vector<Gpoint> line{{0, 0}, {1, 1}};
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    target->polyline(line, transform, GLN_DASHED, 1, 3, nullptr);
    ASSERT_TRUE(target->update());
    const unsigned first = gks::x11GcChangesForTest(*target);
    ASSERT_GT(first, 0u);

    target->polyline(line, transform, GLN_DASHED, 1, 3, nullptr);
    ASSERT_TRUE(target->update());

    EXPECT_EQ(first, gks::x11GcChangesForTest(*target));
}

TEST_F(TestX11, removesTheNativeLocatorEchoAfterLeavingSampleMode)
{
    const int x = 100;
    const int y = 100;
    const Gfloat deviceY = static_cast<Gfloat>(lineY - y);
    const Gloc initial{0, {0.5f, 0.5f}};
    const Gdefloc setup{3, {90, 110, deviceY - 10, deviceY + 10}, initial.position};
    const unsigned long before = pixelAt(x, y);
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    XEvent motion{};
    motion.xmotion.type = MotionNotify;
    motion.xmotion.display = observer.get();
    motion.xmotion.window = window;
    motion.xmotion.x = x;
    motion.xmotion.y = y;
    ASSERT_NE(0, XSendEvent(observer.get(), window, False, NoEventMask, &motion));
    XSync(observer.get(), False);
    Gloc result{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));
    ASSERT_TRUE(waitForPixel(x, y, foreground()));

    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GECHO));

    EXPECT_TRUE(waitForPixel(x, y, before));
}

TEST_F(TestX11, samplesLocatorFromNativeMotion)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    XEvent event{};
    event.xmotion.type = MotionNotify;
    event.xmotion.display = observer.get();
    event.xmotion.window = window;
    event.xmotion.x = 100;
    event.xmotion.y = 100;
    ASSERT_NE(0, XSendEvent(observer.get(), window, False, NoEventMask, &event));
    XSync(observer.get(), False);
    Gloc result{};

    const Gint status = gsampleloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(0.5f, result.position.x);
}

TEST_F(TestX11, groupsNativeEventsForAllSixLogicalClasses)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_NO_FATAL_FAILURE(sendButton(100, 100));
    std::vector<Giclass> classes;

    for (int i = 0; i < 6; ++i)
    {
        Gevent event{};
        ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
        classes.push_back(event.inputClass);
    }

    std::sort(classes.begin(), classes.end());
    const std::vector<Giclass> expected{GLOCATOR, GISTROKE, GVALUATOR, GCHOICE, GPICK, GISTRING};
    EXPECT_EQ(expected, classes);
}

TEST_F(TestX11, requestsLocatorFromANativeButtonEvent)
{
    ASSERT_NO_FATAL_FAILURE(sendButton(100, 100));
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, result.status);
}

TEST_F(TestX11, requestsStrokeFromANativeButtonEvent)
{
    ASSERT_NO_FATAL_FAILURE(sendButton(100, 100));
    Gpoint points[2]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, points, numOf(points), &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1u, result.count);
}

TEST_F(TestX11, requestsValuatorFromANativeButtonEvent)
{
    ASSERT_NO_FATAL_FAILURE(sendButton(100, 100));
    Gqval result{};

    const Gint status = greqval(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, result.status);
    EXPECT_GT(result.value, 0);
}

TEST_F(TestX11, requestsChoiceFromNativeKeyEvents)
{
    ASSERT_NO_FATAL_FAILURE(sendKey(XK_3));
    ASSERT_NO_FATAL_FAILURE(sendKey(XK_Return));
    Gchoice result{};

    const Gint status = greqchoice(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(3, result.choice);
}

TEST_F(TestX11, requestsStringFromNativeKeyEvents)
{
    ASSERT_NO_FATAL_FAILURE(sendKey(XK_a));
    ASSERT_NO_FATAL_FAILURE(sendKey(XK_Return));
    Gchar text[3]{};
    Gistat result = GNONE;

    const Gint status = greqstring(wsId, 1, text, sizeof(text), &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result);
    EXPECT_STREQ("a", text);
}

TEST_F(TestX11, requestsPickFromANativeButtonEvent)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
    ASSERT_NO_FATAL_FAILURE(sendButton(50, lineY));
    Gqpick result{};

    const Gint status = greqpick(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(1, result.pick.segment);
}

TEST_F(TestX11, inquiresBackingPixelsBeforePresenting)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    const Gpoint point{0.125f, 0.0f};
    Gint color = -1;

    const Gint result = ginqpixel(wsId, &point, &color);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1, color);
}

TEST_F(TestX11, readsNativeRgbPixelsInTopToBottomOrder)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    const Gpixelread request{{1, 1}, {1, 2}, GPIXEL_RGB};
    Gescin input{};
    input.workstation = {wsId, &request, sizeof(request)};
    std::vector<Gint> pixels(2, -1);
    Gescout output{};
    output.extension = pixels.data();

    const Gint status = gescape(GESC_DISPLAY_READ_PIXELS, &input, 2 * sizeof(Gint), &output, nullptr);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{0, 0xffffff}), pixels);
}

TEST_F(TestX11, inquiresAnArrayAcrossTheBackingPixmapEdge)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    const Gpoint upperLeft{-1.0f / lineY, 1.0f / lineY};
    const Gipoint dimensions{3, 2};
    Gint colors[6]{};
    Gpxarray array{GABSENT, colors};

    const Gint result = ginqpixelarray(wsId, &upperLeft, &dimensions, 6, &array);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GPRESENT, array.covalid);
    EXPECT_EQ((std::vector<Gint>{-1, 0, 0, -1, 1, 1}),
        (std::vector<Gint>{std::begin(colors), std::end(colors)}));
}

TEST_F(TestX11, inquiresTheRegeneratedBackingPixmap)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint point{0.75f, 0};
    Gint color = -1;

    const Gint result = ginqpixel(wsId, &point, &color);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1, color);
}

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

class TestX11Line : public TestX11
{
protected:
    void SetUp() override
    {
        TestX11::SetUp();
        if (HasFatalFailure() || IsSkipped())
        {
            return;
        }
        Glimit viewport{4, 36, 0, 32};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    Gint drawLineAt(Gfloat y)
    {
        Gpoint points[]{{0, y}, {1, y}};
        return gpolyline(numOf(points), points);
    }

    std::string pixelPattern(int x, int y, int length)
    {
        std::string result;
        for (int offset = 0; offset < length; ++offset)
        {
            const unsigned long pixel = pixelAt(x + offset, y);
            result.push_back(pixel == foreground() ? '#'
                : pixel == background() ? '.' : '?');
        }
        return result;
    }
};

struct X11LineStyle
{
    const char *name;
    Gint type;
    const char *pattern;
};

void PrintTo(const X11LineStyle &style, std::ostream *output)
{
    *output << style.name;
}

class TestX11LineStyle : public TestX11Line, public testing::WithParamInterface<X11LineStyle>
{
};

TEST_P(TestX11LineStyle, drawsXgksDashPattern)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GetParam().type));
    ASSERT_EQ(GERROR_NONE, drawLineAt(0.5f));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GetParam().pattern, pixelPattern(4, lineY - 16, 8));
}

INSTANTIATE_TEST_SUITE_P(Standard, TestX11LineStyle, testing::Values(
    X11LineStyle{"Solid", GLN_SOLID, "########"},
    X11LineStyle{"Dashed", GLN_DASHED, "####...."},
    X11LineStyle{"Dotted", GLN_DOTTED, "#.#.#.#."},
    X11LineStyle{"DashDot", GLN_DASHDOT, "#..###.."}),
    [](const testing::TestParamInfo<X11LineStyle> &info) { return info.param.name; });

TEST_P(TestX11LineStyle, drawsTheRequestedWidth)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GetParam().type));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(5));
    ASSERT_EQ(GERROR_NONE, drawLineAt(0.5f));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GetParam().pattern, pixelPattern(4, lineY - 17, 8));
    EXPECT_EQ("........", pixelPattern(4, lineY - 19, 8));
}

TEST_F(TestX11Line, clipsWideInkToTheNormalizationViewport)
{
    Glimit viewport{0, 1, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(7));
    ASSERT_EQ(GERROR_NONE, drawLineAt(0.25f));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(foreground(), pixelAt(16, lineY - 9));
    EXPECT_EQ(background(), pixelAt(16, lineY - 7));
}

TEST_F(TestX11Line, clipsWideInkToTheWorkstationViewport)
{
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(7));
    ASSERT_EQ(GERROR_NONE, drawLineAt(1));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(foreground(), pixelAt(16, lineY - 31));
    EXPECT_EQ(background(), pixelAt(16, lineY - 33));
}

TEST_F(TestX11Line, replaysTheRetainedWidth)
{
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(7));
    ASSERT_EQ(GERROR_NONE, drawLineAt(0.5f));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(1));
    Glimit viewport{16, 48, 0, 32};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(background(), pixelAt(8, lineY - 18));
    EXPECT_EQ(foreground(), pixelAt(24, lineY - 18));
}

TEST_F(TestX11Line, reportsRealizableWidthLimits)
{
    Gint count = 0;
    Glnfac facilities{};

    const Gint status = ginqlinefacil(GWSTYPE_X11, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1024, facilities.widths);
    EXPECT_FLOAT_EQ(1, facilities.nom_width);
    EXPECT_FLOAT_EQ(1, facilities.min_width);
    EXPECT_FLOAT_EQ(1024, facilities.max_width);
}

TEST_F(TestX11Line, restoresSolidForSubsequentPolyline)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, drawLineAt(0.5f));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));

    ASSERT_EQ(GERROR_NONE, drawLineAt(0.75f));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ("########", pixelPattern(4, lineY - 24, 8));
}

TEST_F(TestX11Line, keepsNativeMarkerStrokesSolidAfterDashedLine)
{
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(5));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, drawLineAt(0.5f));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    Gpoint center{0.5f, 0.75f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ("######", pixelPattern(17, lineY - 24, 6));
    EXPECT_EQ(background(), pixelAt(17, lineY - 23));
}

TEST_F(TestX11Line, replaysRetainedDashStyleAfterRemapping)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, drawLineAt(0.5f));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));
    Glimit viewport{16, 48, 0, 32};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("....", pixelPattern(4, lineY - 16, 4));
    EXPECT_EQ("####....", pixelPattern(16, lineY - 16, 8));
}

TEST_F(TestX11Line, reportsFourStandardLineTypes)
{
    Gint types[4]{};
    Gint count = 0;
    Glnfac facilities{};
    facilities.types = {numOf(types), types};

    const Gint status = ginqlinefacil(GWSTYPE_X11, numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(4, count);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

class TestX11Marker : public TestX11
{
protected:
    static constexpr int markerX = 50;
    int markerY = 0;

    void SetUp() override
    {
        TestX11::SetUp();
        if (HasFatalFailure() || IsSkipped())
        {
            return;
        }
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        markerY = lineY - 50;
    }

    Gint plotMarker(Gfloat x = 0.5f, Gfloat y = 0.5f)
    {
        Gpoint center{x, y};
        return gpolymarker(1, &center);
    }
};

class TestX11NativeShape : public TestX11Marker, public testing::WithParamInterface<Gint>
{
protected:
    void expectNativeRaster()
    {
        Display *display = observer.get();
        constexpr int extent = 17;
        constexpr int center = 8;
        const Pixmap expected = XCreatePixmap(display, window, extent, extent,
            DefaultDepth(display, DefaultScreen(display)));
        GC gc = XCreateGC(display, expected, 0, nullptr);
        XSetForeground(display, gc, background());
        XFillRectangle(display, expected, gc, 0, 0, extent, extent);
        XSetForeground(display, gc, foreground());
        XSegment plus[]{{2, 8, 14, 8}, {8, 14, 8, 2}};
        XSegment star[]{{2, 8, 14, 8}, {11, 13, 5, 3}, {11, 3, 5, 13}};
        XSegment cross[]{{11, 13, 5, 3}, {11, 3, 5, 13}};
        switch (GetParam())
        {
        case GMK_DOT:
            XDrawPoint(display, expected, gc, center, center);
            break;
        case GMK_PLUS:
            XDrawSegments(display, expected, gc, plus, numOf(plus));
            break;
        case GMK_STAR:
            XDrawSegments(display, expected, gc, star, numOf(star));
            break;
        case GMK_CIRCLE:
            XDrawArc(display, expected, gc, 2, 2, 12, 12, 0, 360 * 64);
            break;
        case GMK_DIAGONAL_CROSS:
            XDrawSegments(display, expected, gc, cross, numOf(cross));
            break;
        }

        XImage *reference = XGetImage(display, expected, 0, 0, extent, extent,
            AllPlanes, ZPixmap);
        XImage *actual = XGetImage(display, window, markerX - center, markerY - center,
            extent, extent, AllPlanes, ZPixmap);
        XFreeGC(display, gc);
        XFreePixmap(display, expected);
        if (reference && actual)
        {
            for (int y = 0; y < extent; ++y)
            {
                for (int x = 0; x < extent; ++x)
                {
                    EXPECT_EQ(XGetPixel(reference, x, y), XGetPixel(actual, x, y))
                        << "marker pixel (" << x << ", " << y << ")";
                }
            }
        }
        else
        {
            ADD_FAILURE() << "Cannot read marker images";
        }
        if (reference)
        {
            XDestroyImage(reference);
        }
        if (actual)
        {
            XDestroyImage(actual);
        }
    }
};

TEST_P(TestX11NativeShape, matchesTheXgksNativeRasterAtDoubleScale)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GetParam()));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));

    ASSERT_EQ(GERROR_NONE, plotMarker());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    expectNativeRaster();
}

INSTANTIATE_TEST_SUITE_P(StandardMarkers, TestX11NativeShape,
    testing::Values(GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS));

TEST_F(TestX11Marker, drawsWithTheBackgroundColorIndex)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, plotMarker());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(foreground(), pixelAt(markerX, markerY));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(0));

    ASSERT_EQ(GERROR_NONE, plotMarker());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(background(), pixelAt(markerX, markerY));
}

TEST_F(TestX11Marker, clipsANativeCircleAtTheWorkstationViewport)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));

    ASSERT_EQ(GERROR_NONE, plotMarker(0.99f));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(foreground(), pixelAt(93, markerY));
    EXPECT_EQ(background(), pixelAt(105, markerY));
}

TEST_F(TestX11Marker, clipsANativeCircleAtTheNormalizationViewport)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));

    ASSERT_EQ(GERROR_NONE, plotMarker(0.98f));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(foreground(), pixelAt(43, markerY));
    EXPECT_EQ(background(), pixelAt(55, markerY));
}

TEST_F(TestX11Marker, replaysANativeDotAtTheRemappedPosition)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, plotMarker());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Glimit viewport{0.0f, 120.0f, 0.0f, 120.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(foreground(), pixelAt(60, lineY - 60));
    EXPECT_EQ(background(), pixelAt(markerX, markerY));
}

TEST_F(TestX11Marker, keepsTheDotAtItsMinimumSize)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(12));

    ASSERT_EQ(GERROR_NONE, plotMarker());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(foreground(), pixelAt(markerX, markerY));
    EXPECT_EQ(background(), pixelAt(markerX - 1, markerY));
    EXPECT_EQ(background(), pixelAt(markerX + 1, markerY));
}

TEST_F(TestX11Marker, replaysTheOriginalPlusSize)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));
    ASSERT_EQ(GERROR_NONE, plotMarker());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(1));
    Glimit viewport{10, 110, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(foreground(), pixelAt(55, markerY));
    EXPECT_EQ(background(), pixelAt(53, markerY));
}

TEST_F(TestX11Marker, reportsRealizableMarkerSizes)
{
    Gmkfac facilities{};
    Gint count = 0;

    const Gint status = ginqmarkerfacil(GWSTYPE_X11, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(6, facilities.nom_size);
    EXPECT_FLOAT_EQ(2, facilities.min_size);
    EXPECT_FLOAT_EQ(384, facilities.max_size);
}

TEST_F(TestX11Marker, fallsBackWhenNativeDiagonalsCollapse)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DIAGONAL_CROSS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(0.25f));

    ASSERT_EQ(GERROR_NONE, plotMarker());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(foreground(), pixelAt(markerX + 1, markerY + 1));
}

class TestX11TextPath : public TestX11, public testing::WithParamInterface<Gtxpath>
{
};

TEST_P(TestX11TextPath, concatenatesAlongTheSelectedPath)
{
    Gpoint anchor{0.5f, 0.5f};
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    ASSERT_EQ(GERROR_NONE, gsettextpath(GetParam()));

    const Gint status = ginqtextextent(wsId, &anchor, "A", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    // Xgks font 1 A extends to (80,105) in a (110,160) nominal cell.
    constexpr Gfloat width = 0.1f * 80 / 110;
    constexpr Gfloat height = 0.1f * 105 / 160;
    switch (GetParam())
    {
    case GTP_LEFT:
        EXPECT_FLOAT_EQ(anchor.x - width, extent.concat.x);
        EXPECT_FLOAT_EQ(anchor.y, extent.concat.y);
        break;
    case GTP_UP:
        EXPECT_FLOAT_EQ(anchor.x, extent.concat.x);
        EXPECT_FLOAT_EQ(anchor.y + height, extent.concat.y);
        break;
    case GTP_DOWN:
        EXPECT_FLOAT_EQ(anchor.x, extent.concat.x);
        // NORMAL is TOP for downward text. The font top is 125 units.
        EXPECT_FLOAT_EQ(anchor.y - 0.1f * 125 / 160, extent.concat.y);
        break;
    default:
        EXPECT_FLOAT_EQ(anchor.x + width, extent.concat.x);
        EXPECT_FLOAT_EQ(anchor.y, extent.concat.y);
        break;
    }
}

INSTANTIATE_TEST_SUITE_P(Paths, TestX11TextPath,
    testing::Values(GTP_RIGHT, GTP_LEFT, GTP_UP, GTP_DOWN));

TEST_F(TestX11, textExtentUsesCharacterUpAndTheNormalizationTransform)
{
    Gpoint anchor{3.0f, 4.0f};
    Gpoint up{2.0f, 0.0f};
    Gextent extent{};
    Glimit world{0.0f, 10.0f, 0.0f, 20.0f};
    Glimit ndc{0.125f, 0.875f, 0.0f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &world));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &ndc));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(2.0f));

    const Gint status = ginqtextextent(wsId, &anchor, "A", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NEAR(anchor.x, extent.concat.x, 1e-5f);
    EXPECT_NEAR(anchor.y - 2.0f * 80 / 110, extent.concat.y, 1e-5f);
    EXPECT_NEAR(anchor.x + 2.0f * 105 / 160, extent.corner_3.x, 1e-5f);
}

TEST_F(TestX11, textExtentCentersExpandedGlyphsWithSpacing)
{
    Gpoint anchor{0.5f, 0.5f};
    Gtxalign align{GAH_CENTER, GAV_CAP};
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.5f));
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.25f));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&align));

    const Gint status = ginqtextextent(wsId, &anchor, "AA", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    constexpr Gfloat halfWidth = 0.1f * 1.5f * (80.0f / 110 + 0.25f);
    EXPECT_FLOAT_EQ(anchor.x - halfWidth, extent.corner_1.x);
    EXPECT_FLOAT_EQ(anchor.x + halfWidth, extent.corner_3.x);
    EXPECT_FLOAT_EQ(anchor.y, extent.corner_3.y);
}

TEST_F(TestX11, textExtentUsesTheSelectedBundledFont)
{
    Gpoint anchor{0.5f, 0.5f};
    Gextent individual{};
    Gextent bundled{};
    Gasfs aspects{};
    Gtxfp font{2, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "i", &individual));
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.tx_fp = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    ASSERT_EQ(GERROR_NONE, gsettextind(2));

    const Gint status = ginqtextextent(wsId, &anchor, "i", &bundled);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(individual.concat.x, bundled.concat.x);
    EXPECT_FLOAT_EQ(individual.corner_3.y, bundled.corner_3.y);
}

TEST_F(TestGKSOpen, reportsTheNineXgksStrokeFonts)
{
    Gtxfp fonts[9]{};
    Gint count{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;

    const Gint status = ginqtextfacil(GWSTYPE_X11, numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(11, count);
    ASSERT_EQ(9, facilities.fps);
    for (Gint i = 0; i < facilities.fps; ++i)
    {
        EXPECT_EQ(i + 1, fonts[i].font);
        EXPECT_EQ(GP_STROKE, fonts[i].prec);
    }
}

class TestX11Text : public TestX11
{
protected:
    Gpoint anchor{0.25f, 0.25f};

    void SetUp() override
    {
        TestX11::SetUp();
        if (HasFatalFailure() || IsSkipped())
        {
            return;
        }
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));
    }
};

TEST_F(TestX11Text, drawsStringPrecisionUsingTheXlibFont)
{
    Display *display = observer.get();
    XFontStruct *font = XLoadQueryFont(display, "fixed");
    ASSERT_NE(nullptr, font);
    const Pixmap reference = XCreatePixmap(display, window, 32, 32,
        DefaultDepth(display, DefaultScreen(display)));
    GC gc = XCreateGC(display, reference, 0, nullptr);
    XSetForeground(display, gc, background());
    XFillRectangle(display, reference, gc, 0, 0, 32, 32);
    XSetForeground(display, gc, foreground());
    XSetFont(display, gc, font->fid);
    XDrawString(display, reference, gc, 2, 18, "Ag", 2);
    const Gfloat height = font->ascent / 100.0f;
    XImage *expected = XGetImage(display, reference, 0, 0, 32, 32, AllPlanes, ZPixmap);
    XFreeGC(display, gc);
    XFreePixmap(display, reference);
    XFreeFont(display, font);
    ASSERT_EQ(GERROR_NONE, gsetcharheight(height));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "Ag"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_NE(nullptr, expected);
    XImage *actual = XGetImage(display, window, 23, lineY - 43, 32, 32, AllPlanes, ZPixmap);
    if (actual)
    {
        for (int y = 0; y < 32; ++y)
        {
            for (int x = 0; x < 32; ++x)
            {
                EXPECT_EQ(XGetPixel(expected, x, y), XGetPixel(actual, x, y))
                    << "pixel (" << x << ", " << y << ")";
            }
        }
        XDestroyImage(actual);
    }
    else
    {
        ADD_FAILURE() << "Cannot read the rendered text";
    }
    XDestroyImage(expected);
}

TEST_F(TestX11Text, reportsTheRealizedXlibAdvance)
{
    Display *display = observer.get();
    XFontStruct *font = XLoadQueryFont(display, "fixed");
    ASSERT_NE(nullptr, font);
    const Gfloat height = font->ascent / 100.0f;
    const Gfloat advance = XTextWidth(font, "Ag", 2) / 100.0f;
    XFreeFont(display, font);
    ASSERT_EQ(GERROR_NONE, gsetcharheight(height));
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "Ag", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(anchor.x + advance, extent.concat.x);
}

class TestX11NativeText : public TestX11Text
{
protected:
    void SetUp() override
    {
        TestX11Text::SetUp();
        if (HasFatalFailure() || IsSkipped())
        {
            return;
        }
        XFontStruct *font = XLoadQueryFont(observer.get(), "fixed");
        ASSERT_NE(nullptr, font);
        const Gfloat height = font->ascent / 100.0f;
        XFreeFont(observer.get(), font);
        ASSERT_EQ(GERROR_NONE, gsetcharheight(height));
    }

    void draw()
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, "HH"));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    std::optional<Gipoint> findInk(int x, int y)
    {
        for (int row = y; row < y + 14; ++row)
        {
            for (int col = x; col < x + 14; ++col)
            {
                if (pixelAt(col, row) == foreground())
                {
                    return Gipoint{col, row};
                }
            }
        }
        return std::nullopt;
    }
};

TEST_F(TestX11NativeText, centersTheMeasuredString)
{
    XFontStruct *font = XLoadQueryFont(observer.get(), "fixed");
    ASSERT_NE(nullptr, font);
    const Gfloat advance = XTextWidth(font, "HH", 2) / 100.0f;
    XFreeFont(observer.get(), font);
    Gtxalign align{GAH_CENTER, GAV_BASE};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&align));
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "HH", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NEAR(anchor.x - advance / 2, extent.corner_1.x, 0.0051f);
    EXPECT_NEAR(anchor.x + advance / 2, extent.corner_3.x, 0.0051f);
    EXPECT_NEAR(anchor.x, extent.concat.x, 0.0051f);
}

TEST_F(TestX11NativeText, usesTheRequestedColorIndex)
{
    ASSERT_NO_FATAL_FAILURE(draw());
    const std::optional<Gipoint> ink = findInk(25, lineY - 14 - 25);
    ASSERT_TRUE(ink.has_value());
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(0));

    ASSERT_NO_FATAL_FAILURE(draw());

    EXPECT_EQ(background(), pixelAt(ink->x, ink->y));
}

TEST_F(TestX11NativeText, replaysNativeGlyphsAfterViewportTranslation)
{
    ASSERT_NO_FATAL_FAILURE(draw());
    const std::optional<Gipoint> ink = findInk(25, lineY - 14 - 25);
    ASSERT_TRUE(ink.has_value());
    Glimit viewport{20, 120, 20, 120};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(background(), pixelAt(ink->x, ink->y));
    EXPECT_EQ(foreground(), pixelAt(ink->x + 20, ink->y - 20));
}

TEST_F(TestX11NativeText, keepsNativeMetricsWhenClipped)
{
    anchor.x = 0.97f;
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "HH", &extent));
    ASSERT_NO_FATAL_FAILURE(draw());

    EXPECT_GT(extent.concat.x, 1.0f);
    EXPECT_TRUE(findInk(97, lineY - 14 - 25).has_value());
    EXPECT_FALSE(findInk(101, lineY - 14 - 25).has_value());
}

TEST_F(TestX11NativeText, usesStrokeMetricsForUnsupportedSpacing)
{
    Gextent selected{};
    Gextent strokes{};
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.25f));

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "Ag", &selected));
    Gtxfp stroke{1, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&stroke));
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "Ag", &strokes));

    EXPECT_FLOAT_EQ(strokes.concat.x, selected.concat.x);
    EXPECT_FLOAT_EQ(strokes.corner_3.y, selected.corner_3.y);
}

TEST_F(TestGKSOpen, reportsNativeStringPrecision)
{
    Gtxfp fonts[11]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    const Gint status = ginqtextfacil(GWSTYPE_X11, numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(11, count);
    ASSERT_EQ(count, facilities.fps);
    EXPECT_EQ(1, fonts[9].font);
    EXPECT_EQ(GP_STRING, fonts[9].prec);
}

TEST_F(TestGKSOpen, reportsX11CharacterPrecision)
{
    Gtxfp fonts[20]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    const Gint status = ginqtextfacil(GWSTYPE_X11, numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(std::any_of(fonts, fonts + facilities.fps,
        [](const Gtxfp &font) { return font.font == 1 && font.prec == GP_CHAR; }));
}

TEST_F(TestX11Text, placesCharacterPrecisionGlyphsWithinTheExpandedExtent)
{
    Gtxfp precision{1, GP_CHAR};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&precision));
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.5f));
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.2f));
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "A", &extent));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const int left = static_cast<int>(std::lround(extent.corner_1.x * 100));
    const int right = static_cast<int>(std::lround(extent.corner_3.x * 100));
    const int top = static_cast<int>(std::lround(extent.corner_3.y * 100));
    int capPixels = 0;
    for (int x = left; x <= right; ++x)
    {
        capPixels += pixelAt(x, lineY - top) == foreground() ? 1 : 0;
    }
    EXPECT_GT(capPixels, 0);
    EXPECT_EQ(background(), pixelAt(left - 1, lineY - top));
}

TEST_F(TestX11Text, drawsTheReferenceGlyphAtTheInquiredExtent)
{
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "A", &extent));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const int left = static_cast<int>(std::lround(extent.corner_1.x * 100));
    const int right = static_cast<int>(std::lround(extent.corner_3.x * 100));
    const int top = static_cast<int>(std::lround(extent.corner_3.y * 100));
    EXPECT_EQ(foreground(), pixelAt(left, lineY - 25));
    EXPECT_EQ(foreground(), pixelAt(right, lineY - 25));
    EXPECT_EQ(foreground(), pixelAt((left + right) / 2, lineY - top));
    EXPECT_EQ(background(), pixelAt(left - 1, lineY - 25));
}

TEST_F(TestX11Text, clipsGlyphStrokesAtTheNormalizationViewport)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    anchor.x = 0.96f;

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(foreground(), pixelAt(48, lineY - 25));
    EXPECT_EQ(background(), pixelAt(55, lineY - 25));
}

TEST_F(TestX11Text, replaysTheRetainedLayoutAfterRemapping)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.4f));
    Glimit viewport{0.0f, 120.0f, 0.0f, 120.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(foreground(), pixelAt(30, lineY - 30));
    EXPECT_EQ(foreground(), pixelAt(47, lineY - 30));
    EXPECT_EQ(background(), pixelAt(65, lineY - 30));
    EXPECT_EQ(background(), pixelAt(25, lineY - 25));
}

class TestX11Fill : public TestX11
{
protected:
    void SetUp() override
    {
        TestX11::SetUp();
        if (HasFatalFailure() || IsSkipped())
        {
            return;
        }
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void draw(Gflinter style, Gint index = 1)
    {
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f},
            {0.75f, 0.75f}, {0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(style));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(index));
        ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

class TestX11CellArray : public TestX11Fill
{
protected:
    Grect rectangle{{0.25f, 0.75f}, {0.85f, 0.25f}};
    Gidim dimensions{3, 2};
    Gint colors[6]{1, 0, 0, 0, 1, 1};

    void submit()
    {
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    unsigned long gridPixel(int x, int y)
    {
        return pixelAt(x, lineY - y);
    }
};

TEST_F(TestX11CellArray, drawsAsymmetricRowsAndOverwritesWithBackground)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ(foreground(), gridPixel(35, 65));
    EXPECT_EQ(background(), gridPixel(55, 65));
    EXPECT_EQ(background(), gridPixel(75, 65));
    EXPECT_EQ(background(), gridPixel(35, 35));
    EXPECT_EQ(foreground(), gridPixel(55, 35));
    EXPECT_EQ(foreground(), gridPixel(75, 35));
}

TEST_F(TestX11CellArray, followsBothReversedAxes)
{
    std::swap(rectangle.ul, rectangle.lr);

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ(foreground(), gridPixel(75, 35));
    EXPECT_EQ(background(), gridPixel(55, 35));
    EXPECT_EQ(background(), gridPixel(75, 65));
    EXPECT_EQ(foreground(), gridPixel(35, 65));
}

TEST_F(TestX11CellArray, clipsCellsWithoutRedistributingTheGrid)
{
    Glimit clip{0.35f, 0.65f, 0.4f, 0.7f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ(background(), gridPixel(34, 65));
    EXPECT_EQ(foreground(), gridPixel(35, 65));
    EXPECT_EQ(foreground(), gridPixel(44, 65));
    EXPECT_EQ(background(), gridPixel(46, 65));
    EXPECT_EQ(background(), gridPixel(40, 71));
    EXPECT_EQ(foreground(), gridPixel(60, 40));
    EXPECT_EQ(background(), gridPixel(60, 39));
    EXPECT_EQ(background(), gridPixel(66, 45));
}

TEST_F(TestX11CellArray, samplesPixelsAtFractionalCellEdges)
{
    rectangle = {{0.2525f, 0.75f}, {0.4525f, 0.25f}};
    dimensions = {2, 1};
    colors[1] = 1;
    colors[0] = 0;

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ(background(), gridPixel(35, 50));
    EXPECT_EQ(foreground(), gridPixel(36, 50));
    EXPECT_EQ(foreground(), gridPixel(45, 50));
    EXPECT_EQ(background(), gridPixel(46, 50));
}

TEST_F(TestX11CellArray, clipsWideCellsBeforeEncodingXCoordinates)
{
    rectangle = {{-1000, 0.75f}, {1000, 0.25f}};
    dimensions = {1, 1};

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ(foreground(), gridPixel(1, 50));
    EXPECT_EQ(foreground(), gridPixel(99, 50));
    EXPECT_EQ(background(), gridPixel(101, 50));
}

TEST_F(TestX11CellArray, replaysAtTheRemappedViewport)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    colors[0] = 0;
    Glimit viewport{20, 120, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(background(), gridPixel(35, 65));
    EXPECT_EQ(foreground(), gridPixel(55, 65));
    EXPECT_EQ(background(), gridPixel(75, 65));
}

TEST_F(TestX11Fill, realizesTheBundledInterior)
{
    Gasfs flags{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&flags));
    flags.fl_inter = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&flags));
    ASSERT_EQ(GERROR_NONE, gsetfillind(2));

    ASSERT_NO_FATAL_FAILURE(draw(GHOLLOW));

    EXPECT_EQ(foreground(), pixelAt(50, lineY - 50));
}

TEST_F(TestX11Fill, drawsSolidInterior)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    EXPECT_EQ(foreground(), pixelAt(50, lineY - 50));
    EXPECT_EQ(background(), pixelAt(24, lineY - 50));
}

TEST_F(TestX11Fill, closesTheHollowOutline)
{
    ASSERT_NO_FATAL_FAILURE(draw(GHOLLOW));

    EXPECT_EQ(foreground(), pixelAt(25, lineY - 50));
    EXPECT_EQ(background(), pixelAt(50, lineY - 50));
}

TEST_F(TestX11Fill, tilesTheIndexedPattern)
{
    Gpoint origin{0, static_cast<Gfloat>(lineY % 4) / 100};
    Gpoint size{0.04f, 0.04f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));

    const int row = ((lineY - 50) / 4) * 4 + 1;
    EXPECT_EQ(foreground(), pixelAt(48, row));
    EXPECT_EQ(background(), pixelAt(50, row));
}

TEST_F(TestX11Fill, alignsAndScalesThePatternTile)
{
    Gpoint origin{0.33f, 0.61f};
    Gpoint size{0.16f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));

    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));

    EXPECT_EQ(foreground(), pixelAt(36, lineY - 61));
    EXPECT_EQ(background(), pixelAt(37, lineY - 61));
    EXPECT_EQ(foreground(), pixelAt(52, lineY - 61));
}

TEST_F(TestX11Fill, clipsTheAlignedTile)
{
    Glimit clip{0.35f, 0.65f, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    Gpoint origin{0.33f, 0.61f};
    Gpoint size{0.16f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));

    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));

    EXPECT_EQ(background(), pixelAt(34, lineY - 61));
    EXPECT_EQ(foreground(), pixelAt(35, lineY - 61));
    EXPECT_EQ(background(), pixelAt(37, lineY - 61));
}

TEST_F(TestX11Fill, replaysTheRetainedPatternPhase)
{
    Gpoint origin{0.33f, 0.61f};
    Gpoint size{0.16f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));
    origin = {0, 0};
    size = {0.04f, 0.04f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    Glimit viewport{20, 120, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(foreground(), pixelAt(56, lineY - 61));
    EXPECT_EQ(background(), pixelAt(57, lineY - 61));
}

TEST_F(TestX11Fill, stippleLeavesZeroCellsTransparent)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(0));

    ASSERT_NO_FATAL_FAILURE(draw(GHATCH, -1));

    const int row = ((lineY - 50) / 4) * 4 + 1;
    EXPECT_EQ(background(), pixelAt(48, row));
    EXPECT_EQ(foreground(), pixelAt(50, row));
}

TEST_F(TestX11Fill, clipsTheSolidInterior)
{
    Glimit clip{0.25f, 0.5f, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    EXPECT_EQ(foreground(), pixelAt(49, lineY - 50));
    EXPECT_EQ(background(), pixelAt(51, lineY - 50));
}

TEST_F(TestX11Fill, clipsAHollowOutlineWithoutAddingAnEdge)
{
    Glimit clip{0.25f, 0.5f, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_NO_FATAL_FAILURE(draw(GHOLLOW));

    EXPECT_EQ(foreground(), pixelAt(49, lineY - 25));
    EXPECT_EQ(background(), pixelAt(51, lineY - 25));
    EXPECT_EQ(background(), pixelAt(50, lineY - 50));
}

TEST_F(TestX11Fill, replaysTheRetainedInteriorAndColor)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(0));
    Glimit viewport{20, 120, 0, 100};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(background(), pixelAt(30, lineY - 50));
    EXPECT_EQ(foreground(), pixelAt(80, lineY - 50));
}

TEST_F(TestX11Fill, fillsVisibleSpansWhenVerticesExceedXCoordinates)
{
    Gpoint points[]{{-0.1f, 0.25f}, {1000.0f, 0.25f},
        {1000.0f, 0.75f}, {-0.1f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(foreground(), pixelAt(50, lineY - 50));
    EXPECT_EQ(background(), pixelAt(101, lineY - 50));
}

TEST_F(TestGKSOpen, reportsXgksFillFacilitiesWithABoundedHatchList)
{
    Gflinter styles[4]{};
    Gint hatches[]{0, 0, 99};
    Gflfac facilities{0, styles, hatches, 0};
    Gint count = 0;

    const Gint status = ginqfillfacil(GWSTYPE_X11, 2, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gflinter>{GHOLLOW, GSOLID, GPATTERN, GHATCH}),
        std::vector<Gflinter>(styles, styles + facilities.n_interiors));
    EXPECT_EQ(20, count);
    EXPECT_EQ(5, facilities.predefined);
    EXPECT_EQ(-1, hatches[0]);
    EXPECT_EQ(-2, hatches[1]);
    EXPECT_EQ(99, hatches[2]);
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

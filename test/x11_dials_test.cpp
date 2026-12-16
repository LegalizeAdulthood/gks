#include <TestGKSOpen.h>

#include <gks/request_input.h>
#include <gks/x11_workstation.h>

#include <X11/Xlib.h>
#include <X11/keysym.h>

namespace
{
class TestX11Dials : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    void open(const Gconn *connection)
    {
        const std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
        if (!display)
        {
            GTEST_SKIP() << "No X11 display";
        }
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection, GWSTYPE_X11_DIALS));
        opened = true;
    }

    Gx11handles handles() const
    {
        Gescin input{};
        input.workstation.wsId = wsId;
        Gx11handles handles{};
        Gescout output{};
        output.extension = &handles;
        EXPECT_EQ(GERROR_NONE, gescape(GESC_X11_INQUIRE_HANDLES, &input, sizeof(handles), &output, nullptr));
        return handles;
    }

    static void queueKey(const Gx11handles &native, KeySym symbol)
    {
        XEvent event{};
        event.xkey.type = KeyPress;
        event.xkey.window = native.window;
        event.xkey.display = native.display;
        event.xkey.keycode = XKeysymToKeycode(native.display, symbol);
        XPutBackEvent(native.display, &event);
    }

    bool opened = false;
};

TEST_F(TestX11Dials, reportsNineValuatorsOnTheOptInType)
{
    Gnumdev devices{};

    const Gint status = ginqnumavailinput(GWSTYPE_X11_DIALS, &devices);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(9, devices.valuator);
}

TEST_F(TestX11Dials, keepsOneValuatorOnOrdinaryX11)
{
    Gnumdev devices{};

    const Gint status = ginqnumavailinput(GWSTYPE_X11, &devices);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1, devices.valuator);
}

TEST_F(TestX11Dials, supportsTheNativeWindowInquiry)
{
    ASSERT_NO_FATAL_FAILURE(open(nullptr));
    if (!opened)
    {
        return;
    }
    Gescin input{};
    input.workstation.wsId = wsId;
    Gx11handles handles{};
    Gescout output{};
    output.extension = &handles;
    Gint size = 0;

    const Gint status = gescape(GESC_X11_INQUIRE_HANDLES, &input, sizeof(handles), &output, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(None, handles.window);
}

TEST_F(TestX11Dials, keepsTheNinthValuatorWhenTheNativeDeviceIsUnavailable)
{
    ASSERT_NO_FATAL_FAILURE(open("dials=99999:"));
    if (!opened)
    {
        return;
    }
    const Gdefval setup{1, {0, 20, 0, 20}, 0.75f, 0, 1};
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 9, &setup));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GSAMPLE, GNOECHO));
    Gfloat measure = 0;

    const Gint status = gsampleval(wsId, 9, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.75f, measure);
}

TEST_F(TestX11Dials, acceptsKeyboardRequestInputForTheNinthDial)
{
    ASSERT_NO_FATAL_FAILURE(open("dials=0,0,0:"));
    if (!opened)
    {
        return;
    }
    const Gdefval setup{1, {0, 20, 0, 20}, 0, 0, 10};
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 9, &setup));
    const Gx11handles native = handles();
    ASSERT_TRUE(native.display);
    queueKey(native, XK_Return);
    queueKey(native, XK_5);
    Gqval measure{};

    const Gint status = greqval(wsId, 9, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, measure.status);
    EXPECT_FLOAT_EQ(5, measure.value);
}

TEST_F(TestX11Dials, cancelsADialRequestOnFocusLoss)
{
    ASSERT_NO_FATAL_FAILURE(open(nullptr));
    if (!opened)
    {
        return;
    }
    const Gx11handles native = handles();
    ASSERT_TRUE(native.display);
    XEvent focus{};
    focus.xfocus.type = FocusOut;
    focus.xfocus.display = native.display;
    focus.xfocus.window = native.window;
    focus.xfocus.mode = NotifyNormal;
    queueKey(native, XK_Escape);
    XPutBackEvent(native.display, &focus);
    Gqval measure{};

    const Gint status = greqval(wsId, 9, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNONE, measure.status);
    XEvent queued{};
    ASSERT_TRUE(XCheckTypedWindowEvent(native.display, native.window, KeyPress, &queued));
}

TEST_F(TestX11Dials, preservesTheSecondConnectionWhenTheFirstCloses)
{
    ASSERT_NO_FATAL_FAILURE(open("dials=0,0,0:"));
    if (!opened)
    {
        return;
    }
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GSAMPLE, GNOECHO));
    const std::unique_ptr<gks::Workstation> second = gks::openX11Dials("dials=0,0,0:");
    ASSERT_TRUE(second);
    gks::RequestInput *const input = second->requestInput();
    ASSERT_TRUE(input->begin({GNOECHO, {0, 20, 0, 20}}));

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;
    queueKey(gks::x11Handles(*second), XK_Return);
    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Trigger, event.kind);

    input->end();
}

TEST_F(TestX11Dials, rejectsInvalidDialPrefixSyntax)
{
    const std::unique_ptr<gks::Workstation> workstation = gks::openX11Dials("dials=12,,17:");

    EXPECT_FALSE(workstation);
}
}

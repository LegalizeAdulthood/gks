#include <TestGKSOpen.h>
#include <error.h>
#include <gks/gdp.h>
#include <gks/win32_workstation.h>

#include <gks/win32_input.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <utility>
#include <string>
#include <vector>

namespace
{
class TestWin32 : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    static constexpr int lineX = 100;
    HWND window = nullptr;
    int lineY = 0;
    DWORD initialGdiCount = 0;

    void SetUp() override
    {
        TestGKSOpen::SetUp();

        initialGdiCount = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, nullptr, GWSTYPE_WIN32));
        window = FindWindowW(L"GKS.Workstation", L"GKS");
        ASSERT_NE(nullptr, window);
        RECT client{};
        ASSERT_TRUE(GetClientRect(window, &client));
        lineY = client.bottom - 1;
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

    COLORREF pixelAt(int x, int y)
    {
        HDC device = GetDC(window);
        if (!device)
        {
            ADD_FAILURE() << "Cannot read the window device context";
            return CLR_INVALID;
        }
        const COLORREF pixel = GetPixel(device, x, y);
        ReleaseDC(window, device);
        return pixel;
    }
};

class TestWin32Pen : public TestWin32
{
protected:
    void start(GFunction function)
    {
        input = std::make_unique<gks::Win32Input>(window, [](UINT32 pointer)
        {
            return pointer == penId ? std::exchange(history, {}) : std::vector<POINTER_PEN_INFO>{};
        });
        ASSERT_TRUE(input->begin({GNOECHO, {0, 200, 0, 200}, {}, function}));
    }

    void TearDown() override
    {
        if (input)
        {
            input->end();
        }
        history.clear();
        TestWin32::TearDown();
    }

    POINTER_PEN_INFO frame(LONG x, UINT32 flags, UINT32 pressure = 512)
    {
        POINTER_PEN_INFO value{};
        value.pointerInfo.pointerType = PT_PEN;
        value.pointerInfo.pointerId = penId;
        value.pointerInfo.pointerFlags = flags;
        POINT point{x, 40};
        EXPECT_TRUE(ClientToScreen(window, &point));
        value.pointerInfo.ptPixelLocation = point;
        value.penMask = PEN_MASK_PRESSURE;
        value.pressure = pressure;
        return value;
    }

    static constexpr UINT32 penId = 3;
    static thread_local std::vector<POINTER_PEN_INFO> history;
    std::unique_ptr<gks::Win32Input> input;
};

thread_local std::vector<POINTER_PEN_INFO> TestWin32Pen::history;

TEST_F(TestWin32Pen, deliversTheLocatorPositionBeforeTheTipTrigger)
{
    ASSERT_NO_FATAL_FAILURE(start(GFN_REQUEST_LOCATOR));
    history = {frame(20, POINTER_FLAG_DOWN)};
    ASSERT_TRUE(input->windowMessage(window, WM_POINTERDOWN, penId, 0));

    const gks::InputEvent position = input->poll();
    const gks::InputEvent trigger = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(20, position.position.x);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
}

TEST_F(TestWin32Pen, deliversCoalescedStrokeSamplesInTimeOrder)
{
    ASSERT_NO_FATAL_FAILURE(start(GFN_REQUEST_STROKE));
    history = {frame(40, POINTER_FLAG_UP), frame(30, POINTER_FLAG_UPDATE),
        frame(20, POINTER_FLAG_DOWN)};
    ASSERT_TRUE(input->windowMessage(window, WM_POINTERUP, penId, 0));

    const gks::InputEvent first = input->poll();
    const gks::InputEvent second = input->poll();
    const gks::InputEvent third = input->poll();
    const gks::InputEvent trigger = input->poll();

    ASSERT_EQ(gks::InputEventKind::Position, first.kind);
    ASSERT_EQ(gks::InputEventKind::Position, second.kind);
    ASSERT_EQ(gks::InputEventKind::Position, third.kind);
    EXPECT_FLOAT_EQ(20, first.position.x);
    EXPECT_FLOAT_EQ(30, second.position.x);
    EXPECT_FLOAT_EQ(40, third.position.x);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
}

TEST_F(TestWin32Pen, normalizesPressureForTheValuator)
{
    ASSERT_NO_FATAL_FAILURE(start(GFN_REQUEST_VALUATOR));
    history = {frame(20, POINTER_FLAG_DOWN, 768)};
    ASSERT_TRUE(input->windowMessage(window, WM_POINTERDOWN, penId, 0));

    const gks::InputEvent position = input->poll();

    ASSERT_TRUE(position.pressure);
    EXPECT_FLOAT_EQ(0.75f, *position.pressure);
}

TEST_F(TestWin32Pen, reportsCancellationWithoutATrigger)
{
    ASSERT_NO_FATAL_FAILURE(start(GFN_REQUEST_STROKE));
    history = {frame(20, POINTER_FLAG_DOWN)};
    ASSERT_TRUE(input->windowMessage(window, WM_POINTERDOWN, penId, 0));
    ASSERT_EQ(gks::InputEventKind::Position, input->poll().kind);
    history = {frame(30, POINTER_FLAG_CANCELED | POINTER_FLAG_UP)};
    ASSERT_TRUE(input->windowMessage(window, WM_POINTERUP, penId, 0));

    const gks::InputEvent canceled = input->poll();

    EXPECT_EQ(gks::InputEventKind::Break, canceled.kind);
    EXPECT_EQ(gks::InputEventKind::Idle, input->poll().kind);
}

TEST_F(TestWin32Pen, reportsLostPointerCaptureAsCancellation)
{
    ASSERT_NO_FATAL_FAILURE(start(GFN_REQUEST_STROKE));
    history = {frame(20, POINTER_FLAG_DOWN)};
    ASSERT_TRUE(input->windowMessage(window, WM_POINTERDOWN, penId, 0));
    ASSERT_EQ(gks::InputEventKind::Position, input->poll().kind);

    input->windowMessage(window, WM_POINTERCAPTURECHANGED, penId, 0);
    const gks::InputEvent canceled = input->poll();

    EXPECT_EQ(gks::InputEventKind::Break, canceled.kind);
}

TEST_F(TestWin32Pen, keepsTheRealMouseUsableAfterPenInput)
{
    ASSERT_NO_FATAL_FAILURE(start(GFN_REQUEST_LOCATOR));
    history = {frame(20, POINTER_FLAG_DOWN)};
    ASSERT_TRUE(input->windowMessage(window, WM_POINTERDOWN, penId, 0));
    ASSERT_EQ(gks::InputEventKind::Position, input->poll().kind);
    ASSERT_EQ(gks::InputEventKind::Trigger, input->poll().kind);
    ASSERT_TRUE(PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(50, 60)));

    const gks::InputEvent mouse = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, mouse.kind);
    EXPECT_FLOAT_EQ(50, mouse.position.x);
    EXPECT_FALSE(mouse.pressure);
}

namespace
{
Gint inquireWin32Window(Gint wsId, Gwin32window &window)
{
    Gescin input{};
    input.workstation = {wsId, nullptr, 0};
    Gescout output{};
    output.extension = &window;
    return gescape(GESC_WIN32_INQUIRE_WINDOW, &input, sizeof(window), &output, nullptr);
}
}

TEST_F(TestWin32, inquiresTheBorrowedWindowOfTheOpenWorkstation)
{
    Gwin32window result{};

    const Gint status = inquireWin32Window(wsId, result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(window, result.window);
}

TEST_F(TestWin32, rejectsWindowInquiryAfterClosingTheWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    Gwin32window result{};

    const Gint status = inquireWin32Window(wsId, result);

    EXPECT_EQ(GERROR_WS_NOT_OPEN, status);
}

TEST_F(TestGKSOpen, inquiresTheWindowOfWorkstationZero)
{
    constexpr Gint wsId = 0;
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, nullptr, GWSTYPE_WIN32));
    Gwin32window result{};

    const Gint status = inquireWin32Window(wsId, result);

    EXPECT_EQ(GERROR_NONE, status);
    EXPECT_NE(nullptr, result.window);

    EXPECT_EQ(GERROR_NONE, gclosews(wsId));
}

TEST_F(TestGKSOpen, rejectsWin32WindowInquiryForAnotherWorkstationType)
{
    constexpr Gint wsId = 17;
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, nullptr, GWSTYPE_WISS));
    Gwin32window result{};

    const Gint status = inquireWin32Window(wsId, result);

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);

    EXPECT_EQ(GERROR_NONE, gclosews(wsId));
}

namespace
{
Gint drawWin32(Gint wsId, const Gwin32drawing &drawing)
{
    Gescin input{};
    input.workstation = {wsId, &drawing, sizeof(drawing)};
    return gescape(GESC_WIN32_DRAW, &input, 0, nullptr, nullptr);
}

const Gwin32drawing redDot{
    [](HDC device, [[maybe_unused]] void *context)
    {
        EXPECT_TRUE(SetPixelV(device, 24, 32, RGB(255, 0, 0)));
    }, nullptr};
}

TEST_F(TestWin32, presentsDrawingMadeInTheNativeCallback)
{
    const Gint status = drawWin32(wsId, redDot);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 0, 0), pixelAt(24, 32));
}

TEST_F(TestWin32, restoresGdiCoordinatesAfterNativeDrawing)
{
    const Gwin32drawing drawing{[](HDC device, [[maybe_unused]] void *context)
        {
            EXPECT_TRUE(SetViewportOrgEx(device, 12, -24, nullptr));
        }, nullptr};
    ASSERT_EQ(GERROR_NONE, drawWin32(wsId, drawing));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    const Gint status = plotLine();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(lineX, lineY));
}

TEST_F(TestWin32, discardsNativeDrawingWhenGksRegenerates)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, drawWin32(wsId, redDot));
    ASSERT_EQ(RGB(255, 0, 0), pixelAt(24, 32));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Glimit viewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(24, 32));
}

namespace
{
Gint registerWin32Redraw(Gint wsId, const Gdisplayredraw &registration)
{
    Gescin input{};
    input.workstation = {wsId, &registration, sizeof(registration)};
    return gescape(GESC_WIN32_NOTIFY_REDRAW, &input, 0, nullptr, nullptr);
}

struct RedrawProbe
{
    Gint workstation = -1;
    std::vector<Gredrawreason> reasons;
    bool paintDot = false;
    Gint drawStatus = GERROR_NONE;
};

void observeRedraw(Gint workstation, Gredrawreason reason, void *context)
{
    RedrawProbe &probe = *static_cast<RedrawProbe *>(context);
    probe.workstation = workstation;
    probe.reasons.push_back(reason);
    if (probe.paintDot)
    {
        probe.drawStatus = drawWin32(workstation, redDot);
    }
}
}

TEST_F(TestWin32, reportsAnExposureAfterTheNativePaint)
{
    RedrawProbe probe;
    ASSERT_TRUE(ValidateRect(window, nullptr));
    ASSERT_EQ(GERROR_NONE, registerWin32Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_TRUE(InvalidateRect(window, nullptr, FALSE));
    ASSERT_TRUE(UpdateWindow(window));

    EXPECT_EQ(wsId, probe.workstation);
    EXPECT_EQ((std::vector<Gredrawreason>{GREDRAW_EXPOSURE}), probe.reasons);
}

TEST_F(TestWin32, unregistersTheRedrawHandler)
{
    RedrawProbe probe;
    ASSERT_EQ(GERROR_NONE, registerWin32Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_EQ(GERROR_NONE, registerWin32Redraw(wsId, {nullptr, nullptr}));
    ASSERT_TRUE(InvalidateRect(window, nullptr, FALSE));
    ASSERT_TRUE(UpdateWindow(window));

    EXPECT_TRUE(probe.reasons.empty());
}

TEST_F(TestWin32, allowsNativeDrawingFromAnExposureHandler)
{
    RedrawProbe probe;
    probe.paintDot = true;
    ASSERT_EQ(GERROR_NONE, registerWin32Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_TRUE(InvalidateRect(window, nullptr, FALSE));
    ASSERT_TRUE(UpdateWindow(window));

    EXPECT_EQ(GERROR_NONE, probe.drawStatus);
    EXPECT_EQ(RGB(255, 0, 0), pixelAt(24, 32));
}

TEST_F(TestWin32, doesNotNotifyRecursivelyWhenTheHandlerDraws)
{
    RedrawProbe probe;
    probe.paintDot = true;
    ASSERT_EQ(GERROR_NONE, registerWin32Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_TRUE(InvalidateRect(window, nullptr, FALSE));
    ASSERT_TRUE(UpdateWindow(window));

    EXPECT_EQ((std::vector<Gredrawreason>{GREDRAW_EXPOSURE}), probe.reasons);
}

TEST_F(TestWin32, doesNotReportRegenerationWhenThePictureStaysCurrent)
{
    RedrawProbe probe;
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_TRUE(ValidateRect(window, nullptr));
    ASSERT_EQ(GERROR_NONE, registerWin32Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_TRUE(probe.reasons.empty());
}

TEST_F(TestWin32, reportsRetainedRegenerationAfterAResize)
{
    RedrawProbe probe;
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    RECT outer{};
    ASSERT_TRUE(GetWindowRect(window, &outer));
    ASSERT_TRUE(SetWindowPos(window, nullptr, 0, 0, outer.right - outer.left + 64,
        outer.bottom - outer.top + 64, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
    ASSERT_TRUE(ValidateRect(window, nullptr));
    ASSERT_EQ(GERROR_NONE, registerWin32Redraw(wsId, {observeRedraw, &probe}));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((std::vector<Gredrawreason>{GREDRAW_REGENERATION}), probe.reasons);
}

namespace
{
Gint setDisplayExtent(Gint wsId, const Gdisplayextent &extent)
{
    Gescin input{};
    input.workstation = {wsId, &extent, sizeof(extent)};
    return gescape(GESC_DISPLAY_SET_LOGICAL_EXTENT, &input, 0, nullptr, nullptr);
}
}

TEST_F(TestWin32, mapsTheLogicalViewportToNativeDrawingPixels)
{
    ASSERT_EQ(GERROR_NONE, setDisplayExtent(wsId, {100, 100}));
    Glimit viewport{0, 50, 0, 50};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    ASSERT_EQ(GERROR_NONE, plotLine());

    EXPECT_EQ(RGB(255, 255, 255), pixelAt(200, lineY));
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(300, lineY));
}

TEST_F(TestWin32, keepsPixelArrayDimensionsInNativePixels)
{
    ASSERT_EQ(GERROR_NONE, setDisplayExtent(wsId, {100, 100}));
    const Grect rectangle{{0, 1}, {1, 0}};
    Gipoint size{};

    ASSERT_EQ(GERROR_NONE, ginqpixelarraydim(wsId, &rectangle, &size));

    EXPECT_EQ(lineY + 1, size.x);
    EXPECT_EQ(lineY + 1, size.y);
}

TEST_F(TestWin32, mapsNativeLocatorEventsThroughTheLogicalViewport)
{
    ASSERT_EQ(GERROR_NONE, setDisplayExtent(wsId, {100, 100}));
    Glimit viewport{0, 50, 0, 50};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const Gloc initial{0, {0, 0}};
    const Gdefloc setup{1, {0, 100, 0, 100}, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    ASSERT_TRUE(PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(120, lineY - 120)));
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_NEAR(0.5f, result.position.x, 0.01f);
    EXPECT_NEAR(0.5f, result.position.y, 0.01f);
}

TEST_F(TestWin32, clipsLocatorEchoInTheProjectedLogicalArea)
{
    ASSERT_EQ(GERROR_NONE, setDisplayExtent(wsId, {100, 100}));
    const Gloc initial{0, {0, 0}};
    const Gdefloc setup{3, {15, 35, 15, 35}, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    ASSERT_TRUE(PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(120, lineY - 120)));
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_EQ(RGB(255, 255, 255), pixelAt(120, lineY - 120));
}

TEST_F(TestWin32, retainsTheLogicalExtentWhenTheBackingBitmapResizes)
{
    ASSERT_EQ(GERROR_NONE, setDisplayExtent(wsId, {300, 200}));
    RECT outer{};
    ASSERT_TRUE(GetWindowRect(window, &outer));
    ASSERT_TRUE(SetWindowPos(window, nullptr, 0, 0, outer.right - outer.left + 64,
        outer.bottom - outer.top + 64, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(300, transform.current.v.xmax);
    EXPECT_FLOAT_EQ(200, transform.current.v.ymax);
}

TEST_F(TestWin32, restoresTheNativeExtent)
{
    ASSERT_EQ(GERROR_NONE, setDisplayExtent(wsId, {100, 100}));
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, setDisplayExtent(wsId, {0, 0}));
    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(static_cast<Gfloat>(lineY), transform.current.v.ymax);
}

namespace
{
Gint setRetention(Gint wsId, Gdisplayretention retention)
{
    Gescin input{};
    input.workstation = {wsId, &retention, sizeof(retention)};
    return gescape(GESC_DISPLAY_SET_NONSEGMENT_RETENTION, &input, 0, nullptr, nullptr);
}

Gint lineColorAt(Gint wsId)
{
    const Gpoint point{0.25f, 0};
    Gint color = -1;
    EXPECT_EQ(GERROR_NONE, ginqpixel(wsId, &point, &color));
    return color;
}

void requestSmallerViewport(Gint wsId)
{
    Glimit viewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
}
}

TEST_F(TestWin32, removesUnretainedNonsegmentLinesWhenThePictureRegenerates)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, setRetention(wsId, GDISPLAY_DISCARD_NONSEGMENT));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(1, lineColorAt(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    ASSERT_NO_FATAL_FAILURE(requestSmallerViewport(wsId));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(0, lineColorAt(wsId));
}

TEST_F(TestWin32, preservesQueuedLinesUntilTheirFirstPresentation)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, setRetention(wsId, GDISPLAY_DISCARD_NONSEGMENT));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_NO_FATAL_FAILURE(requestSmallerViewport(wsId));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(1, lineColorAt(wsId));
}

TEST_F(TestWin32, reportsAnUnretainedPictureAsNonemptyUntilRegeneration)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, setRetention(wsId, GDISPLAY_DISCARD_NONSEGMENT));
    ASSERT_EQ(GERROR_NONE, plotLine());
    Gwsdus status{};

    ASSERT_EQ(GERROR_NONE, ginqwsdeferupdatest(wsId, &status));

    EXPECT_EQ(GNOTEMPTY, status.dspsurf);
}

TEST_F(TestWin32, keepsSegmentStorageWhenNonsegmentRetentionIsDisabled)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, setRetention(wsId, GDISPLAY_DISCARD_NONSEGMENT));
    ASSERT_EQ(GERROR_NONE, gcreateseg(8));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    ASSERT_NO_FATAL_FAILURE(requestSmallerViewport(wsId));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(1, lineColorAt(wsId));
}

class TestWin32RetentionPair : public TestWin32
{
protected:
    static constexpr Gint other = 18;
    bool otherOpened = false;
    bool otherActive = false;

    void TearDown() override
    {
        if (otherActive)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(other));
        }
        if (otherOpened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(other));
        }
        TestWin32::TearDown();
    }
};

TEST_F(TestWin32RetentionPair, selectsRetentionIndependentlyOnTwoDisplays)
{
    ASSERT_EQ(GERROR_NONE, gopenws(other, nullptr, GWSTYPE_WIN32));
    otherOpened = true;
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gactivatews(other));
    otherActive = true;
    ASSERT_EQ(GERROR_NONE, setRetention(wsId, GDISPLAY_DISCARD_NONSEGMENT));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(other, GASTI, GSUPPRESSED));
    ASSERT_NO_FATAL_FAILURE(requestSmallerViewport(wsId));
    ASSERT_NO_FATAL_FAILURE(requestSmallerViewport(other));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gupdatews(other, GPERFORM));

    EXPECT_EQ(0, lineColorAt(wsId));
    EXPECT_EQ(1, lineColorAt(other));
}

TEST_F(TestWin32, reusesDcAttributesForRepeatedPatternFill)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(1));
    Gpoint area[]{{0.0f, 0.0f}, {0.3f, 0.0f}, {0.0f, 0.3f}};
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(area), area));
    const unsigned first = gks::win32DcChangesForTest(window);

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(area), area));

    EXPECT_EQ(first, gks::win32DcChangesForTest(window));
}

TEST_F(TestWin32, usesGdiForAnArcWithAStyledPen)
{
    std::unique_ptr<gks::Workstation> target = gks::openWin32(nullptr);
    ASSERT_TRUE(target);
    const Gpoint points[]{{0.75f, 0.5f}, {0.5f, 0.25f}, {0.25f, 0.5f}};
    const std::optional<gks::GdpPath> curve = gks::circularGdp(GGDP_ARC, points);
    ASSERT_TRUE(curve);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    const bool drawn = target->drawGdp(*curve, transform, {GLN_DASHED, 1, 3}, nullptr);

    EXPECT_TRUE(drawn);
}

TEST_F(TestWin32, rendersTheClockwiseArcBelowItsDiameter)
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

TEST_F(TestWin32, fillsAnAxisAlignedEllipseOnTheBackingDc)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const Gpoint center{0.5f, 0.5f};
    const Gpoint horizontal{0.75f, 0.5f};
    const Gpoint vertical{0.5f, 0.65f};

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &horizontal, &vertical));

    Gint color = -1;
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &center, &color));
    EXPECT_EQ(1, color);
}

TEST_F(TestWin32, drawsAnOpenInterpolantAsAGdiPath)
{
    std::unique_ptr<gks::Workstation> target = gks::openWin32(nullptr);
    ASSERT_TRUE(target);
    const Gpoint points[]{{0.25f, 0.5f}, {0.5f, 0.75f}, {0.75f, 0.5f}};
    const std::optional<gks::GdpPath> curve = gks::interpolatingGdp(GGDP_OPEN_CURVE, 3, points);
    ASSERT_TRUE(curve);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    const bool drawn = target->drawGdp(*curve, transform, {GLN_SOLID, 1, 2}, nullptr);

    EXPECT_TRUE(drawn);
}

TEST_F(TestWin32, reusesDcStateForTheSameNativeArc)
{
    std::unique_ptr<gks::Workstation> target = gks::openWin32(nullptr);
    ASSERT_TRUE(target);
    const Gpoint points[]{{0.75f, 0.5f}, {0.5f, 0.25f}, {0.25f, 0.5f}};
    const std::optional<gks::GdpPath> curve = gks::circularGdp(GGDP_ARC, points);
    ASSERT_TRUE(curve);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::GdpStroke stroke{GLN_DASHED, 1, 3};
    ASSERT_TRUE(target->drawGdp(*curve, transform, stroke, nullptr));
    const unsigned before = gks::win32DcChangesForTest(gks::win32Window(*target).window);
    ASSERT_GT(before, 0u);

    ASSERT_TRUE(target->drawGdp(*curve, transform, stroke, nullptr));

    EXPECT_EQ(before, gks::win32DcChangesForTest(gks::win32Window(*target).window));
}

TEST_F(TestWin32, rejectsPatternsForTheNativeEllipse)
{
    std::unique_ptr<gks::Workstation> target = gks::openWin32(nullptr);
    ASSERT_TRUE(target);
    const Gpoint axisTips[]{{0.5f, 0.5f}, {0.75f, 0.5f}, {0.5f, 0.6f}};
    const std::optional<gks::GdpPath> curve = gks::ellipseGdp(axisTips);
    ASSERT_TRUE(curve);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::FillArea area{{}, {}, GPATTERN, 1, 1};

    const bool native = target->fillGdp(*curve, transform, area);

    EXPECT_FALSE(native);
}

TEST_F(TestWin32, reusesDcAttributesForRepeatedWideLines)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(4));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, plotLine());
    const unsigned first = gks::win32DcChangesForTest(window);
    ASSERT_GT(first, 0u);

    ASSERT_EQ(GERROR_NONE, plotLine());

    EXPECT_EQ(first, gks::win32DcChangesForTest(window));
}

TEST_F(TestWin32, reusesTheSelectedPenForRepeatedLines)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    const unsigned first = gks::win32PenSelectionsForTest(window);

    ASSERT_EQ(GERROR_NONE, plotLine());

    EXPECT_EQ(first, gks::win32PenSelectionsForTest(window));
}

TEST_F(TestWin32, servicesCloseWhileAwaitingWithoutAnActiveInputDevice)
{
    ASSERT_TRUE(PostMessageW(window, WM_CLOSE, 0, 0));
    Gevent event{};

    const Gint status = gawaitevent(0.01f, &event);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FALSE(IsWindow(window));
}

TEST_F(TestWin32, removesTheNativeLocatorEchoAfterLeavingSampleMode)
{
    const int x = 100;
    const int y = 100;
    const Gfloat deviceY = static_cast<Gfloat>(lineY - y);
    const Gloc initial{0, {0.5f, 0.5f}};
    const Gdefloc setup{3, {90, 110, deviceY - 10, deviceY + 10}, initial.position};
    const COLORREF before = pixelAt(x, y);
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    ASSERT_TRUE(PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(x, y)));
    Gloc result{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));
    ASSERT_EQ(RGB(255, 255, 255), pixelAt(x, y));

    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GECHO));

    EXPECT_EQ(before, pixelAt(x, y));
}

TEST_F(TestWin32, samplesLocatorFromNativeMotion)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    ASSERT_TRUE(PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(100, 100)));
    Gloc result{};

    const Gint status = gsampleloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(0.5f, result.position.x);
}

TEST_F(TestWin32, groupsNativeEventsForAllSixLogicalClasses)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_TRUE(PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(100, 100)));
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

TEST_F(TestWin32, requestsLocatorFromANativeButtonMessage)
{
    ASSERT_TRUE(PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(100, 100)));
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, result.status);
}

TEST_F(TestWin32, requestsStrokeFromANativeButtonMessage)
{
    ASSERT_TRUE(PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(100, 100)));
    Gpoint points[2]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, points, numOf(points), &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1u, result.count);
}

TEST_F(TestWin32, requestsValuatorFromANativeButtonMessage)
{
    ASSERT_TRUE(PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(100, 100)));
    Gqval result{};

    const Gint status = greqval(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, result.status);
    EXPECT_GT(result.value, 0);
}

TEST_F(TestWin32, requestsChoiceFromNativeKeyMessages)
{
    ASSERT_TRUE(PostMessageW(window, WM_CHAR, '3', 0));
    ASSERT_TRUE(PostMessageW(window, WM_KEYDOWN, VK_RETURN, 0));
    Gchoice result{};

    const Gint status = greqchoice(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(3, result.choice);
}

TEST_F(TestWin32, requestsStringFromNativeKeyMessages)
{
    ASSERT_TRUE(PostMessageW(window, WM_CHAR, 'a', 0));
    ASSERT_TRUE(PostMessageW(window, WM_KEYDOWN, VK_RETURN, 0));
    Gchar text[3]{};
    Gistat result = GNONE;

    const Gint status = greqstring(wsId, 1, text, sizeof(text), &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result);
    EXPECT_STREQ("a", text);
}

TEST_F(TestWin32, requestsPickFromANativeButtonMessage)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
    ASSERT_TRUE(PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, lineY)));
    Gqpick result{};

    const Gint status = greqpick(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(1, result.pick.segment);
}

TEST_F(TestWin32, inquiresTheBackingBitmapWhenTheWindowIsHidden)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ShowWindow(window, SW_HIDE);
    const Gpoint point{0.125f, 0.0f};
    Gint color = -1;

    const Gint result = ginqpixel(wsId, &point, &color);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1, color);
}

TEST_F(TestWin32, readsNativeRgbPixelsInTopToBottomOrder)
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

TEST_F(TestWin32, inquiresAnArrayAcrossTheBackingBitmapEdge)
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

class TestWin32WissCopy : public TestWin32
{
protected:
    static constexpr Gint wissId = 29;
    static constexpr Gint segment = 17;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWin32::SetUp());
        ASSERT_EQ(GERROR_NONE, gopenws(wissId, nullptr, GWSTYPE_WISS));
    }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        Gwsstate state{};
        if (ginqwsst(wissId, &state) == GERROR_NONE)
        {
            if (state == GACTIVE)
            {
                EXPECT_EQ(GERROR_NONE, gdeactivatews(wissId));
            }
            EXPECT_EQ(GERROR_NONE, gclosews(wissId));
        }
        TestWin32::TearDown();
    }
};

TEST_F(TestWin32WissCopy, usesTheCurrentClipForThePolylineAfterACopy)
{
    Glimit device{0, 128, 0, 128};
    Glimit storedClip{0, 0.5f, 0, 1};
    Glimit currentClip{0.25f, 0.75f, 0, 1};
    Gpoint storedLine[]{{-0.5f, 0.25f}, {1.5f, 0.25f}};
    Gpoint nextLine[]{{-0.5f, 0.75f}, {1.5f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &device));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &storedClip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(5));
    ASSERT_EQ(GERROR_NONE, gactivatews(wissId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(storedLine), storedLine));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wissId));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetviewport(2, &currentClip));
    ASSERT_EQ(GERROR_NONE, gselntran(2));

    ASSERT_EQ(GERROR_NONE, gcopysegws(wsId, segment));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(nextLine), nextLine));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    const int y = lineY - 96;
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(80, y));
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(16, y));
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(112, y));
}

TEST_F(TestWin32, updatePresentsLinePixels)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(lineX, lineY));
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(lineX, lineY - 1));
}

TEST_F(TestWin32, paintRestoresDamagedPixels)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    HDC device = GetDC(window);
    ASSERT_NE(nullptr, device);
    const COLORREF damaged = SetPixel(device, lineX, lineY, RGB(0, 0, 0));
    ReleaseDC(window, device);
    ASSERT_EQ(RGB(0, 0, 0), damaged);
    const RECT damage{lineX, lineY, lineX + 1, lineY + 1};
    ASSERT_TRUE(InvalidateRect(window, &damage, FALSE));

    const BOOL painted = UpdateWindow(window);

    ASSERT_TRUE(painted);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(lineX, lineY));
}

TEST_F(TestWin32, updateReplaysLineAfterClientResize)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    RECT bounds{0, 0, 400, 240};
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
    ASSERT_TRUE(AdjustWindowRect(&bounds, style, FALSE));
    ASSERT_TRUE(SetWindowPos(window, nullptr, 0, 0, bounds.right - bounds.left,
        bounds.bottom - bounds.top, SWP_NOMOVE | SWP_NOZORDER));
    RECT client{};
    ASSERT_TRUE(GetClientRect(window, &client));
    ASSERT_EQ(240, client.bottom);

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(lineX, client.bottom - 1));
}

class TestWin32Line : public TestWin32
{
protected:
    static constexpr int left = 16;
    static constexpr int length = 17;
    Gpoint points[2]{{0, 0.5f}, {1, 0.5f}};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWin32::SetUp());
        Glimit viewport{left, left + 32, 0, 32};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    Gint drawLine()
    {
        return gpolyline(numOf(points), points);
    }

    std::string linePixels(int start, int count = length)
    {
        DisplayPixels pixels{GetDC(window), start, lineY - 16, count};
        const std::string result = pixelPattern(pixels);
        ReleaseDC(window, pixels.dc);
        return result;
    }

    void readReferenceLine(int penStyle, std::string &result, int count = length)
    {
        HDC windowDc = GetDC(window);
        ASSERT_NE(nullptr, windowDc);
        HDC reference = CreateCompatibleDC(windowDc);
        HBITMAP bitmap = CreateCompatibleBitmap(windowDc, 32, 1);
        ReleaseDC(window, windowDc);
        HPEN pen = CreatePen(penStyle, 1, RGB(255, 255, 255));
        if (reference && bitmap && pen)
        {
            HGDIOBJ originalBitmap = SelectObject(reference, bitmap);
            HGDIOBJ originalPen = SelectObject(reference, pen);
            EXPECT_NE(nullptr, originalBitmap);
            EXPECT_NE(nullptr, originalPen);
            EXPECT_TRUE(PatBlt(reference, 0, 0, 32, 1, BLACKNESS));
            EXPECT_NE(0, SetBkMode(reference, TRANSPARENT));
            POINT vertices[]{{0, 0}, {32, 0}};
            EXPECT_TRUE(Polyline(reference, vertices, numOf(vertices)));
            result = pixelPattern({reference, 0, 0, count});
            SelectObject(reference, originalPen);
            SelectObject(reference, originalBitmap);
        }
        else
        {
            ADD_FAILURE() << "Cannot create the reference line surface";
        }
        DeleteObject(pen);
        DeleteObject(bitmap);
        DeleteDC(reference);
    }

private:
    struct DisplayPixels
    {
        HDC dc;
        int x;
        int y;
        int count;
    };

    static std::string pixelPattern(const DisplayPixels &pixels)
    {
        std::string result;
        for (int offset = 0; offset < pixels.count; ++offset)
        {
            const COLORREF color = GetPixel(pixels.dc, pixels.x + offset, pixels.y);
            result.push_back(color == RGB(255, 255, 255) ? '#'
                : color == RGB(0, 0, 0) ? '.' : '?');
        }
        return result;
    }
};

struct Win32LineStyle
{
    const char *name;
    Gint type;
    int penStyle;
};

void PrintTo(const Win32LineStyle &style, std::ostream *output)
{
    *output << style.name;
}

class TestWin32LineStyle : public TestWin32Line, public testing::WithParamInterface<Win32LineStyle>
{
};

TEST_P(TestWin32LineStyle, matchesNativeGdiLineStyle)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GetParam().type));
    ASSERT_EQ(GERROR_NONE, drawLine());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    std::string expected;
    ASSERT_NO_FATAL_FAILURE(readReferenceLine(GetParam().penStyle, expected));
    EXPECT_EQ(expected, linePixels(left));
}

INSTANTIATE_TEST_SUITE_P(Standard, TestWin32LineStyle, testing::Values(
    Win32LineStyle{"Solid", GLN_SOLID, PS_SOLID},
    Win32LineStyle{"Dashed", GLN_DASHED, PS_DASH},
    Win32LineStyle{"Dotted", GLN_DOTTED, PS_DOT},
    Win32LineStyle{"DashDot", GLN_DASHDOT, PS_DASHDOT}),
    [](const testing::TestParamInfo<Win32LineStyle> &info) { return info.param.name; });

TEST_F(TestWin32Line, clipsDashedLineToWorkstationWindow)
{
    Glimit windowLimits{0.25f, 0.75f, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &windowLimits));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, drawLine());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    std::string expected;
    ASSERT_NO_FATAL_FAILURE(readReferenceLine(PS_DASH, expected, 13));
    EXPECT_EQ("." + expected, linePixels(left - 1, 14));
}

TEST_F(TestWin32Line, replaysRetainedDashStyleAfterRemapping)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));
    Glimit viewport{32, 64, 0, 32};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("........", linePixels(left, 8));
    std::string expected;
    ASSERT_NO_FATAL_FAILURE(readReferenceLine(PS_DASH, expected));
    EXPECT_EQ(expected, linePixels(32));
}

TEST_F(TestWin32Line, drawsASevenPixelSolidLine)
{
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(7));
    ASSERT_EQ(GERROR_NONE, drawLine());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(left + 8, lineY - 19));
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(left + 8, lineY - 20));
}

TEST_F(TestWin32Line, drawsAStyledWideLine)
{
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(5));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, drawLine());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    std::string pixels;
    for (int x = left; x < left + 32; ++x)
    {
        pixels += pixelAt(x, lineY - 17) == RGB(255, 255, 255) ? '#' : '.';
    }
    EXPECT_NE(std::string::npos, pixels.find('#'));
    EXPECT_NE(std::string::npos, pixels.find('.'));
}

TEST_F(TestWin32Line, clipsWideInkToTheNormalizationViewport)
{
    Glimit clip{0, 1, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(7));
    ASSERT_EQ(GERROR_NONE, drawLine());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(left + 8, lineY - 17));
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(left + 8, lineY - 15));
}

TEST_F(TestWin32Line, replaysTheRetainedLineWidth)
{
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(7));
    ASSERT_EQ(GERROR_NONE, drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(1));
    Glimit viewport{32, 64, 0, 32};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(40, lineY - 18));
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(24, lineY - 18));
}

TEST_F(TestWin32, realizesPatternBrushWhenOriginChanges)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gint colors[]{1, 0};
    const Gptbundl pattern{{2, 1}, colors};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, 2, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    Gpoint size{4.0f / lineY, 4.0f / lineY};
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    Gpoint square[]{{0, 0}, {0.25f, 0}, {0.25f, 0.25f}, {0, 0.25f}};
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(square), square));
    const unsigned selections = gks::win32BrushSelectionsForTest(window);
    Gpoint origin{2.0f / lineY, 0};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(square), square));

    EXPECT_EQ(selections + 1, gks::win32BrushSelectionsForTest(window));
}

TEST_F(TestWin32, rendersCustomPatternColorIndices)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gint colors[]{1, 0};
    const Gptbundl pattern{{2, 1}, colors};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, 2, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    Gpoint size{4.0f / lineY, 4.0f / lineY};
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    Gpoint square[]{{0, 0}, {0.25f, 0}, {0.25f, 0.25f}, {0, 0.25f}};
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(square), square));
    const Gpoint upperLeft{1.0f / lineY, 5.0f / lineY};
    const Gipoint dimensions{3, 1};
    Gint actual[3]{};
    Gpxarray pixels{GABSENT, actual};

    const Gint result = ginqpixelarray(wsId, &upperLeft, &dimensions, 3, &pixels);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1, actual[0]);
    EXPECT_EQ(0, actual[1]);
    EXPECT_EQ(0, actual[2]);
}

TEST_F(TestWin32, inquiresTheNativePredefinedPattern)
{
    Gint colors[64]{};
    Gptbundl pattern{{}, colors};

    const Gint result = ginqpredpatrep(GWSTYPE_WIN32, 1, 64, &pattern);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(8u, pattern.dimensions.x_dim);
    EXPECT_EQ(8u, pattern.dimensions.y_dim);
    EXPECT_EQ(0, colors[16]);
    EXPECT_EQ(1, colors[17]);
}

TEST_F(TestWin32, inquiresTheFixedForegroundAsRealized)
{
    Gcobundl requested{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &requested));
    Gcobundl realized{};

    const Gint result = ginqcolorrepvalue(wsId, 1, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_FLOAT_EQ(1.0f, realized.red);
    EXPECT_FLOAT_EQ(1.0f, realized.green);
    EXPECT_FLOAT_EQ(1.0f, realized.blue);
}

TEST_F(TestWin32, reportsRealizableWidthLimits)
{
    Gint count = 0;
    Glnfac facilities{};

    const Gint status = ginqlinefacil(GWSTYPE_WIN32, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1024, facilities.widths);
    EXPECT_FLOAT_EQ(1, facilities.nom_width);
    EXPECT_FLOAT_EQ(1, facilities.min_width);
    EXPECT_FLOAT_EQ(1024, facilities.max_width);
}

TEST_F(TestWin32, reportsFourStandardLineTypes)
{
    Gint types[4]{};
    Gint count = 0;
    Glnfac facilities{};
    facilities.types = {numOf(types), types};

    const Gint status = ginqlinefacil(GWSTYPE_WIN32, numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(4, count);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

class TestWin32Marker : public TestWin32
{
protected:
    static constexpr int markerX = 50;
    static constexpr COLORREF white = RGB(255, 255, 255);
    static constexpr COLORREF black = RGB(0, 0, 0);
    int markerY = 0;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWin32::SetUp());
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        markerY = lineY - 50;
    }

    void plotMarker(Gfloat x = 0.5f)
    {
        Gpoint point{x, 0.5f};
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

class TestWin32NativeShape : public TestWin32Marker, public testing::WithParamInterface<Gint>
{
protected:
    void expectGliRaster()
    {
        constexpr int extent = 17;
        constexpr int center = 8;
        HDC windowDc = GetDC(window);
        ASSERT_NE(nullptr, windowDc);
        HDC reference = CreateCompatibleDC(windowDc);
        HBITMAP bitmap = CreateCompatibleBitmap(windowDc, extent, extent);
        if (reference && bitmap)
        {
            HGDIOBJ previous = SelectObject(reference, bitmap);
            PatBlt(reference, 0, 0, extent, extent, BLACKNESS);
            HGDIOBJ pen = SelectObject(reference, GetStockObject(WHITE_PEN));
            switch (GetParam())
            {
            case GMK_DOT:
                SetPixel(reference, center, center, white);
                break;
            case GMK_CIRCLE:
                Arc(reference, 2, 2, 14, 14, 2, 2, 2, 2);
                break;
            case GMK_PLUS:
                drawRays(reference, {{8, 2}, {2, 8}, {8, 14}, {14, 8}});
                break;
            case GMK_STAR:
                drawRays(reference, {{8, 2}, {2, 6}, {4, 14}, {12, 14}, {14, 6}});
                break;
            case GMK_DIAGONAL_CROSS:
                drawRays(reference, {{2, 2}, {2, 14}, {14, 14}, {14, 2}});
                break;
            }

            for (int y = 0; y < extent; ++y)
            {
                for (int x = 0; x < extent; ++x)
                {
                    EXPECT_EQ(GetPixel(reference, x, y),
                        GetPixel(windowDc, markerX - center + x, markerY - center + y))
                        << "marker pixel (" << x << ", " << y << ")";
                }
            }

            SelectObject(reference, pen);
            SelectObject(reference, previous);
        }
        else
        {
            ADD_FAILURE() << "Cannot create the reference bitmap";
        }
        DeleteObject(bitmap);
        DeleteDC(reference);
        ReleaseDC(window, windowDc);
    }

private:
    static void drawRays(HDC device, std::initializer_list<POINT> endpoints)
    {
        for (const POINT &endpoint : endpoints)
        {
            POINT ray[]{{8, 8}, endpoint};
            Polyline(device, ray, numOf(ray));
        }
    }
};

TEST_P(TestWin32NativeShape, matchesGliNativeRaster)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GetParam()));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(GetParam() == GMK_DOT ? 1.0f : 2.0f));

    ASSERT_NO_FATAL_FAILURE(plotMarker());

    expectGliRaster();
}

INSTANTIATE_TEST_SUITE_P(StandardMarkers, TestWin32NativeShape,
    testing::Values(GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS));

TEST_F(TestWin32Marker, drawsADotWithTheBackgroundColorIndex)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_NO_FATAL_FAILURE(plotMarker());
    ASSERT_EQ(white, pixelAt(markerX, markerY));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(0));

    ASSERT_NO_FATAL_FAILURE(plotMarker());

    EXPECT_EQ(black, pixelAt(markerX, markerY));
}

TEST_F(TestWin32Marker, clipsANativeMarkerAtTheWorkstationViewport)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));

    ASSERT_NO_FATAL_FAILURE(plotMarker(0.99f));

    EXPECT_EQ(white, pixelAt(100, markerY));
    EXPECT_EQ(black, pixelAt(101, markerY));
}

TEST_F(TestWin32Marker, clipsANativeMarkerAtTheNormalizationViewport)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));

    ASSERT_NO_FATAL_FAILURE(plotMarker(0.98f));

    EXPECT_EQ(white, pixelAt(50, markerY));
    EXPECT_EQ(black, pixelAt(51, markerY));
}

TEST_F(TestWin32Marker, restoresTheClipBeforeDrawingTheNextPrimitive)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_NO_FATAL_FAILURE(plotMarker());
    ASSERT_EQ(GERROR_NONE, gselntran(0));

    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(white, pixelAt(75, lineY));
}

TEST_F(TestWin32Marker, replaysANativeDotAtTheRemappedPosition)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_NO_FATAL_FAILURE(plotMarker());
    Glimit viewport{0.0f, 120.0f, 0.0f, 120.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(white, pixelAt(60, lineY - 60));
    EXPECT_EQ(black, pixelAt(59, lineY - 60));
    EXPECT_EQ(black, pixelAt(markerX, markerY));
}

TEST_F(TestWin32Marker, keepsTheDotAtItsMinimumSize)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(6.0f));

    ASSERT_NO_FATAL_FAILURE(plotMarker());

    EXPECT_EQ(white, pixelAt(markerX, markerY));
    EXPECT_EQ(black, pixelAt(markerX - 1, markerY));
    EXPECT_EQ(black, pixelAt(markerX + 1, markerY));
}

TEST_F(TestWin32Marker, replaysTheOriginalPlusSize)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));
    ASSERT_NO_FATAL_FAILURE(plotMarker());
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(1));
    Glimit viewport{10, 110, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(white, pixelAt(55, markerY));
    EXPECT_EQ(black, pixelAt(53, markerY));
}

TEST_F(TestWin32Marker, reportsRealizableMarkerSizes)
{
    Gmkfac facilities{};
    Gint count = 0;

    const Gint status = ginqmarkerfacil(GWSTYPE_WIN32, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(6, facilities.nom_size);
    EXPECT_FLOAT_EQ(2, facilities.min_size);
    EXPECT_FLOAT_EQ(384, facilities.max_size);
}

class TestWin32Text : public TestWin32
{
protected:
    Gpoint anchor{0.25f, 0.25f};
    static constexpr COLORREF white = RGB(255, 255, 255);
    static constexpr COLORREF black = RGB(0, 0, 0);

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWin32::SetUp());
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));
    }

    void plotText(const char *string)
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, string));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    bool hasInk(int left, int right, int bottom, int top)
    {
        HDC device = GetDC(window);
        if (!device)
        {
            ADD_FAILURE() << "Cannot read the window device context";
            return false;
        }
        bool ink = false;
        for (int y = bottom; y <= top && !ink; ++y)
        {
            for (int x = left; x <= right && !ink; ++x)
            {
                ink = GetPixel(device, x, lineY - y) == white;
            }
        }
        ReleaseDC(window, device);
        return ink;
    }
};

TEST_F(TestWin32Text, placesNativeGlyphsWithinTheMeasuredExtent)
{
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "HH", &extent));

    ASSERT_NO_FATAL_FAILURE(plotText("HH"));

    EXPECT_GT(extent.concat.x, anchor.x);
    EXPECT_FLOAT_EQ(anchor.y, extent.concat.y);
    EXPECT_TRUE(hasInk(25, static_cast<int>(extent.corner_3.x * 100),
        25, static_cast<int>(extent.corner_3.y * 100)));
}

TEST_F(TestWin32Text, rotatesNativeTextWithTheCharacterUpVector)
{
    Gpoint up{-1.0f, 0.0f};
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "HH", &extent));

    ASSERT_NO_FATAL_FAILURE(plotText("HH"));

    EXPECT_FLOAT_EQ(anchor.x, extent.concat.x);
    EXPECT_GT(extent.concat.y, anchor.y);
    EXPECT_TRUE(hasInk(4, 24, 28, static_cast<int>(extent.concat.y * 100)));
    EXPECT_FALSE(hasInk(27, 48, 27, 48));
}

TEST_F(TestWin32Text, clipsNativeTextToTheWorkstationViewport)
{
    Glimit viewport{0.0f, 50.0f, 0.0f, 50.0f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    anchor = {0.9f, 0.5f};

    ASSERT_NO_FATAL_FAILURE(plotText("HHHH"));

    EXPECT_TRUE(hasInk(45, 50, 25, 36));
    EXPECT_FALSE(hasInk(51, 78, 25, 36));
}

TEST_F(TestWin32Text, replaysNativeTextAfterRemapping)
{
    ASSERT_NO_FATAL_FAILURE(plotText("H"));
    Glimit viewport{0.0f, 160.0f, 0.0f, 160.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_TRUE(hasInk(40, 68, 40, 73));
    EXPECT_FALSE(hasInk(25, 37, 25, 37));
}

TEST_F(TestWin32, reportsCharacterPrecision)
{
    Gtxfp fonts[64]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    const Gint status = ginqtextfacil(GWSTYPE_WIN32, numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(std::any_of(fonts, fonts + facilities.fps,
        [](const Gtxfp &font) { return font.font == 1 && font.prec == GP_CHAR; }));
}

TEST_F(TestWin32Text, placesCharacterPrecisionGlyphsWithinTheExpandedExtent)
{
    Gtxfp precision{1, GP_CHAR};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&precision));
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.5f));
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.2f));
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "A", &extent));

    ASSERT_NO_FATAL_FAILURE(plotText("A"));

    EXPECT_GT(extent.corner_3.x, anchor.x);
    EXPECT_TRUE(hasInk(25, static_cast<int>(std::lround(extent.corner_3.x * 100)),
        25, static_cast<int>(std::lround(extent.corner_3.y * 100))));
}

TEST_F(TestWin32Text, drawsExplicitStrokePrecisionWithTheStrokeFont)
{
    Gtxfp font{1, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));

    ASSERT_NO_FATAL_FAILURE(plotText("A"));

    EXPECT_EQ(white, pixelAt(26, lineY - 26));
    EXPECT_EQ(white, pixelAt(32, lineY - 38));
    EXPECT_EQ(white, pixelAt(39, lineY - 26));
}

class TestWin32Fill : public TestWin32
{
protected:
    static constexpr COLORREF white = RGB(255, 255, 255);
    static constexpr COLORREF black = RGB(0, 0, 0);

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWin32::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void draw(Gflinter style, Gint index = 1)
    {
        Gpoint rectangle[]{{0.25f, 0.25f}, {0.75f, 0.25f},
            {0.75f, 0.75f}, {0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(style));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(index));
        ASSERT_EQ(GERROR_NONE, gfillarea(numOf(rectangle), rectangle));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    void clipAtTheMiddle()
    {
        Glimit clip{0.25f, 0.5f, 0, 1};
        ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
        ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
        ASSERT_EQ(GERROR_NONE, gselntran(1));
        ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    }
};

class TestWin32CellArray : public TestWin32Fill
{
protected:
    Grect rectangle{{0.25f, 0.75f}, {0.84f, 0.25f}};
    Gidim dimensions{3, 2};
    Gint colors[6]{1, 0, 0, 0, 1, 1};

    void submit()
    {
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    COLORREF gridPixel(int x, int y)
    {
        return pixelAt(x, lineY - y);
    }
};

TEST_F(TestWin32CellArray, drawsAsymmetricRowsWithOddBitmapWidth)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ(white, gridPixel(35, 65));
    EXPECT_EQ(black, gridPixel(55, 65));
    EXPECT_EQ(black, gridPixel(74, 65));
    EXPECT_EQ(black, gridPixel(35, 35));
    EXPECT_EQ(white, gridPixel(55, 35));
    EXPECT_EQ(white, gridPixel(83, 35));
    EXPECT_EQ(black, gridPixel(84, 35));
}

TEST_F(TestWin32CellArray, honorsReversedRowsAndColumns)
{
    rectangle = {{0.84f, 0.25f}, {0.25f, 0.75f}};

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ(white, gridPixel(74, 35));
    EXPECT_EQ(black, gridPixel(55, 35));
    EXPECT_EQ(black, gridPixel(74, 65));
    EXPECT_EQ(white, gridPixel(35, 65));
}

TEST_F(TestWin32CellArray, clipsWithoutRescalingCells)
{
    Glimit clip{0.35f, 0.65f, 0.4f, 0.7f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ(black, gridPixel(34, 65));
    EXPECT_EQ(white, gridPixel(35, 65));
    EXPECT_EQ(white, gridPixel(44, 65));
    EXPECT_EQ(black, gridPixel(45, 65));
    EXPECT_EQ(black, gridPixel(40, 71));
    EXPECT_EQ(white, gridPixel(60, 40));
    EXPECT_EQ(black, gridPixel(60, 39));
    EXPECT_EQ(black, gridPixel(66, 45));
}

TEST_F(TestWin32CellArray, replaysAtTheRemappedViewport)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    colors[0] = 0;
    Glimit viewport{20, 120, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(black, gridPixel(35, 65));
    EXPECT_EQ(white, gridPixel(55, 65));
    EXPECT_EQ(black, gridPixel(75, 65));
}

TEST_F(TestWin32Fill, clipsASolidPolygon)
{
    ASSERT_NO_FATAL_FAILURE(clipAtTheMiddle());

    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    EXPECT_EQ(white, pixelAt(49, lineY - 50));
    EXPECT_EQ(black, pixelAt(51, lineY - 50));
}

TEST_F(TestWin32Fill, clipsAHollowOutlineWithoutAddingAnEdge)
{
    ASSERT_NO_FATAL_FAILURE(clipAtTheMiddle());

    ASSERT_NO_FATAL_FAILURE(draw(GHOLLOW));

    EXPECT_EQ(white, pixelAt(25, lineY - 50));
    EXPECT_EQ(white, pixelAt(49, lineY - 25));
    EXPECT_EQ(black, pixelAt(51, lineY - 25));
    EXPECT_EQ(black, pixelAt(50, lineY - 50));
}

TEST_F(TestWin32Fill, tilesTheGliPattern)
{
    Gpoint origin{0, static_cast<Gfloat>(lineY % 8) / 100};
    Gpoint size{0.08f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));

    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));

    const int row = ((lineY - 50) / 4) * 4 + 2;
    EXPECT_EQ(black, pixelAt(48, row));
    EXPECT_EQ(white, pixelAt(49, row));
}

TEST_F(TestWin32Fill, alignsAndScalesTheGliPattern)
{
    Gpoint origin{0.33f, 0.61f};
    Gpoint size{0.16f, 0.16f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));

    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));

    EXPECT_EQ(black, pixelAt(34, lineY - 57));
    EXPECT_EQ(white, pixelAt(35, lineY - 57));
    EXPECT_EQ(white, pixelAt(36, lineY - 57));
    EXPECT_EQ(black, pixelAt(37, lineY - 57));
}

TEST_F(TestWin32Fill, clipsTheAlignedGliPattern)
{
    Glimit clip{0.35f, 0.65f, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    Gpoint origin{0.33f, 0.61f};
    Gpoint size{0.16f, 0.16f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));

    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));

    EXPECT_EQ(black, pixelAt(34, lineY - 57));
    EXPECT_EQ(white, pixelAt(35, lineY - 57));
    EXPECT_EQ(black, pixelAt(37, lineY - 57));
}

TEST_F(TestWin32Fill, replaysTheRetainedGliPatternPhase)
{
    Gpoint origin{0.33f, 0.61f};
    Gpoint size{0.16f, 0.16f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));
    origin = {0, 0};
    size = {0.08f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    Glimit viewport{20, 120, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(white, pixelAt(55, lineY - 57));
    EXPECT_EQ(black, pixelAt(57, lineY - 57));
}

TEST_F(TestWin32Fill, realizesTheGliHatch)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    ASSERT_NO_FATAL_FAILURE(draw(GHATCH, -1));

    EXPECT_EQ(white, pixelAt(48, lineY - 50));
    EXPECT_EQ(black, pixelAt(49, lineY - 50));
}

TEST_F(TestWin32Fill, replaysTheRetainedInteriorAndColor)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(0));
    Glimit viewport{20, 120, 0, 100};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(black, pixelAt(30, lineY - 50));
    EXPECT_EQ(white, pixelAt(80, lineY - 50));
}

TEST_F(TestWin32Fill, scanConvertsVerticesOutsideTheGdiRegionRange)
{
    Gpoint points[]{{-0.1f, 0.25f}, {1000000.0f, 0.25f},
        {1000000.0f, 0.75f}, {-0.1f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(white, pixelAt(50, lineY - 50));
    EXPECT_EQ(black, pixelAt(101, lineY - 50));
}

TEST_F(TestWin32Fill, realizesAnUnknownHatchAsTheDefaultHatch)
{
    ASSERT_NO_FATAL_FAILURE(draw(GHATCH, -1000));

    EXPECT_EQ(white, pixelAt(48, lineY - 50));
    EXPECT_EQ(black, pixelAt(49, lineY - 50));
}

TEST_F(TestGKSOpen, reportsWin32FillFacilities)
{
    Gflinter styles[4]{};
    Gint hatches[11]{};
    Gflfac facilities{0, styles, hatches, 0};
    Gint count{};

    const Gint status = ginqfillfacil(GWSTYPE_WIN32, numOf(hatches), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(4, facilities.n_interiors);
    EXPECT_EQ(GHATCH, styles[3]);
    EXPECT_EQ(11, count);
    EXPECT_EQ(-1, hatches[0]);
    EXPECT_EQ(-11, hatches[10]);
}

TEST_F(TestWin32, closeDestroysWindow)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FALSE(IsWindow(window));
}

TEST_F(TestWin32, closeReleasesGdiObjects)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(initialGdiCount, GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
}
} // namespace

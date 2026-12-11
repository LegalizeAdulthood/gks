#include <workstation_test_support.h>

#include <gks/workstation.h>
#include <gks/input_queue.h>
#include <gks/request_input.h>
#include <gks/raster_pattern.h>
#include <gks/metafile.h>

#include <vector>

#include <error.h>
#include <TestGKSOpen.h>
#include <TestWSOpen.h>

#include <gks/gks.h>
#include <gks/display_escapes.h>
#include <gks/tek.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <ostream>
#include <string>

using namespace testing;

TEST(WorkstationColorTable, preservesStorageAcrossEightBitBoundary)
{
    const Gcobundl defaults[]{{0, 0, 0}, {1, 1, 1}};
    std::vector<Gcobundl> table = gks::makeWorkstationColorTable(4096, defaults, 2);

    table.at(255).red = 0.25f;
    table.at(256).red = 0.5f;
    table.at(4095).red = 0.75f;

    EXPECT_FLOAT_EQ(0.25f, table.at(255).red);
    EXPECT_FLOAT_EQ(0.5f, table.at(256).red);
    EXPECT_FLOAT_EQ(0.75f, table.at(4095).red);
}

TEST(WorkstationColorTable, initializesEntriesBeyondThePredefinedPalette)
{
    const Gcobundl defaults[]{{0, 0, 0}, {1, 1, 1}};

    const std::vector<Gcobundl> table = gks::makeWorkstationColorTable(4096, defaults, 2);

    EXPECT_FLOAT_EQ(0.0f, table.at(4095).red);
}

void PrintTo(const Gpoint &point, std::ostream *output)
{
    *output << '(' << point.x << ", " << point.y << ')';
}

void PrintTo(const Gidim &dimensions, std::ostream *output)
{
    *output << dimensions.x_dim << " x " << dimensions.y_dim;
}

TEST(TestLogicalMeasure, ownsItsInitialString)
{
    std::string initial = "initial";
    gks::StringMeasure measure(initial, 0, 72);

    initial.front() = 'X';

    EXPECT_EQ("initial", measure.text());
}

TEST(TestLogicalMeasure, snapshotsEditedStringByValue)
{
    gks::StringMeasure measure("ac", 1, 72);
    const std::string snapshot = measure.text();

    measure.update({gks::InputEventKind::Key, {}, 'b'});

    EXPECT_EQ("ac", snapshot);
}

class ScriptedRequest : public gks::RequestInput
{
public:
    std::vector<gks::InputEvent> events;
    std::size_t next = 0;
    Gint begins = 0;
    Gint ends = 0;
    bool continuousInput = false;
    std::vector<std::optional<gks::InputEcho>> echoes;

    void setEcho([[maybe_unused]] GFunction request, std::optional<gks::InputEcho> echo) override
    {
        echoes.push_back(std::move(echo));
    }

    GError changeMode([[maybe_unused]] GFunction function, [[maybe_unused]] Gint device,
        [[maybe_unused]] Gimode mode, [[maybe_unused]] Gesw echo) override
    {
        return continuousInput ? GERROR_NONE : GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE;
    }

    bool begin([[maybe_unused]] const gks::InputPrompt &prompt) override
    {
        ++begins;
        return true;
    }

    gks::InputEvent read() override
    {
        return events.at(next++);
    }

    gks::InputEvent poll() override
    {
        return next == events.size() ? gks::InputEvent{gks::InputEventKind::Idle, {}} : read();
    }

    void end() override
    {
        ++ends;
    }
};

struct AffinePatternCase
{
    Gpoint width;
    Gpoint height;
    Gpoint point;
    Gint color;
};

class TestAffinePattern : public TestWithParam<AffinePatternCase> {};

TEST_P(TestAffinePattern, mapsRowsAndColumnsThroughBothBasisVectors)
{
    const AffinePatternCase &value = GetParam();
    const gks::IndexedPattern tile{{2, 2}, {2, 3, 4, 5}};
    const gks::AffinePattern sampling{{10, 10}, value.width, value.height};

    const Gint color = sampling.colorAt(tile, value.point);

    EXPECT_EQ(value.color, color);
}

INSTANTIATE_TEST_SUITE_P(PatternTransforms, TestAffinePattern,
    Values(AffinePatternCase{{0, 8}, {-8, 0}, {8, 16}, 5},
        AffinePatternCase{{8, 0}, {4, 8}, {15, 12}, 5},
        AffinePatternCase{{-8, 0}, {0, 8}, {4, 12}, 5},
        AffinePatternCase{{-8, 0}, {0, 8}, {12, 12}, 5}));

TEST(TestInputQueue, preservesOrderAcrossTriggerGroups)
{
    gks::InputQueue queue;
    queue.push({{12, 1, GFN_REQUEST_LOCATOR, Gloc{0, {0, 0}}}});
    queue.push({{34, 1, GFN_REQUEST_CHOICE, Gchoice{GC_OK, 3}}});

    const std::optional<gks::InputReport> first = queue.pop();
    const std::optional<gks::InputReport> second = queue.pop();

    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    EXPECT_LT(first->group, second->group);
    EXPECT_EQ(12, first->wsId);
    EXPECT_EQ(34, second->wsId);
}

TEST(TestInputQueue, assignsOneGroupToReportsFromOneTrigger)
{
    gks::InputQueue queue;

    queue.push({{12, 1, GFN_REQUEST_LOCATOR, Gloc{0, {0, 0}}},
        {12, 1, GFN_REQUEST_CHOICE, Gchoice{GC_OK, 3}}});

    const std::optional<gks::InputReport> first = queue.pop();
    const std::optional<gks::InputReport> second = queue.pop();
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    EXPECT_EQ(first->group, second->group);
}

TEST(TestInputQueue, ownsTheStringCapturedAtTriggerTime)
{
    gks::InputQueue queue;
    std::string measure = "first";
    queue.push({{12, 1, GFN_REQUEST_STRING, measure}});

    measure = "second";

    const std::optional<gks::InputReport> report = queue.pop();
    ASSERT_TRUE(report);
    EXPECT_EQ("first", std::get<std::string>(report->measure));
}

TEST(TestInputPolling, stopsAtIdleWithoutReading)
{
    ScriptedRequest backend;

    const gks::InputEvent event = backend.poll();

    EXPECT_EQ(gks::InputEventKind::Idle, event.kind);
}

TEST(TestInputPolling, deliversScriptedInput)
{
    ScriptedRequest backend;
    backend.events = {{gks::InputEventKind::Key, {}, 'x'}};

    const gks::InputEvent event = backend.poll();

    EXPECT_EQ('x', event.key);
}

TEST(TestRequestInteraction, startsFromAResetMeasure)
{
    ScriptedRequest backend;
    backend.events = {{gks::InputEventKind::Trigger, {}}};
    const gks::InputPrompt prompt{GECHO, {0, 1, 0, 1}};
    Gint measure = 10;

    const gks::RequestResult result = gks::runInputRequest(backend, prompt,
        [&] { measure = 1; }, [](const gks::InputEvent &event) {
            return event.kind == gks::InputEventKind::Trigger;
        });

    ASSERT_EQ(gks::RequestResult::Completed, result);
    EXPECT_EQ(1, measure);
}

class TestRequestEnd : public TestWithParam<gks::InputEventKind>
{
};

TEST_P(TestRequestEnd, restoresTemporaryState)
{
    ScriptedRequest backend;
    backend.events = {{GetParam(), {}}};
    const gks::InputPrompt prompt{GECHO, {0, 1, 0, 1}};

    gks::runInputRequest(backend, prompt, [] {}, [](const gks::InputEvent &event) {
        return event.kind == gks::InputEventKind::Trigger;
    });

    EXPECT_EQ(1, backend.ends);
}

INSTANTIATE_TEST_SUITE_P(Termination, TestRequestEnd, Values(gks::InputEventKind::Trigger,
    gks::InputEventKind::Break, gks::InputEventKind::Closed, gks::InputEventKind::Failed),
    [](const TestParamInfo<gks::InputEventKind> &info) -> std::string {
        switch (info.param)
        {
        case gks::InputEventKind::Trigger: return "Trigger";
        case gks::InputEventKind::Break: return "Break";
        case gks::InputEventKind::Closed: return "Closed";
        case gks::InputEventKind::Failed: return "Failed";
        default: return "Unexpected";
        }
    });

TEST(TestGKS, initiallyClosed)
{
    ASSERT_EQ(GGKCL, getGksOpState());
}

TEST(TestGKS, opened)
{
    ASSERT_EQ(GERROR_NONE, gopengks(stderr, 0L));

    ASSERT_EQ(GGKOP, getGksOpState());

    ASSERT_EQ(GERROR_NONE, gclosegks());
}

TEST(TestGKS, openedAndClosed)
{
    ASSERT_EQ(GERROR_NONE, gopengks(stderr, 0L));

    gclosegks();

    ASSERT_EQ(GGKCL, getGksOpState());
}

TEST(TestGKS, errorFileMustBeNonNull)
{
    g_recordedErrors.clear();

    const Gint status = gopengks(nullptr, 0L);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_ERROR_FILE, GFN_OPEN_GKS));
    ASSERT_EQ(GGKCL, getGksOpState());
}

TEST(TestGKS, errorHandling)
{
    g_recordedErrors.clear();

    gerrorhand(GERROR_NOT_STATE_GKCL, GFN_OPEN_GKS, stderr);

    ASSERT_TRUE(expectError(GERROR_NOT_STATE_GKCL, GERROR_NOT_STATE_GKCL, GFN_OPEN_GKS));

    g_recordedErrors.clear();
}

TEST_F(TestGKSOpen, gksLevel)
{
    Glevel level{};

    const Gint status = ginqlevelgks(&level);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GLMA, level);
}

TEST_F(TestGKSOpen, availableWorkstationTypes)
{
    std::vector<Gwstype> expected{GWSTYPE_TEK4105, GWSTYPE_TEK4014,
        GWSTYPE_TEK4205, GWSTYPE_TEK4014_ENHANCED, GWSTYPE_TEK4010, GWSTYPE_HP2648A,
        GWSTYPE_HP2393A, GWSTYPE_HP2397A, GWSTYPE_HP2623A, GWSTYPE_HP2627A,
        GWSTYPE_AED512, GWSTYPE_AED512_SUPEROAM, GWSTYPE_AED767, GWSTYPE_AED1024,
        GWSTYPE_WY370, GWSTYPE_HPGL, GWSTYPE_HPGL_LOCATOR,
        GWSTYPE_CALCOMP81, GWSTYPE_CALCOMP1043GT, GWSTYPE_CALCOMP563, GWSTYPE_CALCOMP564,
        GWSTYPE_CALCOMP565, GWSTYPE_CALCOMP566, GWSTYPE_IBM7371, GWSTYPE_IBM7372,
        GWSTYPE_TEK4661, GWSTYPE_TEK4662, GWSTYPE_TEK4663, GWSTYPE_POSTSCRIPT,
        GWSTYPE_EPS, GWSTYPE_PDF, GWSTYPE_SVG,
#ifdef GKS_HAVE_SVG_PNG
        GWSTYPE_PNG,
#endif
        GWSTYPE_MX80, GWSTYPE_LA34, GWSTYPE_HP1350A, GWSTYPE_HP1351A,
        GWSTYPE_TEK4107, GWSTYPE_TEK4111, GWSTYPE_TEK4112, GWSTYPE_TEK4113,
        GWSTYPE_TEK4113_OPTION21, GWSTYPE_TEK4114, GWSTYPE_TEK4115,
        GWSTYPE_TEK4115_OPTION22, GWSTYPE_TEK4115_OPTION23, GWSTYPE_TEK4116,
        GWSTYPE_TEK4207, GWSTYPE_TEK4208,
        GWSTYPE_TEK4209, GWSTYPE_TEK4224, GWSTYPE_TEK4225, GWSTYPE_TEK4235,
        GWSTYPE_TEK4235_8PLANE, GWSTYPE_TEK4236, GWSTYPE_TEK4237,
        GWSTYPE_TEK4237_8PLANE, GWSTYPE_VT125, GWSTYPE_VT125_COLOR, GWSTYPE_VT240, GWSTYPE_VT241,
        GWSTYPE_VT330, GWSTYPE_VT340, GWSTYPE_GIGI, GWSTYPE_WHIZZARD1645,
        GWSTYPE_WHIZZARD1645_1280, GWSTYPE_WHIZZARD1645_TEK4014,
        GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED, GWSTYPE_GKSM_INPUT,
        GWSTYPE_GKSM_OUTPUT, GWSTYPE_WISS};
#ifdef GKS_HAVE_X11
    expected.push_back(GWSTYPE_X11);
#endif
#ifdef GKS_HAVE_WIN32
    expected.push_back(GWSTYPE_WIN32);
    expected.push_back(GWSTYPE_WMF);
#endif
#ifdef GKS_HAVE_DIRECT2D
    expected.push_back(GWSTYPE_DIRECT2D);
#endif
    expected.push_back(GWSTYPE_CGM_BINARY);
    expected.push_back(GWSTYPE_CGM_CLEAR_TEXT);
    expected.push_back(GWSTYPE_CGM_BINARY_INPUT);
    expected.push_back(GWSTYPE_CGM_CLEAR_TEXT_INPUT);
    expected.push_back(GWSTYPE_DXF_INPUT);
    expected.push_back(GWSTYPE_SVG_INPUT);
    expected.push_back(GWSTYPE_TEK4025);
    expected.push_back(GWSTYPE_TEK4027);
#ifdef GKS_OPENGL
    expected.push_back(GWSTYPE_OPENGL);
#endif
    std::vector<Gint> wsTypeValues(expected.size(), -1);
    Gintlist wsTypes{0, wsTypeValues.data()};
    Gint numAvailTypes = 0;

    const Gint status = ginqavailwstypes(static_cast<Gint>(wsTypeValues.size()),
        0, &wsTypes, &numAvailTypes);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(expected.size(), numAvailTypes);
    ASSERT_EQ(numAvailTypes, wsTypes.number);
    EXPECT_EQ(expected, std::vector<Gwstype>(wsTypes.integers,
        wsTypes.integers + wsTypes.number));
}

TEST_F(TestGKSOpen, direct2dWorkstationFollowsTheSelectedFeature)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_DIRECT2D, &category);

#ifdef GKS_HAVE_DIRECT2D
    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTIN, category);
#else
    EXPECT_TRUE(expectInquiryError(status, GERROR_WSTYPE_DOES_NOT_EXIST));
#endif
}

TEST_F(TestGKSOpen, registersTheTektronix4111Workstation)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_TEK4111, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestGKSOpen, reportsTheTektronix4111RasterAddressability)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4111, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1024, size.raster.x);
    EXPECT_EQ(768, size.raster.y);
}

TEST_F(TestGKSOpen, reportsTheTektronix4112RasterAddressability)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4112, &size));

    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_F(TestGKSOpen, reportsTheTektronix4112GraphicsSurfaceIndices)
{
    Gcofac facilities{};
    Gint predefined = 0;

    ASSERT_EQ(GERROR_NONE, ginqcolorfacil(GWSTYPE_TEK4112, 0, &predefined, &facilities));

    EXPECT_EQ(4, facilities.colors);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
}

TEST_F(TestGKSOpen, reportsSixteenTektronix4111ColorIndices)
{
    Gcofac facilities{};
    Gint predefined{};

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4111, 0, &predefined, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GCOLOR, facilities.coavail);
    EXPECT_EQ(16, facilities.colors);
}

TEST_F(TestGKSOpen, reportsTheTek4107RasterDimensions)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4107, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_F(TestGKSOpen, reportsTheTek4207RasterDimensions)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4207, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_F(TestGKSOpen, reportsTheTek4208RasterDimensions)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4208, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_F(TestGKSOpen, reportsTheTek4209RasterDimensions)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4209, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_F(TestGKSOpen, reportsTheTek4224RasterDimensions)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4224, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1024, size.raster.x);
    EXPECT_EQ(768, size.raster.y);
}

TEST_F(TestGKSOpen, reportsTheTek4225RasterDimensions)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4225, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1280, size.raster.x);
    EXPECT_EQ(1024, size.raster.y);
}

class TestWiss : public TestGKSOpen
{
protected:
    static constexpr Gint wissId = 29;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        ASSERT_EQ(GERROR_NONE, gopenws(wissId, nullptr, GWSTYPE_WISS));
    }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wissId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wissId));
        }
        TestGKSOpen::TearDown();
    }
};

TEST_F(TestWiss, reportsItsCategory)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_WISS, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GWISS, category);
}

TEST_F(TestWiss, rejectsASecondOpen)
{
    const Gint status = gopenws(wissId + 1, nullptr, GWSTYPE_WISS);

    EXPECT_TRUE(expectError(status, GERROR_WISS_ALREADY_OPEN, GFN_OPEN_WORKSTATION));
}

TEST_F(TestWiss, listsWissWhenActive)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wissId));
    Gint id = -1;
    Gintlist ids{0, &id};
    Gint count = 0;

    const Gint status = ginqactivews(1, 0, &ids, &count);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, count);
    EXPECT_EQ(wissId, id);
}

TEST_F(TestWiss, reopensAfterClose)
{
    ASSERT_EQ(GERROR_NONE, gclosews(wissId));

    const Gint status = gopenws(wissId, nullptr, GWSTYPE_WISS);

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_F(TestWiss, rejectsDisplayUpdate)
{
    const Gint status = gupdatews(wissId, GPERFORM);

    EXPECT_TRUE(expectError(status, GERROR_WS_IS_WISS, GFN_UPDATE_WORKSTATION));
}

TEST_F(TestWiss, rejectsDisplayStateInquiry)
{
    Gwsdus state{};

    const Gint status = ginqwsdeferupdatest(wissId, &state);

    EXPECT_EQ(GERROR_WS_IS_WISS, status);
}

TEST_F(TestWiss, rejectsLineRepresentationInquiry)
{
    Glnbundl bundle{};

    const Gint status = ginqlinerep(wissId, 1, GSET, &bundle);

    EXPECT_EQ(GERROR_WS_IS_WISS, status);
}

TEST_F(TestWiss, rejectsTextExtentOnWiss)
{
    Gpoint position{};
    Gextent extent{};

    const Gint status = ginqtextextent(wissId, &position, "Text", &extent);

    EXPECT_EQ(GERROR_WS_NOT_OUTPUT_OUTIN, status);
}

TEST_F(TestWiss, retainsSegmentAfterDeactivation)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wissId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(42));
    Gpoint line[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(line), line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wissId));
    Gint id = -1;
    Gintlist ids{0, &id};
    Gint count = 0;

    const Gint result = ginqsegnamesws(wissId, 1, 0, &ids, &count);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1, count);
    EXPECT_EQ(42, id);
}

TEST_F(TestGKSOpen, numberOfNormalizationTransforms)
{
    Gint numTransforms{-1};

    const Gint status = ginqmaxntrannum(&numTransforms);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(10, numTransforms);
}

TEST_F(TestGKSOpen, normalizationTransformZeroIsIdentity)
{
    Gtran transform{};

    const Gint status = ginqntran(0, &transform);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0.0f, transform.w.xmin);
    ASSERT_EQ(1.0f, transform.w.xmax);
    ASSERT_EQ(0.0f, transform.w.ymin);
    ASSERT_EQ(1.0f, transform.w.ymax);
    ASSERT_EQ(0.0f, transform.v.xmin);
    ASSERT_EQ(1.0f, transform.v.xmax);
    ASSERT_EQ(0.0f, transform.v.ymin);
    ASSERT_EQ(1.0f, transform.v.ymax);
}

TEST_F(TestGKSOpen, setViewport)
{
    const Gint tranId = 1;
    const Gfloat xmin{0.2f};
    const Gfloat xmax{0.5f};
    const Gfloat ymin{0.4f};
    const Gfloat ymax{0.6f};
    Glimit viewport{xmin, xmax, ymin, ymax};

    const Gint status = gsetviewport(tranId, &viewport);

    ASSERT_EQ(GERROR_NONE, status);
    Gtran transform{};
    ginqntran(tranId, &transform);
    ASSERT_EQ(xmin, transform.v.xmin);
    ASSERT_EQ(xmax, transform.v.xmax);
    ASSERT_EQ(ymin, transform.v.ymin);
    ASSERT_EQ(ymax, transform.v.ymax);
}

TEST_F(TestGKSOpen, setWindow)
{
    const Gint tranId = 1;
    const Gfloat xmin{0.2f};
    const Gfloat xmax{0.5f};
    const Gfloat ymin{0.4f};
    const Gfloat ymax{0.6f};
    Glimit window{xmin, xmax, ymin, ymax};

    const Gint status = gsetwindow(tranId, &window);

    ASSERT_EQ(GERROR_NONE, status);
    Gtran transform{};
    ginqntran(tranId, &transform);
    ASSERT_EQ(xmin, transform.w.xmin);
    ASSERT_EQ(xmax, transform.w.xmax);
    ASSERT_EQ(ymin, transform.w.ymin);
    ASSERT_EQ(ymax, transform.w.ymax);
}

TEST_F(TestGKSOpen, maximumWorkstationNumbers)
{
    Gwsmax value{};

    const Gint status = ginqwsmaxnum(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(8, value.open);
    ASSERT_EQ(8, value.active);
    ASSERT_EQ(8, value.assoc);
}

TEST_F(TestGKSOpen, initialClippingIndicator)
{
    Gcliprect clipping{};

    const Gint status = ginqclip(&clipping);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GCLIP, clipping.ind);
    ASSERT_EQ(0.0f, clipping.rec.xmin);
    ASSERT_EQ(1.0f, clipping.rec.xmax);
    ASSERT_EQ(0.0f, clipping.rec.ymin);
    ASSERT_EQ(1.0f, clipping.rec.ymax);
}

TEST_F(TestGKSOpen, initialSetOfOpenWorkstationsIsEmpty)
{
    const Gint numBuffIds = 10;
    Gint ids[numBuffIds]{};
    Gintlist idList{numBuffIds, ids};
    Gint numIds{-1};

    const int status = ginqopenws(numBuffIds, 0, &idList, &numIds);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0, numIds);
}

namespace
{

class TestWorkstationDescTable : public TestGKSOpen
{
public:
    ~TestWorkstationDescTable() override = default;

protected:
    Gwstype wsType{GWSTYPE_TEK4105};
};

}

TEST_F(TestWorkstationDescTable, reportsTheTek4105RasterClassification)
{
    Gwsclass classification{};

    const Gint result = ginqwsclass(wsType, &classification);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GRASTER, classification);
}

TEST_F(TestWorkstationDescTable, reportsAllSixLogicalInputClasses)
{
    Gnumdev count{};

    const Gint status = ginqnumavailinput(wsType, &count);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{1, 1, 1, 1, 1, 1}),
        (std::vector<Gint>{count.locator, count.stroke, count.valuator,
            count.choice, count.pick, count.string}));
}

TEST_F(TestWorkstationDescTable, reportsDefaultStrokeBufferCapacity)
{
    Gdefstroke data{};

    const Gint status = ginqdefstroke(wsType, 1, &data);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_GE(data.maxPoints, 64);
}

TEST_F(TestWorkstationDescTable, reportsDefaultStringBufferCapacity)
{
    Gdefstring data{};

    const Gint status = ginqdefstring(wsType, 1, &data);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_GE(data.maxCharacters, 72);
}

TEST_F(TestWiss, rejectsLogicalInputCountInquiry)
{
    Gnumdev count{};

    const Gint status = ginqnumavailinput(GWSTYPE_WISS, &count);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

TEST_F(TestWorkstationDescTable, reportsTheCurrentOutputCategory)
{
    Gwscat category{};

    const Gint result = ginqwscategory(wsType, &category);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestWorkstationDescTable, enumeratesNormalizationNumbersIncludingZero)
{
    Gint numbers[11]{};
    Gintlist transformations{0, numbers};
    Gint count = 0;

    const Gint result = ginqntrannum(numOf(numbers), 0, &transformations, &count);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(numOf(numbers), count);
    ASSERT_EQ(count, transformations.number);
    for (Gint index = 0; index < count; ++index)
    {
        EXPECT_EQ(index, numbers[index]);
    }
}

TEST_F(TestWorkstationDescTable, advertisesTheCircularArcGdp)
{
    Gintlist identifiers{};

    const Gint result = ginqavailgdp(wsType, &identifiers);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_GT(identifiers.number, 0);
    EXPECT_NE(identifiers.integers + identifiers.number,
        std::find(identifiers.integers, identifiers.integers + identifiers.number, GGDP_ARC));
}

TEST_F(TestWorkstationDescTable, reportsPolylineAttributesForTheCircularArc)
{
    Ggdpfac facility{};

    ASSERT_EQ(GERROR_NONE, ginqgdp(wsType, GGDP_ARC, &facility));

    ASSERT_EQ(1, facility.attributes.number);
    EXPECT_EQ(GGDP_POLYLINE_ATTRIBUTES, facility.attributes.integers[0]);
}

TEST_F(TestWorkstationDescTable, rejectsUnknownGdpInquiry)
{
    Ggdpfac facility{};

    const Gint result = ginqgdp(wsType, 999, &facility);

    EXPECT_EQ(GERROR_WSTYPE_INVALID_GDP, result);
    EXPECT_TRUE(g_recordedErrors.empty());
}

TEST_F(TestWorkstationDescTable, rejectsStateMutationInsideTheErrorHandler)
{
    Gint mutation = GERROR_NONE;
    g_errorObserver = [&] { mutation = gsetlinewidth(2.0f); };

    const Gint result = gescape(0, nullptr, 0, nullptr, nullptr);

    g_errorObserver = {};

    ASSERT_TRUE(expectError(result, GERROR_INVALID_ESCAPE_ID, GFN_ESCAPE));
    EXPECT_EQ(GERROR_IN_ERROR_HANDLER, mutation);
}

TEST_F(TestWorkstationDescTable, rejectsEscapeIdentifierZero)
{
    const Gint result = gescape(0, nullptr, 0, nullptr, nullptr);

    EXPECT_TRUE(expectError(result, GERROR_INVALID_ESCAPE_ID, GFN_ESCAPE));
}

TEST_F(TestWorkstationDescTable, colorFacilities)
{
    Gcofac facil{};
    Gint buffSize{};
    Gint numColors{};

    const Gint status = ginqcolorfacil(wsType, buffSize, &numColors, &facil);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(8, numColors);
    ASSERT_EQ(8, facil.colors);
    ASSERT_EQ(GCOLOR, facil.coavail);
    ASSERT_EQ(8, facil.predefined);
}

TEST_F(TestWorkstationDescTable, displaySpaceSize)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(wsType, &size);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GDC_OTHER, size.units);
    ASSERT_EQ(480, size.raster.x);
    ASSERT_EQ(360, size.raster.y);
}

TEST_F(TestWorkstationDescTable, limitsCopiedHatchesToBufferSize)
{
    Gflinter interiorStyles[4]{};
    Gint hatchStyles[3]{0, 0, 0};
    Gflfac facil{0, interiorStyles, hatchStyles, 0};
    Gint numAvailHatches{};

    const Gint status = ginqfillfacil(wsType, 2, &numAvailHatches, &facil);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(12, numAvailHatches);
    EXPECT_EQ(-1, hatchStyles[0]);
    EXPECT_EQ(-2, hatchStyles[1]);
    EXPECT_EQ(0, hatchStyles[2]);
}

TEST_F(TestWorkstationDescTable, lineFacilities)
{
    Gint lineTypes[10]{};
    Gint numLineTypes{};
    Glnfac facil{};
    facil.types.number = numOf(lineTypes);
    facil.types.integers = lineTypes;

    const Gint status = ginqlinefacil(wsType, numOf(lineTypes), &numLineTypes, &facil);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_GE(numLineTypes, 1);
    ASSERT_NE(std::end(lineTypes), std::find(std::begin(lineTypes), std::end(lineTypes), GLN_SOLID));
    ASSERT_EQ(1, facil.widths);
    ASSERT_EQ(1.0f, facil.nom_width);
    ASSERT_EQ(1.0f, facil.min_width);
    ASSERT_EQ(1.0f, facil.max_width);
}

TEST_F(TestWorkstationDescTable, reportsTheTek4105MarkerTypes)
{
    constexpr Gint expected[]{GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS,
        GMK_TEK_SMALL_PLUS, GMK_TEK_SQUARE, GMK_TEK_DOTTED_DIAMOND, GMK_TEK_SQUARE_DOT,
        GMK_TEK_HATCHED_DIAMOND, GMK_TEK_INVERSE_PLUS};
    Gint markerTypes[std::size(expected)]{};
    Gint numMarkerTypes{};
    Gmkfac facilities{};
    facilities.types = {numOf(markerTypes), markerTypes};

    const Gint status = ginqmarkerfacil(wsType, numOf(markerTypes), &numMarkerTypes, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(numOf(expected), numMarkerTypes);
    EXPECT_EQ(std::vector<Gint>(std::begin(expected), std::end(expected)),
        std::vector<Gint>(std::begin(markerTypes), std::end(markerTypes)));
}

TEST_F(TestWorkstationDescTable, reportsContinuousMarkerSizes)
{
    Gint numMarkerTypes{};
    Gmkfac facilities{};

    const Gint status = ginqmarkerfacil(wsType, 0, &numMarkerTypes, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0, facilities.sizes);
}

TEST_F(TestWorkstationDescTable, textFacilities)
{
    Gtxfp fontPrec[10]{};
    Gint buffSize{numOf(fontPrec)};
    Gint numFontPrec{};
    Gtxfac facil{};
    facil.fp_list = fontPrec;

    const Gint status = ginqtextfacil(wsType, buffSize, &numFontPrec, &facil);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_GE(numFontPrec, 12);
    ASSERT_EQ(buffSize, facil.fps);
    EXPECT_EQ(-51, fontPrec[9].font);
    EXPECT_EQ(GP_STROKE, fontPrec[9].prec);
}

TEST_F(TestWorkstationDescTable, inquiresTheFifthPredefinedLineBundle)
{
    Glnbundl bundle{};

    const Gint status = ginqpredlinerep(wsType, 5, &bundle);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GLN_SOLID, bundle.type);
    EXPECT_FLOAT_EQ(1, bundle.width);
    EXPECT_EQ(1, bundle.color);
}

TEST_F(TestWorkstationDescTable, inquiresTheFifthPredefinedMarkerBundle)
{
    Gmkbundl bundle{};

    const Gint status = ginqpredmarkerrep(wsType, 5, &bundle);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GMK_DIAGONAL_CROSS, bundle.type);
}

TEST_F(TestWorkstationDescTable, inquiresTheSecondPredefinedTextBundle)
{
    Gtxbundl bundle{};

    const Gint status = ginqpredtextrep(wsType, 2, &bundle);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(2, bundle.fp.font);
}

TEST_F(TestWorkstationDescTable, inquiresTheSecondPredefinedFillBundle)
{
    Gflbundl bundle{};

    const Gint status = ginqpredfillrep(wsType, 2, &bundle);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GSOLID, bundle.interior);
}

TEST_F(TestWorkstationDescTable, inquiresAnInitialPaletteEntry)
{
    Gcobundl color{};

    const Gint status = ginqpredcolorrep(wsType, 2, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(1, color.red);
    EXPECT_FLOAT_EQ(0, color.green);
    EXPECT_FLOAT_EQ(0, color.blue);
}

TEST_F(TestWorkstationDescTable, rejectsALineBundleThatIsNotPredefined)
{
    Glnbundl bundle{};

    const Gint status = ginqpredlinerep(wsType, 6, &bundle);

    EXPECT_TRUE(expectInquiryError(status, GERROR_LINE_REP_NOT_PREDEFINED));
}

TEST_F(TestWorkstationDescTable, reportsPredefinedPatternOnHp2648a)
{
    Gptbundl pattern{};

    const Gint result = ginqpredpatrep(GWSTYPE_HP2648A, 1, 0, &pattern);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(8u, pattern.dimensions.x_dim);
    EXPECT_EQ(8u, pattern.dimensions.y_dim);
}

struct TekPatternInquiryCase
{
    Gwstype workstation;
    Gint index;
    GError error;
};

void PrintTo(const TekPatternInquiryCase &sample, std::ostream *output)
{
    *output << "workstation " << sample.workstation
        << ", pattern " << sample.index << ", expected error " << sample.error;
}

class TestTekPredefinedPatternInquiry : public TestWorkstationDescTable,
    public testing::WithParamInterface<TekPatternInquiryCase>
{
};

TEST_P(TestTekPredefinedPatternInquiry, classifiesThePatternIndex)
{
    const TekPatternInquiryCase &sample = GetParam();
    Gptbundl pattern{};

    const Gint status = ginqpredpatrep(sample.workstation, sample.index, 0, &pattern);

    EXPECT_EQ(sample.error, status);
}

static std::vector<TekPatternInquiryCase> tekPatternInquiryCases()
{
    std::vector<TekPatternInquiryCase> cases;
    for (Gwstype workstation : {GWSTYPE_TEK4105, GWSTYPE_TEK4107,
            GWSTYPE_TEK4205, GWSTYPE_TEK4207, GWSTYPE_TEK4208, GWSTYPE_TEK4209,
            GWSTYPE_TEK4224, GWSTYPE_TEK4225, GWSTYPE_TEK4235, GWSTYPE_TEK4235_8PLANE,
            GWSTYPE_TEK4236, GWSTYPE_TEK4237, GWSTYPE_TEK4237_8PLANE})
    {
        cases.push_back({workstation, 0, GERROR_INVALID_PATTERN_INDEX});
        for (Gint index : {1, 16, 50, 174})
        {
            cases.push_back({workstation, index, GERROR_PATTERN_NOT_SUPPORTED});
        }
        for (Gint index : {17, 49, 175})
        {
            cases.push_back({workstation, index, GERROR_PATTERN_REP_NOT_PREDEFINED});
        }
    }
    return cases;
}

INSTANTIATE_TEST_SUITE_P(ColorTerminals, TestTekPredefinedPatternInquiry,
    testing::ValuesIn(tekPatternInquiryCases()),
    [](const testing::TestParamInfo<TekPatternInquiryCase> &info)
    {
        const char *model = info.param.workstation == GWSTYPE_TEK4105 ? "Tek4105"
            : info.param.workstation == GWSTYPE_TEK4107 ? "Tek4107"
            : info.param.workstation == GWSTYPE_TEK4207 ? "Tek4207"
            : info.param.workstation == GWSTYPE_TEK4208 ? "Tek4208"
            : info.param.workstation == GWSTYPE_TEK4209 ? "Tek4209"
            : info.param.workstation == GWSTYPE_TEK4224 ? "Tek4224"
            : info.param.workstation == GWSTYPE_TEK4225 ? "Tek4225"
            : info.param.workstation == GWSTYPE_TEK4235 ? "Tek4235"
            : info.param.workstation == GWSTYPE_TEK4235_8PLANE ? "Tek4235EightPlane"
            : info.param.workstation == GWSTYPE_TEK4236 ? "Tek4236"
            : info.param.workstation == GWSTYPE_TEK4237 ? "Tek4237"
            : info.param.workstation == GWSTYPE_TEK4237_8PLANE ? "Tek4237EightPlane"
            : "Tek4205";
        return model + std::string{"_"} + std::to_string(info.param.index);
    });

TEST_F(TestWorkstationDescTable, workstationStateTableLengths)
{
    Gwstables tables{-1, -1, -1, -1, -1, -1};

    const Gint status = ginqmaxwssttables(wsType, &tables);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(20, tables.line);
    ASSERT_EQ(20, tables.mark);
    ASSERT_EQ(20, tables.text);
    ASSERT_EQ(20, tables.fill);
    ASSERT_EQ(256, tables.pat);
    ASSERT_EQ(8, tables.color);
}

namespace
{

class TestWorkstationDescTableError : public TestGKSOpen
{
public:
    ~TestWorkstationDescTableError() override = default;

protected:
    Gwstype badWsType{-1};
};

} // namespace

#if !defined(GKS_HAVE_X11) || !defined(GKS_HAVE_WIN32)
namespace
{
#ifdef GKS_HAVE_X11
constexpr Gwstype unavailableWsType = GWSTYPE_WIN32;
#else
constexpr Gwstype unavailableWsType = GWSTYPE_X11;
#endif
}

TEST_F(TestGKSOpen, unavailableWorkstationTypeHasNoDisplayFacilities)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(unavailableWsType, &size);

    EXPECT_TRUE(expectInquiryError(status, GERROR_WSTYPE_DOES_NOT_EXIST));
}

TEST_F(TestGKSOpen, unavailableWorkstationTypeCannotOpen)
{
    const Gint status = gopenws(17, nullptr, unavailableWsType);

    EXPECT_TRUE(expectError(status, GERROR_WSTYPE_DOES_NOT_EXIST, GFN_OPEN_WORKSTATION));
}
#endif

TEST_F(TestGKSOpen, unknownPositiveWorkstationTypeIsInvalid)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(1000, &size);

    EXPECT_TRUE(expectInquiryError(status, GERROR_INVALID_WSTYPE));
}

TEST_F(TestGKSOpen, defaultsToUnitLineWidthScaleFactor)
{
    Gfloat width = 0.0f;

    const Gint status = ginqlinewidth(&width);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(1.0f, width);
}

TEST_F(TestWorkstationDescTableError, colorFacilities)
{
    Gcofac facil{};
    Gint buffSize{};
    Gint numColors{};

    const Gint status = ginqcolorfacil(badWsType, buffSize, &numColors, &facil);

    ASSERT_TRUE(expectInquiryError(status, GERROR_INVALID_WSTYPE));
}

TEST_F(TestWorkstationDescTableError, displaySpaceSize)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(badWsType, &size);

    ASSERT_TRUE(expectInquiryError(status, GERROR_INVALID_WSTYPE));
}

TEST_F(TestWorkstationDescTableError, fillAreaFacilities)
{
    Gflinter interiorStyles[4]{};
    Gint hatchStyles[10]{};
    Gflfac facil{};
    facil.interiors = interiorStyles;
    facil.hatches = hatchStyles;
    Gint numAvailHatches{};

    const Gint status = ginqfillfacil(badWsType, numOf(hatchStyles), &numAvailHatches, &facil);

    ASSERT_TRUE(expectInquiryError(status, GERROR_INVALID_WSTYPE));
}

TEST_F(TestWorkstationDescTableError, lineFacilities)
{
    Gint lineTypes[10]{};
    Gint numLineTypes{};
    Glnfac value{};

    const Gint status = ginqlinefacil(badWsType, numOf(lineTypes), &numLineTypes, &value);

    ASSERT_TRUE(expectInquiryError(status, GERROR_INVALID_WSTYPE));
}

TEST_F(TestWorkstationDescTableError, markerFacilities)
{
    Gint markerTypes[10]{};
    Gint numMarkerTypes{};
    Gmkfac value{};

    const Gint status = ginqmarkerfacil(badWsType, numOf(markerTypes), &numMarkerTypes, &value);

    ASSERT_TRUE(expectInquiryError(status, GERROR_INVALID_WSTYPE));
}

TEST_F(TestWorkstationDescTableError, textFacilities)
{
    Gtxfp fontPrec[10]{};
    Gint buffSize{numOf(fontPrec)};
    Gint numFontPrec{};
    Gtxfac facil{};
    facil.fp_list = fontPrec;

    const Gint status = ginqtextfacil(badWsType, buffSize, &numFontPrec, &facil);

    ASSERT_TRUE(expectInquiryError(status, GERROR_INVALID_WSTYPE));
}

TEST_F(TestWorkstationDescTableError, workstationStateTableLengths)
{
    Gwstables tables{-1, -1, -1, -1, -1, -1};

    const Gint status = ginqmaxwssttables(badWsType, &tables);

    ASSERT_TRUE(expectInquiryError(status, GERROR_INVALID_WSTYPE));
}

TEST_F(TestGKSOpen, setClippingIndicator)
{
    const Gint status = gsetclip(GNOCLIP);

    ASSERT_EQ(GERROR_NONE, status);
    Gcliprect clipping{};
    ASSERT_EQ(GERROR_NONE, ginqclip(&clipping));
    ASSERT_EQ(GNOCLIP, clipping.ind);
}

TEST_F(TestWSOpen, operatingStateIsGSOP)
{
    ASSERT_EQ(GWSOP, getGksOpState());
}

TEST_F(TestWSOpen, afterActivateWorkstationStateIsGWSAC)
{
    gactivatews(wsId);

    ASSERT_EQ(GWSAC, getGksOpState());

    gdeactivatews(wsId);
}

TEST_F(TestWSOpen, deactivatelastactivatedworkstationstateisGWSOP)
{
    gactivatews(wsId);
    gdeactivatews(wsId);

    ASSERT_EQ(GWSOP, getGksOpState());
}

TEST_F(TestWSOpen, clearworkstation)
{
    gactivatews(wsId);

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    gdeactivatews(wsId);
}

TEST_F(TestWSOpen, initialWorkstationTransformUsesFullDeviceViewport)
{
    Gwsti transform{};

    const Gint status = ginqwstran(wsId, &transform);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GNOTPENDING, transform.wstus);
    ASSERT_EQ(0.0f, transform.request.v.xmin);
    ASSERT_EQ(479.0f, transform.request.v.xmax);
    ASSERT_EQ(0.0f, transform.request.v.ymin);
    ASSERT_EQ(359.0f, transform.request.v.ymax);
    ASSERT_EQ(0.0f, transform.request.w.xmin);
    ASSERT_EQ(1.0f, transform.request.w.xmax);
    ASSERT_EQ(0.0f, transform.request.w.ymin);
    ASSERT_EQ(1.0f, transform.request.w.ymax);
    ASSERT_EQ(0.0f, transform.current.v.xmin);
    ASSERT_EQ(479.0f, transform.current.v.xmax);
    ASSERT_EQ(0.0f, transform.current.v.ymin);
    ASSERT_EQ(359.0f, transform.current.v.ymax);
    ASSERT_EQ(0.0f, transform.current.w.xmin);
    ASSERT_EQ(1.0f, transform.current.w.xmax);
    ASSERT_EQ(0.0f, transform.current.w.ymin);
    ASSERT_EQ(1.0f, transform.current.w.ymax);
}

TEST_F(TestWSOpen, connectionIdAndType)
{
    Gint numCt{};
    Gwsct ct{};

    const Gint status = ginqwsconntype(wsId, 1, &numCt, &ct);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, numCt);
    ASSERT_EQ(connId, ct.conn);
    ASSERT_EQ(wsType, ct.type);
}

TEST_F(TestWSOpen, updateWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
}

TEST_F(TestWSOpen, setWorkstationViewport)
{
    const Gfloat xmin = 0.2f;
    const Gfloat xmax = 0.4f;
    const Gfloat ymin = 0.3f;
    const Gfloat ymax = 0.5f;
    Glimit viewport{xmin, xmax, ymin, ymax};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    Gwsti transform{};
    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));
    ASSERT_EQ(GNOTPENDING, transform.wstus);
    ASSERT_EQ(xmin, transform.current.v.xmin);
    ASSERT_EQ(xmax, transform.current.v.xmax);
    ASSERT_EQ(ymin, transform.current.v.ymin);
    ASSERT_EQ(ymax, transform.current.v.ymax);
}

TEST_F(TestWSOpen, setWorkstationWindow)
{
    const Gfloat xmin = 0.2f;
    const Gfloat xmax = 0.4f;
    const Gfloat ymin = 0.3f;
    const Gfloat ymax = 0.5f;
    Glimit window{xmin, xmax, ymin, ymax};

    const Gint status = gsetwswindow(wsId, &window);

    ASSERT_EQ(GERROR_NONE, status);
    Gwsti transform{};
    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));
    ASSERT_EQ(GNOTPENDING, transform.wstus);
    ASSERT_EQ(xmin, transform.current.w.xmin);
    ASSERT_EQ(xmax, transform.current.w.xmax);
    ASSERT_EQ(ymin, transform.current.w.ymin);
    ASSERT_EQ(ymax, transform.current.w.ymax);
}

TEST_F(TestWSOpen, textExtentReportsUnsupportedRealization)
{
    Gpoint pos{0.1f, 0.1f};
    Gextent value{};

    const Gint status = ginqtextextent(wsId, &pos, "Hello, World!", &value);

    EXPECT_TRUE(expectInquiryError(status, GERROR_FONT_PREC_NOT_SUPPORTED));
}

TEST(TestWorkstation, closeLastWorkstationEntersGGKOPState)
{
    ASSERT_EQ(GERROR_NONE, gopengks(stderr, 0L));
    Gint wsId{0};
    const Gchar *connId{"tek4105"};
    Gint wsType{GWSTYPE_TEK4105};
    ASSERT_EQ(GERROR_NONE, openStubWorkstation(wsId, connId, wsType));
    ASSERT_EQ(GWSOP, getGksOpState());

    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GGKOP, getGksOpState());

    gclosegks();
}

namespace
{

class TestOpenWorkstationError : public TestGKSOpen
{
public:
    ~TestOpenWorkstationError() override = default;

protected:
    void TearDown() override;

    Gint wsId{};
    const Gchar *connId{"tek4105"};
    Gwstype wsType{GWSTYPE_TEK4105};
};

void TestOpenWorkstationError::TearDown()
{
    ASSERT_EQ(GGKOP, getGksOpState());

    TestGKSOpen::TearDown();
}

} // namespace

TEST_F(TestOpenWorkstationError, workstationIdNegative)
{
    wsId = -1;

    const Gint status = openStubWorkstation(wsId, connId, wsType);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_WSID, GFN_OPEN_WORKSTATION));
}

TEST_F(TestOpenWorkstationError, openLimitExceeded)
{
    Gwsmax limits{};
    ASSERT_EQ(GERROR_NONE, ginqwsmaxnum(&limits));
    for (Gint id = 0; id < limits.open; ++id)
    {
        ASSERT_EQ(GERROR_NONE, openStubWorkstation(id, connId, wsType));
    }

    const Gint status = openStubWorkstation(limits.open, connId, wsType);

    EXPECT_TRUE(expectError(status, GERROR_MAX_OPEN_WS_EXCEEDED, GFN_OPEN_WORKSTATION));

    for (Gint id = 0; id < limits.open; ++id)
    {
        EXPECT_EQ(GERROR_NONE, gclosews(id));
    }
}

TEST_F(TestOpenWorkstationError, invalidWorkstationType)
{
    wsType = -1;

    const Gint status = openStubWorkstation(wsId, connId, wsType);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_WSTYPE, GFN_OPEN_WORKSTATION));
}

TEST_F(TestOpenWorkstationError, workstationAlreadyOpen)
{
    openStubWorkstation(wsId, connId, wsType);
    ASSERT_EQ(GWSOP, getGksOpState());

    const Gint status = openStubWorkstation(wsId, connId, wsType);

    ASSERT_TRUE(expectError(status, GERROR_WS_IS_OPEN, GFN_OPEN_WORKSTATION));

    gclosews(wsId);
}

namespace
{

class TestCloseWorkstationError : public TestWSOpen
{
public:
    ~TestCloseWorkstationError() override = default;

protected:
    void SetUp() override;
    void TearDown() override;
};

void TestCloseWorkstationError::SetUp()
{
    TestWSOpen::SetUp();

    ASSERT_EQ(GWSOP, getGksOpState());
    ASSERT_TRUE(g_recordedErrors.empty());
}

void TestCloseWorkstationError::TearDown()
{
    ASSERT_EQ(GWSOP, getGksOpState());

    TestWSOpen::TearDown();
}

} // namespace

TEST_F(TestCloseWorkstationError, workstationIdNegative)
{
    Gint badWsId{-1};

    const Gint status = gclosews(badWsId);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_WSID, GFN_CLOSE_WORKSTATION));
}

TEST_F(TestCloseWorkstationError, unknownWorkstationId)
{
    Gint badWsId{17};

    const Gint status = gclosews(badWsId);

    ASSERT_TRUE(expectError(status, GERROR_WS_NOT_OPEN, GFN_CLOSE_WORKSTATION));
}

TEST_F(TestCloseWorkstationError, workstationIsActive)
{
    gactivatews(wsId);

    const Gint status = gclosews(wsId);

    ASSERT_TRUE(expectError(status, GERROR_WS_IS_ACTIVE, GFN_CLOSE_WORKSTATION));

    gdeactivatews(wsId);
}

namespace
{

class TestActivateWorkstationError : public TestWSOpen
{
public:
    ~TestActivateWorkstationError() override = default;

protected:
    void SetUp() override;
    void TearDown() override;
};

void TestActivateWorkstationError::SetUp()
{
    TestWSOpen::SetUp();

    ASSERT_EQ(GWSOP, getGksOpState());
    ASSERT_TRUE(g_recordedErrors.empty());
}

void TestActivateWorkstationError::TearDown()
{
    ASSERT_EQ(GWSOP, getGksOpState());

    TestWSOpen::TearDown();
}

} // namespace

TEST_F(TestActivateWorkstationError, workstationIdNegative)
{
    Gint badWsId{-1};

    const Gint status = gactivatews(badWsId);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_WSID, GFN_ACTIVATE_WORKSTATION));
}

TEST_F(TestActivateWorkstationError, unknownWorkstationId)
{
    const Gint maxOpenWorkstations{1};
    const Gint badWsId{maxOpenWorkstations};

    const Gint status = gactivatews(badWsId);

    ASSERT_TRUE(expectError(status, GERROR_WS_NOT_OPEN, GFN_ACTIVATE_WORKSTATION));
}

TEST_F(TestActivateWorkstationError, workstationIsActive)
{
    gactivatews(wsId);

    const Gint status = gactivatews(wsId);

    ASSERT_TRUE(expectError(status, GERROR_WS_IS_ACTIVE, GFN_ACTIVATE_WORKSTATION));

    gdeactivatews(wsId);
}

namespace
{

class TestDeactivateWorkstationError : public TestWSOpen
{
public:
    ~TestDeactivateWorkstationError() override = default;

protected:
    void SetUp() override;
    void TearDown() override;
};

void TestDeactivateWorkstationError::SetUp()
{
    TestWSOpen::SetUp();

    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GWSAC, getGksOpState());
    ASSERT_TRUE(g_recordedErrors.empty());
}

void TestDeactivateWorkstationError::TearDown()
{
    ASSERT_EQ(GWSAC, getGksOpState());
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));

    TestWSOpen::TearDown();
}

} // namespace

TEST_F(TestDeactivateWorkstationError, workstationIdNegative)
{
    Gint badWsId{-1};

    const Gint status = gdeactivatews(badWsId);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_WSID, GFN_DEACTIVATE_WORKSTATION));
    ASSERT_EQ(GWSAC, getGksOpState());
}

TEST_F(TestDeactivateWorkstationError, unknownWorkstationId)
{
    Gint badWsId{17};

    const Gint status = gdeactivatews(badWsId);

    ASSERT_TRUE(expectError(status, GERROR_WS_NOT_ACTIVE, GFN_DEACTIVATE_WORKSTATION));
}

TEST_F(TestDeactivateWorkstationError, workstationNotActivated)
{
    constexpr Gint inactiveId = 17;
    ASSERT_EQ(GERROR_NONE, openStubWorkstation(inactiveId, "inactive", GWSTYPE_TEK4205));

    const Gint status = gdeactivatews(inactiveId);

    EXPECT_TRUE(expectError(status, GERROR_WS_NOT_ACTIVE, GFN_DEACTIVATE_WORKSTATION));

    EXPECT_EQ(GERROR_NONE, gclosews(inactiveId));
}

namespace
{

class TestClearWorkstationError : public TestWSOpen
{
public:
    ~TestClearWorkstationError() override = default;

protected:
    void SetUp() override;
};

void TestClearWorkstationError::SetUp()
{
    TestWSOpen::SetUp();

    ASSERT_EQ(GWSOP, getGksOpState());
    ASSERT_TRUE(g_recordedErrors.empty());
}

} // namespace

TEST_F(TestClearWorkstationError, workstationIdNegative)
{
    Gint badWsId{-1};

    const Gint status = gclearws(badWsId, GALWAYS);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_WSID, GFN_CLEAR_WORKSTATION));
}

TEST_F(TestClearWorkstationError, unknownWorkstationId)
{
    Gint badWsId{17};

    const Gint status = gclearws(badWsId, GALWAYS);

    ASSERT_TRUE(expectError(status, GERROR_WS_NOT_OPEN, GFN_CLEAR_WORKSTATION));
}

TEST_F(TestClearWorkstationError, clearsAnOpenInactiveWorkstation)
{
    constexpr Gint inactiveId = 17;
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, openStubWorkstation(inactiveId, "inactive", GWSTYPE_TEK4205));

    const Gint status = gclearws(inactiveId, GALWAYS);

    EXPECT_EQ(GERROR_NONE, status);

    EXPECT_EQ(GERROR_NONE, gclosews(inactiveId));
    EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
}

namespace
{

class TestUpdateWorkstationError : public TestWSOpen
{
public:
    ~TestUpdateWorkstationError() override = default;

protected:
    void SetUp() override;
};

void TestUpdateWorkstationError::SetUp()
{
    TestWSOpen::SetUp();

    ASSERT_EQ(GWSOP, getGksOpState());
    ASSERT_TRUE(g_recordedErrors.empty());
}

} // namespace

TEST_F(TestUpdateWorkstationError, workstationIdNegative)
{
    Gint badWsId{-1};

    const Gint status = gupdatews(badWsId, GPERFORM);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_WSID, GFN_UPDATE_WORKSTATION));
}

TEST_F(TestUpdateWorkstationError, unknownWorkstationId)
{
    Gint badWsId{17};

    const Gint status = gupdatews(badWsId, GPERFORM);

    ASSERT_TRUE(expectError(status, GERROR_WS_NOT_OPEN, GFN_UPDATE_WORKSTATION));
}

TEST_F(TestUpdateWorkstationError, rejectsAnIdClosedWhileAnotherRemainsOpen)
{
    constexpr Gint closedId = 17;
    ASSERT_EQ(GERROR_NONE, openStubWorkstation(closedId, "secondary", GWSTYPE_TEK4205));
    ASSERT_EQ(GERROR_NONE, gclosews(closedId));

    const Gint status = gupdatews(closedId, GPERFORM);

    EXPECT_TRUE(expectError(status, GERROR_WS_NOT_OPEN, GFN_UPDATE_WORKSTATION));
}

namespace
{

class TestOutputPrimitives : public TestWSOpen
{
public:
    ~TestOutputPrimitives() override = default;

protected:
    void SetUp() override;
    void TearDown() override;
};

void TestOutputPrimitives::SetUp()
{
    TestWSOpen::SetUp();

    EXPECT_EQ(GERROR_NONE, gactivatews(wsId));
}

void TestOutputPrimitives::TearDown()
{
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));

    TestWSOpen::TearDown();
}

} // namespace

TEST_F(TestOutputPrimitives, polyline)
{
    Gpoint points[] =
    {
    { 0.0f, 0.5f },
    { 0.5f, 0.5f }
    };

    const Gint status = gpolyline(sizeof(points)/sizeof(points[0]), points);

    ASSERT_EQ(GERROR_NONE, status);
}

TEST_F(TestOutputPrimitives, polymarker)
{
    Gpoint points[] =
    {
    { 0.0f, 0.5f },
    { 0.5f, 0.5f }
    };

    const Gint status = gpolymarker(sizeof(points)/sizeof(points[0]), points);

    ASSERT_EQ(GERROR_NONE, status);
}

TEST_F(TestOutputPrimitives, text)
{
    Gpoint start{0.0f, 0.5f};

    const Gint status = gtext(&start, "Hello, world!");

    ASSERT_EQ(GERROR_NONE, status);
}

TEST_F(TestOutputPrimitives, fillArea)
{
    Gpoint points[] = 
    {
    {0.25f, 0.25f},
    {0.50f, 0.25f},
    {0.50f, 0.50f},
    {0.25f, 0.50f}
    };

    const Gint status = gfillarea(sizeof(points)/sizeof(points[0]), points);

    ASSERT_EQ(GERROR_NONE, status);
}

TEST_F(TestOutputPrimitives, cellArray)
{
    Grect rect =
    {
    {0.25f, 0.75f},
    {0.75f, 0.25f}
    };
    Gidim dim =
    {
    2, 1
    };
    Gint colors[] = { 0, 1 };

    const Gint status = gcellarray(&rect, &dim, colors);

    ASSERT_EQ(GERROR_NONE, status);
}

TEST_F(TestOutputPrimitives, generalizedDrawingPrimitive)
{
    Gpoint points[] =
    {
    {0.1f, 0.1f},
    {0.2f, 0.2f}
    };
    Gint gdpId = 999;
    Ggdprec data{};

    const Gint status = ggdp(sizeof(points)/sizeof(points[0]), points, gdpId, &data);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_GDP_ID, GFN_GENERALIZED_DRAWING_PRIMITIVE));
}

namespace
{

class TestOutputPrimitiveErrors : public TestOutputPrimitives
{
protected:
    Gpoint points[4]{{0.25f, 0.25f}, {0.50f, 0.25f}, {0.50f, 0.50f}, {0.25f, 0.50f}};
};

} // namespace

TEST_F(TestOutputPrimitiveErrors, polylineWithTooFewPoints)
{
    const Gint status = gpolyline(1, points);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_NUM_POINTS, GFN_POLYLINE));
}

TEST_F(TestOutputPrimitiveErrors, polymarkerWithTooFewPoints)
{
    const Gint status = gpolymarker(0, points);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_NUM_POINTS, GFN_POLYMARKER));
}

TEST_F(TestOutputPrimitiveErrors, fillAreaWithTooFewPoints)
{
    const Gint status = gfillarea(2, points);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_NUM_POINTS, GFN_FILL_AREA));
}

TEST_F(TestOutputPrimitiveErrors, cellArrayInvalidXDimension)
{
    Grect rect = {{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim dim = {0, 1};
    Gint colors[] = {0, 1};

    const Gint status = gcellarray(&rect, &dim, colors);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_COLOR_DIMENSIONS, GFN_CELL_ARRAY));
}

TEST_F(TestOutputPrimitiveErrors, generalizedDrawingPrimitive)
{
    Gpoint points[] =
    {
        {0.1f, 0.1f},
        {0.2f, 0.2f}
    };
    Gint gdpId = 999;
    Ggdprec data{};

    const Gint status = ggdp(sizeof(points)/sizeof(points[0]), points, gdpId, &data);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_GDP_ID, GFN_GENERALIZED_DRAWING_PRIMITIVE));
}

namespace
{

class TestGKSInitialStateList : public TestGKSOpen
{
protected:
    Gint value{-1};
};

}//

TEST_F(TestGKSInitialStateList, lineType)
{
    const Gint status = ginqlinetype(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GLN_SOLID, value);
}

TEST_F(TestGKSInitialStateList, lineColorIndex)
{
    const Gint status = ginqlinecolorind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, lineIndex)
{
    const Gint status = ginqlineind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, markerType)
{
    const Gint status = ginqmarkertype(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GMK_STAR, value);
}

TEST_F(TestGKSInitialStateList, markerSize)
{
    Gfloat size{};

    const Gint status = ginqmarkersize(&size);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1.0f, size);
}

TEST_F(TestGKSInitialStateList, markerColorIndex)
{
    const Gint status = ginqmarkercolorind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, markerIndex)
{
    const Gint status = ginqmarkerind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, textHeight)
{
    Gfloat height{};

    const Gint status = ginqcharheight(&height);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0.01f, height);
}

TEST_F(TestGKSInitialStateList, charBaseVector)
{
    Gpoint base{-1.0f, -1.0f};

    const Gint status = ginqcharbase(&base);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1.0f, base.x);
    ASSERT_EQ(0.0f, base.y);
}

TEST_F(TestGKSInitialStateList, charUpVector)
{
    Gpoint up{-1.0f, -1.0f};

    const Gint status = ginqcharup(&up);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0.0f, up.x);
    ASSERT_EQ(1.0f, up.y);
}

TEST_F(TestGKSInitialStateList, characterWidth)
{
    Gfloat width{-1.0f};

    const Gint status = ginqcharwidth(&width);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0.01f, width);
}

TEST_F(TestGKSInitialStateList, textColorIndex)
{
    const Gint status = ginqtextcolorind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, textIndex)
{
    const Gint status = ginqtextind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, textAlignment)
{
    Gtxalign align{};

    const Gint status = ginqtextalign(&align);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GAH_NORMAL, align.hor);
    ASSERT_EQ(GAV_NORMAL, align.ver);
}

TEST_F(TestGKSInitialStateList, textFontAndPrecision)
{
    Gtxfp fontPrec{};

    const Gint status = ginqtextfontprec(&fontPrec);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, fontPrec.font);
    ASSERT_EQ(GP_STRING, fontPrec.prec);
}

TEST_F(TestGKSInitialStateList, charExpansionFactor)
{
    Gfloat expandFactor{};

    const Gint status = ginqcharexpan(&expandFactor);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1.0f, expandFactor);
}

TEST_F(TestGKSInitialStateList, charSpacing)
{
    Gfloat spacing{-1.0f};

    const Gint status = ginqcharspace(&spacing);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0.0f, spacing);
}

TEST_F(TestGKSInitialStateList, fillAreaInteriorStyle)
{
    Gflinter style{GSOLID};

    const Gint status = ginqfillstyle(&style);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GHOLLOW, style);
}

TEST_F(TestGKSInitialStateList, fillAreaInteriorStyleIndex)
{
    const Gint status = ginqfillstyleind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, fillAreaColorIndex)
{
    const Gint status = ginqfillcolorind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, fillAreaIndex)
{
    const Gint status = ginqfillind(&value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSInitialStateList, patternHeight)
{
    Gpoint vec{};

    const Gint status = ginqpatheight(&vec);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0.0f, vec.x);
    ASSERT_EQ(1.0f, vec.y);
}

TEST_F(TestGKSInitialStateList, patternWidth)
{
    Gpoint vec{};

    const Gint status = ginqpatwidth(&vec);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1.0f, vec.x);
    ASSERT_EQ(0.0f, vec.y);
}

TEST_F(TestGKSInitialStateList, patternReferencePoint)
{
    Gpoint refPt{1.0f, 1.0f};

    const Gint status = ginqpatrefpt(&refPt);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0.0f, refPt.x);
    ASSERT_EQ(0.0f, refPt.y);
}

TEST_F(TestGKSInitialStateList, attributeSourceFlags)
{
    Gasfs asfs{};

    const Gint status = ginqasf(&asfs);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GINDIVIDUAL, asfs.ln_type);
    ASSERT_EQ(GINDIVIDUAL, asfs.ln_width);
    ASSERT_EQ(GINDIVIDUAL, asfs.ln_color);
    ASSERT_EQ(GINDIVIDUAL, asfs.mk_type);
    ASSERT_EQ(GINDIVIDUAL, asfs.mk_size);
    ASSERT_EQ(GINDIVIDUAL, asfs.mk_color);
    ASSERT_EQ(GINDIVIDUAL, asfs.tx_fp);
    ASSERT_EQ(GINDIVIDUAL, asfs.tx_exp);
    ASSERT_EQ(GINDIVIDUAL, asfs.tx_space);
    ASSERT_EQ(GINDIVIDUAL, asfs.tx_color);
    ASSERT_EQ(GINDIVIDUAL, asfs.fl_inter);
    ASSERT_EQ(GINDIVIDUAL, asfs.fl_style);
    ASSERT_EQ(GINDIVIDUAL, asfs.fl_color);
}

TEST_F(TestGKSInitialStateList, currentNormalizationTransform)
{
    Gint transform{-1};

    const Gint status = ginqcurrntrannum(&transform);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(0, transform);
}

namespace
{

class TestGKSSetStateList : public TestGKSOpen
{
public:
    ~TestGKSSetStateList() override = default;

protected:
    Gint value{-1};
};

}

TEST_F(TestGKSSetStateList, aspectSourceFlags)
{
    Gasfs asfs =
    {
        GBUNDLED,
        GINDIVIDUAL,
        GBUNDLED,
        GINDIVIDUAL,
        GBUNDLED,
        GINDIVIDUAL,
        GBUNDLED,
        GINDIVIDUAL,
        GBUNDLED,
        GINDIVIDUAL,
        GBUNDLED,
        GINDIVIDUAL,
        GBUNDLED,
    };

    const Gint status = gsetasf(&asfs);

    ASSERT_EQ(GERROR_NONE, status);
    Gasfs current{};
    ginqasf(&current);
    ASSERT_EQ(asfs.ln_type, current.ln_type);
    ASSERT_EQ(asfs.ln_width, current.ln_width);
    ASSERT_EQ(asfs.ln_color, current.ln_color);
    ASSERT_EQ(asfs.mk_type, current.mk_type);
    ASSERT_EQ(asfs.mk_size, current.mk_size);
    ASSERT_EQ(asfs.mk_color, current.mk_color);
    ASSERT_EQ(asfs.tx_fp, current.tx_fp);
    ASSERT_EQ(asfs.tx_exp, current.tx_exp);
    ASSERT_EQ(asfs.tx_space, current.tx_space);
    ASSERT_EQ(asfs.tx_color, current.tx_color);
    ASSERT_EQ(asfs.fl_inter, current.fl_inter);
    ASSERT_EQ(asfs.fl_style, current.fl_style);
    ASSERT_EQ(asfs.fl_color, current.fl_color);
}

TEST_F(TestGKSSetStateList, charExpansionFactor)
{
    const Gfloat expan{0.5f};

    const Gint status = gsetcharexpan(expan);

    ASSERT_EQ(GERROR_NONE, status);
    Gfloat current{};
    ginqcharexpan(&current);
    ASSERT_EQ(expan, current);
}

TEST_F(TestGKSSetStateList, charHeight)
{
    const Gint status = gsetcharheight(0.5f);

    ASSERT_EQ(GERROR_NONE, status);
    Gfloat charHeight{-1.0f};
    ginqcharheight(&charHeight);
    ASSERT_EQ(0.5f, charHeight);
}

TEST_F(TestGKSSetStateList, charSpacing)
{
    const Gfloat space{0.5f};

    const Gint status = gsetcharspace(space);

    ASSERT_EQ(GERROR_NONE, status);
    Gfloat current{};
    ginqcharspace(&current);
    ASSERT_EQ(space, current);
}

TEST_F(TestGKSSetStateList, charUpVector)
{
    Gpoint up{1.0f, 0.0f};

    const Gint status = gsetcharup(&up);

    ASSERT_EQ(GERROR_NONE, status);
    Gpoint current{};
    ginqcharup(&current);
    ASSERT_EQ(up.x, current.x);
    ASSERT_EQ(up.y, current.y);
}

TEST_F(TestGKSSetStateList, fillAreaColorIndex)
{
    const Gint status = gsetfillcolorind(0);

    ASSERT_EQ(GERROR_NONE, status);
    ginqfillcolorind(&value);
    ASSERT_EQ(0, value);
}

TEST_F(TestGKSSetStateList, fillAreaIndex)
{
    const Gint status = gsetfillind(1);

    ASSERT_EQ(GERROR_NONE, status);
    ginqfillind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateList, fillAreaInteriorStyle)
{
    const Gint status = gsetfillstyle(GSOLID);

    ASSERT_EQ(GERROR_NONE, status);
    Gflinter current{};
    ginqfillstyle(&current);
    ASSERT_EQ(GSOLID, current);
}

TEST_F(TestGKSSetStateList, fillAreaInteriorStyleIndex)
{
    const Gint status = gsetfillstyleind(2);

    ASSERT_EQ(GERROR_NONE, status);
    ginqfillstyleind(&value);
    ASSERT_EQ(2, value);
}

TEST_F(TestGKSSetStateList, lineType)
{
    const Gint status = gsetlinetype(GLN_DASHED);

    ASSERT_EQ(GERROR_NONE, status);
    ginqlinetype(&value);
    ASSERT_EQ(GLN_DASHED, value);
}

TEST_F(TestGKSSetStateList, lineColorIndex)
{
    const Gint status = gsetlinecolorind(1);

    ASSERT_EQ(GERROR_NONE, status);
    ginqlinecolorind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateList, lineIndex)
{
    const Gint status = gsetlineind(1);

    ASSERT_EQ(GERROR_NONE, status);
    ginqlineind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateList, markerType)
{
    const Gint status = gsetmarkertype(GMK_DIAGONAL_CROSS);

    ASSERT_EQ(GERROR_NONE, status);
    ginqmarkertype(&value);
    ASSERT_EQ(GMK_DIAGONAL_CROSS, value);
}

TEST_F(TestGKSSetStateList, markerSize)
{
    const Gint status = gsetmarkersize(2.0f);

    ASSERT_EQ(GERROR_NONE, status);
    Gfloat size{-1.0f};
    ginqmarkersize(&size);
    ASSERT_EQ(2.0f, size);
}

TEST_F(TestGKSSetStateList, markerColorIndex)
{
    Gint index{1};

    const Gint status = gsetmarkercolorind(index);

    ASSERT_EQ(GERROR_NONE, status);
    ginqmarkercolorind(&value);
    ASSERT_EQ(index, value);
}

TEST_F(TestGKSSetStateList, markerIndex)
{
    Gint index{1};

    const Gint status = gsetmarkerind(index);

    ASSERT_EQ(GERROR_NONE, status);
    ginqmarkerind(&value);
    ASSERT_EQ(index, value);
}

TEST_F(TestGKSSetStateList, normalizationTransform)
{
    const Gint status = gselntran(1);

    ASSERT_EQ(GERROR_NONE, status);
    Gint transform{0};
    ginqcurrntrannum(&transform);
    ASSERT_EQ(1, transform);
}

TEST_F(TestGKSSetStateList, textAlignment)
{
    Gtxalign align{GAH_LEFT, GAV_BOTTOM};

    const Gint status = gsettextalign(&align);

    ASSERT_EQ(GERROR_NONE, status);
    Gtxalign current{};
    ginqtextalign(&current);
    ASSERT_EQ(align.hor, current.hor);
    ASSERT_EQ(align.ver, current.ver);
}

TEST_F(TestGKSSetStateList, textColorIndex)
{
    const Gint color{0};

    const Gint status = gsettextcolorind(color);

    ASSERT_EQ(GERROR_NONE, status);
    ginqtextcolorind(&value);
    ASSERT_EQ(color, value);
}

TEST_F(TestGKSSetStateList, textFontAndPrecision)
{
    Gtxfp font{2, GP_STROKE};

    const Gint status = gsettextfontprec(&font);

    ASSERT_EQ(GERROR_NONE, status);
    Gtxfp current{};
    ginqtextfontprec(&current);
    ASSERT_EQ(font.font, current.font);
    ASSERT_EQ(font.prec, current.prec);
}

TEST_F(TestGKSSetStateList, textIndex)
{
    const Gint index{1};

    const Gint status = gsettextind(index);

    ASSERT_EQ(GERROR_NONE, status);
    ginqtextind(&value);
    ASSERT_EQ(index, value);
}

namespace
{

class TestGKSSetStateListErrorHandling : public TestGKSOpen
{
public:
    ~TestGKSSetStateListErrorHandling() override = default;

protected:
    Gint value{-1};
};

} // namespace

TEST_F(TestGKSSetStateListErrorHandling, characterExpansionFactor)
{
    const Gint status = gsetcharexpan(0.0f);

    ASSERT_TRUE(expectError(status, GERROR_CHAR_EXPANSION_NOT_POSITIVE, GFN_SET_CHARACTER_EXPANSION_FACTOR));
    Gfloat value{};
    ASSERT_EQ(GERROR_NONE, ginqcharexpan(&value));
    ASSERT_EQ(1.0f, value);
}

TEST_F(TestGKSSetStateListErrorHandling, characterHeightZero)
{
    const Gint status = gsetcharheight(0.0f);

    ASSERT_TRUE(expectError(status, GERROR_CHAR_HEIGHT_NOT_POSITIVE, GFN_SET_CHARACTER_HEIGHT));
    Gfloat value{-1.0f};
    ginqcharheight(&value);
    ASSERT_EQ(0.01f, value);
}

TEST_F(TestGKSSetStateListErrorHandling, characterHeightNegative)
{
    const Gint status = gsetcharheight(-1.0f);

    ASSERT_TRUE(expectError(status, GERROR_CHAR_HEIGHT_NOT_POSITIVE, GFN_SET_CHARACTER_HEIGHT));
    Gfloat value{-1.0f};
    ginqcharheight(&value);
    ASSERT_EQ(0.01f, value);
}

TEST_F(TestGKSSetStateListErrorHandling, characterUpVector)
{
    Gpoint up{};

    const Gint status = gsetcharup(&up);

    ASSERT_TRUE(expectError(status, GERROR_CHAR_UP_LENGTH_ZERO, GFN_SET_CHARACTER_UP_VECTOR));
    Gpoint value{};
    ginqcharup(&value);
    ASSERT_EQ(0.0f, value.x);
    ASSERT_EQ(1.0f, value.y);
}

TEST_F(TestGKSSetStateListErrorHandling, fillAreaColor)
{
    const Gint status = gsetfillcolorind(-1);

    ASSERT_TRUE(expectError(status, GERROR_NEGATIVE_COLOR_INDEX, GFN_SET_FILL_AREA_COLOR_INDEX));
    Gint value{};
    ginqfillcolorind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateListErrorHandling, fillAreaIndex)
{
    const Gint status = gsetfillind(0);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_FILL_INDEX, GFN_SET_FILL_AREA_INDEX));
    Gint value{};
    ginqfillind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateListErrorHandling, fillAreaInteriorStyleIndex)
{
    const Gint status = gsetfillstyleind(0);

    ASSERT_TRUE(expectError(status, GERROR_FILL_STYLE_ZERO, GFN_SET_FILL_AREA_STYLE_INDEX));
    Gint value{};
    ginqfillstyleind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateListErrorHandling, lineColorTooSmall)
{
    const Gint status = gsetlinecolorind(-1);

    ASSERT_TRUE(expectError(status, GERROR_NEGATIVE_COLOR_INDEX, GFN_SET_POLYLINE_COLOR_INDEX));
    Gint value{};
    ginqlinecolorind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateList, retainsLineColorBeyondThePalette)
{
    const Gint status = gsetlinecolorind(64);

    ASSERT_EQ(GERROR_NONE, status);
    Gint value{};
    ASSERT_EQ(GERROR_NONE, ginqlinecolorind(&value));
    EXPECT_EQ(64, value);
}

TEST_F(TestGKSSetStateList, retainsPositiveLineBundleIndex)
{
    const Gint status = gsetlineind(5);

    ASSERT_EQ(GERROR_NONE, status);
    Gint index = 0;
    ASSERT_EQ(GERROR_NONE, ginqlineind(&index));
    EXPECT_EQ(5, index);
}

TEST_F(TestGKSSetStateList, retainsPositiveMarkerBundleIndex)
{
    const Gint status = gsetmarkerind(5);

    ASSERT_EQ(GERROR_NONE, status);
    Gint index = 0;
    ASSERT_EQ(GERROR_NONE, ginqmarkerind(&index));
    EXPECT_EQ(5, index);
}

class TestLineWidthScale : public TestGKSOpen, public testing::WithParamInterface<Gfloat>
{
};

TEST_P(TestLineWidthScale, roundTripsNonnegativeScales)
{
    const Gint status = gsetlinewidth(GetParam());

    ASSERT_EQ(GERROR_NONE, status);
    Gfloat width = -1;
    ASSERT_EQ(GERROR_NONE, ginqlinewidth(&width));
    EXPECT_FLOAT_EQ(GetParam(), width);
}

INSTANTIATE_TEST_SUITE_P(Scales, TestLineWidthScale, testing::Values(0.0f, 2.5f));

TEST_F(TestGKSSetStateListErrorHandling, rejectsNegativeLineWidth)
{
    const Gint status = gsetlinewidth(-1.0f);

    EXPECT_TRUE(expectError(status, GERROR_NEGATIVE_LINE_WIDTH,
        GFN_SET_LINE_WIDTH_SCALE_FACTOR));
}

TEST_F(TestGKSSetStateListErrorHandling, rejectsZeroPatternDimension)
{
    Gpoint size{1, 0};

    const Gint status = gsetpatsize(&size);

    EXPECT_TRUE(expectError(status, GERROR_PATTERN_SIZE_NOT_POSITIVE, GFN_SET_PATTERN_SIZE));
}

TEST_F(TestGKSSetStateListErrorHandling, rejectsNullPatternReferencePoint)
{
    const Gint status = gsetpatrefpt(nullptr);

    EXPECT_TRUE(expectError(status, GERROR_C_NULLPTR, GFN_SET_PATTERN_REFERENCE_POINT));
}

TEST_F(TestGKSSetStateList, returnsWorldCoordinatesForThePatternReferencePoint)
{
    Gpoint reference{-0.25f, 2.0f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
    Gpoint actual{};

    const Gint status = ginqpatrefpt(&actual);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(reference.x, actual.x);
    EXPECT_FLOAT_EQ(reference.y, actual.y);
}

TEST_F(TestGKSSetStateList, returnsWorldCoordinatePatternVectors)
{
    Gpoint size{2, 3};
    Gpoint width{};
    Gpoint height{};

    const Gint status = gsetpatsize(&size);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GERROR_NONE, ginqpatwidth(&width));
    ASSERT_EQ(GERROR_NONE, ginqpatheight(&height));
    EXPECT_FLOAT_EQ(2.0f, width.x);
    EXPECT_FLOAT_EQ(0.0f, width.y);
    EXPECT_FLOAT_EQ(0.0f, height.x);
    EXPECT_FLOAT_EQ(3.0f, height.y);
}

TEST_F(TestGKSSetStateListErrorHandling, rejectsInvalidTextPrecision)
{
    Gtxfp fontPrecision{1, static_cast<Gtxprec>(0)};

    const Gint status = gsettextfontprec(&fontPrecision);

    EXPECT_TRUE(expectError(status, GERROR_INVALID_ENUM, GFN_SET_TEXT_FONT_AND_PRECISION));
}

TEST_F(TestGKSSetStateListErrorHandling, rejectsInvalidAspectSource)
{
    Gasfs flags{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&flags));
    flags.fl_color = static_cast<Gasf>(0);

    const Gint status = gsetasf(&flags);

    EXPECT_TRUE(expectError(status, GERROR_INVALID_ENUM, GFN_SET_ASPECT_SOURCE_FLAGS));
}

TEST_F(TestGKSSetStateListErrorHandling, rejectsInvalidFillInterior)
{
    const Gint status = gsetfillstyle(static_cast<Gflinter>(0));

    EXPECT_TRUE(expectError(status, GERROR_INVALID_ENUM, GFN_SET_FILL_AREA_INTERIOR_STYLE));
}

TEST_F(TestGKSSetStateListErrorHandling, lineIndex)
{
    const Gint status = gsetlineind(0);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_LINE_INDEX, GFN_SET_POLYLINE_INDEX));
    Gint value{};
    ginqlineind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateListErrorHandling, lineType)
{
    const Gint status = gsetlinetype(0);

    ASSERT_TRUE(expectError(status, GERROR_LINE_TYPE_ZERO, GFN_SET_LINETYPE));
    Gint value{};
    ginqlinetype(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateListErrorHandling, markerColorTooSmall)
{
    const Gint status = gsetmarkercolorind(-1);

    ASSERT_TRUE(expectError(status, GERROR_NEGATIVE_COLOR_INDEX, GFN_SET_POLYMARKER_COLOR_INDEX));
    Gint value{};
    ginqmarkercolorind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateList, retainsMarkerColorBeyondThePalette)
{
    const Gint status = gsetmarkercolorind(64);

    ASSERT_EQ(GERROR_NONE, status);
    Gint value{};
    ASSERT_EQ(GERROR_NONE, ginqmarkercolorind(&value));
    EXPECT_EQ(64, value);
}

TEST_F(TestGKSSetStateListErrorHandling, markerIndex)
{
    const Gint status = gsetmarkerind(0);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_MARKER_INDEX, GFN_SET_POLYMARKER_INDEX));
    Gint value{};
    ginqmarkerind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateListErrorHandling, markerSize)
{
    const Gint status = gsetmarkersize(-1.0f);

    ASSERT_TRUE(expectError(status, GERROR_NEGATIVE_MARKER_SIZE, GFN_SET_MARKER_SIZE_SCALE_FACTOR));
    Gfloat value{};
    ginqmarkersize(&value);
    ASSERT_EQ(1.0f, value);
}

TEST_F(TestGKSSetStateListErrorHandling, markerType)
{
    const Gint status = gsetmarkertype(0);

    ASSERT_TRUE(expectError(status, GERROR_MARKER_TYPE_ZERO, GFN_SET_MARKER_TYPE));
    Gint value{};
    ginqmarkertype(&value);
    ASSERT_EQ(GMK_STAR, value);
}

TEST_F(TestGKSSetStateListErrorHandling, normalizationTransformTooSmall)
{
    const Gint status = gselntran(-1);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_TRAN_NUM, GFN_SELECT_NORMALIZATION_TRANSFORMATION));
    Gint value{};
    ginqcurrntrannum(&value);
    ASSERT_EQ(0, value);
}

TEST_F(TestGKSSetStateListErrorHandling, normalizationTransformTooLarge)
{
    Gint maxTranNum{};
    ASSERT_EQ(GERROR_NONE, ginqmaxntrannum(&maxTranNum));

    const Gint status = gselntran(maxTranNum + 1);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_TRAN_NUM, GFN_SELECT_NORMALIZATION_TRANSFORMATION));
    Gint value{};
    ginqcurrntrannum(&value);
    ASSERT_EQ(0, value);
}

TEST_F(TestGKSSetStateListErrorHandling, textColor)
{
    const Gint status = gsettextcolorind(-1);

    ASSERT_TRUE(expectError(status, GERROR_NEGATIVE_COLOR_INDEX, GFN_SET_TEXT_COLOR_INDEX));
    Gint value{};
    ginqtextcolorind(&value);
    ASSERT_EQ(1, value);
}

TEST_F(TestGKSSetStateListErrorHandling, textFontAndPrecision)
{
    Gtxfp fontPrec{0, GP_STROKE};

    const Gint status = gsettextfontprec(&fontPrec);

    ASSERT_TRUE(expectError(status, GERROR_TEXT_FONT_ZERO, GFN_SET_TEXT_FONT_AND_PRECISION));
    Gtxfp value{};
    ginqtextfontprec(&value);
    ASSERT_EQ(1, value.font);
}

TEST_F(TestGKSSetStateListErrorHandling, textIndex)
{
    const Gint status = gsettextind(0);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_TEXT_INDEX, GFN_SET_TEXT_INDEX));
    Gint value{};
    ginqtextind(&value);
    ASSERT_EQ(1, value);
}

namespace
{
struct NormalizationLimitCase
{
    const char *name;
    Glimit limits;
    Gint (*setLimits)(Gint transform, Glimit *limits);
    Gint transform;
    GError error;
    GFunction function;
};

void PrintTo(const NormalizationLimitCase &testCase, std::ostream *output)
{
    const Glimit &limits = testCase.limits;
    *output << testCase.name << " (transform " << testCase.transform << ", x = ["
        << limits.xmin << ", " << limits.xmax << "], y = ["
        << limits.ymin << ", " << limits.ymax << "])";
}

class TestInvalidNormalizationLimits : public TestGKSOpen,
    public WithParamInterface<NormalizationLimitCase>
{
};

TEST_P(TestInvalidNormalizationLimits, rejectsLimits)
{
    const NormalizationLimitCase &testCase = GetParam();
    Glimit limits = testCase.limits;

    const Gint status = testCase.setLimits(testCase.transform, &limits);

    ASSERT_TRUE(expectError(status, testCase.error, testCase.function));
}

const NormalizationLimitCase invalidNormalizationLimits[] =
{
    {"ViewportNegativeIndex", {0.0f, 1.0f, 0.0f, 1.0f}, gsetviewport, -1,
        GERROR_INVALID_TRAN_NUM, GFN_SET_VIEWPORT},
    {"ViewportAboveMaximum", {0.0f, 1.0f, 0.0f, 1.0f}, gsetviewport, 11,
        GERROR_INVALID_TRAN_NUM, GFN_SET_VIEWPORT},
    {"ViewportInvalidIndex", {0.0f, 1.0f, 0.0f, 1.0f}, gsetviewport, 0,
        GERROR_INVALID_TRAN_NUM, GFN_SET_VIEWPORT},
    {"InvalidRectangleXRange", {1.0f, 0.0f, 0.0f, 1.0f}, gsetviewport, 1,
        GERROR_INVALID_RECT, GFN_SET_VIEWPORT},
    {"InvalidRectangleYRange", {0.0f, 1.0f, 1.0f, 0.0f}, gsetviewport, 1,
        GERROR_INVALID_RECT, GFN_SET_VIEWPORT},
    {"ViewportXMinOutOfRange", {-1.0f, 1.0f, 0.0f, 1.0f}, gsetviewport, 1,
        GERROR_VIEWPORT_NOT_IN_NDC, GFN_SET_VIEWPORT},
    {"ViewportXMaxOutOfRange", {0.0f, 2.0f, 0.0f, 1.0f}, gsetviewport, 1,
        GERROR_VIEWPORT_NOT_IN_NDC, GFN_SET_VIEWPORT},
    {"ViewportYMinOutOfRange", {0.0f, 1.0f, -1.0f, 1.0f}, gsetviewport, 1,
        GERROR_VIEWPORT_NOT_IN_NDC, GFN_SET_VIEWPORT},
    {"ViewportYMaxOutOfRange", {0.0f, 1.0f, 0.0f, 2.0f}, gsetviewport, 1,
        GERROR_VIEWPORT_NOT_IN_NDC, GFN_SET_VIEWPORT},
    {"WindowNegativeIndex", {0.0f, 1.0f, 0.0f, 1.0f}, gsetwindow, -1,
        GERROR_INVALID_TRAN_NUM, GFN_SET_WINDOW},
    {"WindowAboveMaximum", {0.0f, 1.0f, 0.0f, 1.0f}, gsetwindow, 11,
        GERROR_INVALID_TRAN_NUM, GFN_SET_WINDOW},
    {"WindowInvalidIndex", {0.0f, 1.0f, 0.0f, 1.0f}, gsetwindow, 0,
        GERROR_INVALID_TRAN_NUM, GFN_SET_WINDOW},
    {"WindowInvalidXRange", {1.0f, 0.0f, 0.0f, 1.0f}, gsetwindow, 1,
        GERROR_INVALID_RECT, GFN_SET_WINDOW},
    {"WindowInvalidYRange", {0.0f, 1.0f, 1.0f, 0.0f}, gsetwindow, 1,
        GERROR_INVALID_RECT, GFN_SET_WINDOW}
};

INSTANTIATE_TEST_SUITE_P(WindowAndViewport, TestInvalidNormalizationLimits,
    ValuesIn(invalidNormalizationLimits),
    [](const TestParamInfo<NormalizationLimitCase> &info) { return info.param.name; });
} // namespace

namespace
{

class TestWorkstationDependentStateList : public TestWSOpen
{
};

} // namespace

TEST_F(TestWorkstationDependentStateList, connectionIdAndType)
{
    Gwsct ct{};
    Gint numCt{};

    const Gint status = ginqwsconntype(wsId, 0, &numCt, &ct);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(connId, ct.conn);
    ASSERT_EQ(wsType, ct.type);
}

TEST_F(TestWorkstationDependentStateList, colorIndices)
{
    Gint colors[16]{-1};
    Gint numIndices{};
    Gintlist indices{numOf(colors), colors};

    const Gint status = ginqcolorindices(wsId, numOf(colors), 0, &indices, &numIndices);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(8, numIndices);
    ASSERT_EQ(0, colors[0]);
    ASSERT_EQ(1, colors[1]);
}

namespace
{

class TestSetWorkstationDependentState : public TestWSOpen
{
};

} // namespace

TEST_F(TestSetWorkstationDependentState, colorRepresentation)
{
    Gcobundl rep{0.5f, 0.5f, 0.5f};

    const Gint status = gsetcolorrep(wsId, 0, &rep);

    ASSERT_EQ(GERROR_NONE, status);
    Gcobundl current{};
    ginqcolorrep(wsId, 0, &current);
    ASSERT_EQ(rep.red, current.red);
    ASSERT_EQ(rep.green, current.green);
    ASSERT_EQ(rep.blue, current.blue);
}

namespace
{

class TestSetWorkstationDependentStateErrorHandling : public TestWSOpen
{
};

} // namespace

TEST_F(TestSetWorkstationDependentStateErrorHandling, getColorIndices)
{
    Gint colors[16]{};
    Gint numIndices{};
    Gintlist indices{};

    const Gint status = ginqcolorindices(wsId + 1, numOf(colors), 0, &indices, &numIndices);

    ASSERT_TRUE(expectInquiryError(status, GERROR_WS_NOT_OPEN));
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, getColorRepresentationWorkstationNotOpen)
{
    Gint index{1};
    Gcobundl value{};

    const Gint status = ginqcolorrep(wsId + 1, index, &value);

    ASSERT_TRUE(expectInquiryError(status, GERROR_WS_NOT_OPEN));
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, getColorRepresentationInvalidIndex)
{
    Gcobundl value{};

    const Gint status = ginqcolorrep(wsId, -1, &value);

    ASSERT_TRUE(expectInquiryError(status, GERROR_INVALID_COLOR_INDEX));
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, getConnectionAndType)
{
    Gwsct ct{};
    Gint buffSize{};
    Gint numCts{};

    const Gint status = ginqwsconntype(wsId + 1, buffSize, &numCts, &ct);

    ASSERT_TRUE(expectInquiryError(status, GERROR_WS_NOT_OPEN));
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, getWorkstationTransformationWSNotOpen)
{
    Gwsti transform{};

    const Gint status = ginqwstran(wsId + 1, &transform);

    ASSERT_TRUE(expectInquiryError(status, GERROR_WS_NOT_OPEN));
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, setColorRepresentationBadIndex)
{
    Gcobundl rep{0.5f, 0.5f, 0.5f};

    const Gint status = gsetcolorrep(wsId, -1, &rep);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_COLOR_INDEX, GFN_SET_COLOR_REPRESENTATION));
    Gcobundl current{};
    ginqcolorrep(wsId, 0, &current);
    ASSERT_EQ(0.0f, current.red);
    ASSERT_EQ(0.0f, current.green);
    ASSERT_EQ(0.0f, current.blue);
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, setViewportInvalidXRange)
{
    Glimit viewport{2.0f, 1.0f, 0.0f, 1.0f};

    const Gint status = gsetwsviewport(wsId, &viewport);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_RECT, GFN_SET_WORKSTATION_VIEWPORT));
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, setViewportInvalidYRange)
{
    Glimit viewport{0.0f, 1.0f, 2.0f, 1.0f};

    const Gint status = gsetwsviewport(wsId, &viewport);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_RECT, GFN_SET_WORKSTATION_VIEWPORT));
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, setWindowInvalidXRange)
{
    Glimit window{2.0f, 1.0f, 0.0f, 1.0f};

    const Gint status = gsetwswindow(wsId, &window);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_RECT, GFN_SET_WORKSTATION_WINDOW));
}

TEST_F(TestSetWorkstationDependentStateErrorHandling, setWindowInvalidYRange)
{
    Glimit window{2.0f, 1.0f, 2.0f, 1.0f};

    const Gint status = gsetwswindow(wsId, &window);

    ASSERT_TRUE(expectError(status, GERROR_INVALID_RECT, GFN_SET_WORKSTATION_WINDOW));
}

namespace
{
class RecordingWorkstation : public gks::Workstation
{
public:
    explicit RecordingWorkstation(int &released) : released(released) {}
    ~RecordingWorkstation() override { ++released; }

private:
    int &released;
};

class TestWorkstationLifecycle : public TestGKSOpen
{
protected:
    static constexpr Gint id = 17;
    int released = 0;
    bool fail = false;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
            -> std::unique_ptr<gks::Workstation>
        {
            if (fail)
            {
                return nullptr;
            }
            return std::make_unique<RecordingWorkstation>(released);
        });
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(id));
        }
        gks::setWorkstationFactoryForTest({});

        TestGKSOpen::TearDown();
    }

    Gint open()
    {
        return gopenws(id, "recording", GWSTYPE_TEK4105);
    }
};

TEST_F(TestWorkstationLifecycle, failedOpenReportsConnectionError)
{
    fail = true;

    const Gint status = open();

    EXPECT_TRUE(expectError(status, GERROR_WS_CANT_OPEN, GFN_OPEN_WORKSTATION));
}

TEST_F(TestWorkstationLifecycle, failedOpenPreservesOperatingState)
{
    fail = true;

    open();

    EXPECT_EQ(GGKOP, getGksOpState());
}

TEST_F(TestWorkstationLifecycle, failedOpenDoesNotPublishId)
{
    fail = true;
    Gint listedId = -1;
    Gint count = -1;
    Gintlist ids{0, &listedId};
    ASSERT_EQ(GERROR_WS_CANT_OPEN, open());

    const Gint status = ginqopenws(1, 0, &ids, &count);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0, count);
}

TEST_F(TestWorkstationLifecycle, retryPublishesSameIdAfterFailedOpen)
{
    fail = true;
    ASSERT_EQ(GERROR_WS_CANT_OPEN, open());
    fail = false;
    Gint listedId = -1;
    Gint count = -1;
    Gintlist ids{0, &listedId};

    const Gint status = open();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GWSOP, getGksOpState());
    ASSERT_EQ(GERROR_NONE, ginqopenws(1, 0, &ids, &count));
    ASSERT_EQ(1, count);
    EXPECT_EQ(id, listedId);
}

TEST_F(TestWorkstationLifecycle, closeReleasesBackendOnce)
{
    ASSERT_EQ(GERROR_NONE, open());
    ASSERT_EQ(0, released);

    const Gint status = gclosews(id);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1, released);
}

class PolylineWorkstation : public gks::Workstation
{
public:
    struct Line
    {
        std::vector<Gpoint> points;
        Gint type;
        Gint colorIndex;
        Gfloat widthScale;
        Gtran transform;
    };

    std::vector<Line> lines;
    std::vector<gks::CellArray> arrays;
    std::vector<gks::FillArea> fills;
    std::vector<GFunction> drawOrder;
    std::vector<std::string> messages;
    std::vector<gks::Text> texts;
    int updates = 0;
    bool failUpdate = false;
    bool readablePixels = false;
    bool residentSegments = false;
    std::vector<std::string> segmentOutput;

    bool supportsResidentSegments() const override { return residentSegments; }

    bool beginResidentSegment(const Gsegattr &attributes) override
    {
        segmentOutput.push_back("begin " + std::to_string(attributes.seg));
        return true;
    }

    bool endResidentSegment() override
    {
        segmentOutput.emplace_back("end");
        return true;
    }

    bool supportsInteractiveInput() const override
    {
        return interactiveInput;
    }

    bool interactiveInput = true;
    ScriptedRequest script;

    gks::RequestInput *requestInput() override
    {
        return &script;
    }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        return readablePixels && format == GPIXEL_INDEX;
    }

    bool readDevicePixels(const Gpixelread &request, Gint *pixels) override
    {
        return readPixels(request.upperLeft, request.dimensions, pixels, request.dimensions.x);
    }

    bool supportsPixelReadback() const override
    {
        return readablePixels;
    }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        for (Gint row = 0; row < dimensions.y; ++row)
        {
            for (Gint column = 0; column < dimensions.x; ++column)
            {
                colors[row * stride + column] = upperLeft.x + column + 10 * (upperLeft.y - row);
            }
        }
        return true;
    }

    void drawText(const gks::Text &text, [[maybe_unused]] const Gtran &transform) override
    {
        texts.push_back(text);
    }

    bool message(const Gchar *text) override
    {
        messages.emplace_back(text);
        return true;
    }

    bool update() override
    {
        ++updates;
        return !failUpdate;
    }

    void polyline(const std::vector<Gpoint> &points,
        const Gtran &transform, Gint type, Gint colorIndex, Gfloat widthScale,
        [[maybe_unused]] const Glimit *clip) override
    {
        lines.push_back({points, type, colorIndex, widthScale, transform});
        drawOrder.push_back(GFN_POLYLINE);
        if (residentSegments)
        {
            segmentOutput.emplace_back("polyline");
        }
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        arrays.push_back(array);
        arrayTransform = transform;
        drawOrder.push_back(GFN_CELL_ARRAY);
    }

    void fillArea(const gks::FillArea &area, [[maybe_unused]] const Gtran &transform) override
    {
        fills.push_back(area);
    }

    Gtran arrayTransform{};
};

class TestPolylineDispatch : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    PolylineWorkstation *workstation = nullptr;

    virtual Gwstype workstationType() const { return GWSTYPE_TEK4105; }

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<PolylineWorkstation> backend = std::make_unique<PolylineWorkstation>();
            workstation = backend.get();
            return backend;
        });
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, "recording", workstationType()));
    }

    void TearDown() override
    {
        gks::setWorkstationFactoryForTest({});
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
};

#if defined(GKS_HAVE_WIN32) || defined(GKS_HAVE_X11)
#ifdef GKS_HAVE_WIN32
inline constexpr Gwstype graphicalWorkstationType = GWSTYPE_WIN32;
#else
inline constexpr Gwstype graphicalWorkstationType = GWSTYPE_X11;
#endif

class TestGraphicalInput : public TestPolylineDispatch
{
protected:
    Gwstype workstationType() const override { return graphicalWorkstationType; }
    const Gloc initial{0, {0.25f, 0.25f}};
    const gks::InputEvent motion{gks::InputEventKind::Position, {75, 60}};

    void initializeRubberBand()
    {
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        Gdefloc setup{4, {12, 88, 15, 92}, initial.position};
        setup.lineEcho = {GECHO_SPECIFIED, {GLN_DASHED, 3, 1}, 1,
            GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL};
        ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    }

    void expectRubberBand(const gks::InputEcho &echo) const
    {
        ASSERT_EQ(1u, echo.paths.size());
        const gks::EchoPath &path = echo.paths.front();
        ASSERT_EQ(2u, path.points.size());
        EXPECT_FLOAT_EQ(25, path.points.front().x);
        EXPECT_FLOAT_EQ(25, path.points.front().y);
        EXPECT_FLOAT_EQ(75, path.points.back().x);
        EXPECT_FLOAT_EQ(60, path.points.back().y);
        EXPECT_EQ(GLN_DASHED, path.line.type);
        EXPECT_FLOAT_EQ(3, path.line.width);
        EXPECT_FLOAT_EQ(12, echo.area.xmin);
    }
};

TEST_F(TestGraphicalInput, fallsBackToTheRedefinedFirstPattern)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gint colors[]{0, 1};
    const Gptbundl pattern{{2, 1}, colors};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, 2, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(250));
    Gpoint triangle[]{{0, 0}, {1, 0}, {0, 1}};

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(triangle), triangle));

    ASSERT_EQ(1u, workstation->fills.size());
    const gks::FillArea &area = workstation->fills.front();
    ASSERT_TRUE(area.indexedPattern);
    EXPECT_EQ((std::vector<Gint>{0, 1}), area.indexedPattern->colors);
}

TEST_F(TestGraphicalInput, exposesTheTableTwoFillMinima)
{
    std::array<Gflinter, 4> interiors{};
    std::array<Gint, 3> hatches{};
    Gflfac facilities{0, interiors.data(), hatches.data(), 0};
    Gint hatchCount = 0;
    Gint predefinedPatterns = 0;
    Gwstables tables{};

    ASSERT_EQ(GERROR_NONE, ginqfillfacil(graphicalWorkstationType, 3, &hatchCount, &facilities));
    ASSERT_EQ(GERROR_NONE, ginqpatfacil(graphicalWorkstationType, &predefinedPatterns));
    ASSERT_EQ(GERROR_NONE, ginqmaxwssttables(graphicalWorkstationType, &tables));

    EXPECT_GE(facilities.predefined, 5);
    EXPECT_GE(predefinedPatterns, 1);
    EXPECT_GE(hatchCount, 3);
    EXPECT_GE(tables.fill, 10);
    EXPECT_GE(tables.pat, 10);
}

TEST_F(TestGraphicalInput, advertisesContinuousSegmentPriorities)
{
    Gint count = -1;

    const Gint status = ginqsegfacil(graphicalWorkstationType, &count);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0, count);
}

class TestLocatorEchoTypes : public TestGraphicalInput, public WithParamInterface<Gint> {};

TEST_P(TestLocatorEchoTypes, publishesTheSelectedLocatorEcho)
{
    const Gint pet = GetParam();
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gdefloc setup{pet, {10, 90, 10, 90}, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    workstation->script.events = {motion, {gks::InputEventKind::Break, {}}};
    Gqloc measure{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &measure));

    ASSERT_EQ(2u, workstation->script.echoes.size());
    ASSERT_TRUE(workstation->script.echoes.front());
    const gks::InputEcho &echo = *workstation->script.echoes.front();
    if (pet == 6)
    {
        ASSERT_EQ(1u, echo.labels.size());
        EXPECT_EQ("75, 60", echo.labels.front().text);
    }
    else
    {
        ASSERT_FALSE(echo.paths.empty());
        if (pet == 2)
        {
            EXPECT_FLOAT_EQ(10, echo.paths.front().points.front().x);
            EXPECT_FLOAT_EQ(90, echo.paths.front().points.back().x);
        }
        else if (pet == 3)
        {
            EXPECT_FLOAT_EQ(70, echo.paths.front().points.front().x);
            EXPECT_FLOAT_EQ(80, echo.paths.front().points.back().x);
        }
        else
        {
            ASSERT_EQ(5u, echo.paths.front().points.size());
            EXPECT_FLOAT_EQ(25, echo.paths.front().points.front().x);
            EXPECT_FLOAT_EQ(75, echo.paths.front().points[2].x);
            EXPECT_FLOAT_EQ(60, echo.paths.front().points[2].y);
        }
    }
}

INSTANTIATE_TEST_SUITE_P(LocatorPrompts, TestLocatorEchoTypes, Values(2, 3, 5, 6));

TEST_F(TestGraphicalInput, fillsTheLocatorRectangleWithSpecifiedAttributes)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gdefloc setup{5, {10, 90, 10, 90}, initial.position};
    setup.rectangleEcho = GLOC_ECHO_FILL;
    setup.fillEcho = {GECHO_SPECIFIED, {GSOLID, 1, 1}, 1,
        GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    workstation->script.events = {motion, {gks::InputEventKind::Trigger, {}}};
    Gqloc measure{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &measure));

    ASSERT_EQ(2u, workstation->script.echoes.size());
    ASSERT_TRUE(workstation->script.echoes.front());
    const gks::InputEcho &echo = *workstation->script.echoes.front();
    ASSERT_EQ(1u, echo.rectangles.size());
    EXPECT_EQ(GSOLID, echo.rectangles.front().fill.interior);
    EXPECT_FLOAT_EQ(25, echo.rectangles.front().rectangle.ul.x);
    EXPECT_FLOAT_EQ(60, echo.rectangles.front().rectangle.ul.y);
}

class TestStrokeEchoMode : public TestGraphicalInput, public WithParamInterface<Gimode> {};

TEST_P(TestStrokeEchoMode, usesOneViewportForTheEntireEchoedStroke)
{
    Glimit device{0, 100, 0, 100};
    Glimit low{0.125f, 0.875f, 0.125f, 0.875f};
    Glimit high{0.125f, 0.5f, 0.125f, 0.5f};
    Glimit window{10, 22, 10, 22};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &device));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &low));
    ASSERT_EQ(GERROR_NONE, gsetviewport(2, &high));
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewportinputpri(1, 0, GHIGHER));
    ASSERT_EQ(GERROR_NONE, gsetviewportinputpri(2, 1, GHIGHER));
    const Gdefstroke setup{4, device, 4};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    workstation->script.continuousInput = true;
    const Gimode mode = GetParam();
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, mode, GECHO));
    workstation->script.events = {{gks::InputEventKind::Position, {25, 25}},
        {gks::InputEventKind::Position, {75, 75}}, {gks::InputEventKind::Trigger, {}}};
    workstation->script.echoes.clear();
    Gpoint points[4]{};
    Gqstroke measure{};

    if (mode == GREQUEST)
    {
        ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, numOf(points), &measure));
    }
    else if (mode == GSAMPLE)
    {
        ASSERT_EQ(GERROR_NONE, gsamplestroke(wsId, 1, points, numOf(points), &measure));
    }
    else
    {
        Gevent event{};
        ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
        ASSERT_EQ(GISTROKE, event.inputClass);
        ASSERT_EQ(GERROR_NONE, ggetstroke(points, numOf(points), &measure));
    }

    ASSERT_EQ(2u, measure.count);
    EXPECT_EQ(1, measure.transform);
    EXPECT_FLOAT_EQ(12, points[0].x);
    EXPECT_FLOAT_EQ(20, points[1].x);
    const auto echo = std::find_if(workstation->script.echoes.rbegin(), workstation->script.echoes.rend(),
        [](const std::optional<gks::InputEcho> &frame) { return frame && !frame->paths.empty(); });
    ASSERT_NE(workstation->script.echoes.rend(), echo);
    const std::vector<Gpoint> &path = (*echo)->paths.front().points;
    ASSERT_EQ(2u, path.size());
    EXPECT_FLOAT_EQ(25, path.front().x);
    EXPECT_FLOAT_EQ(75, path.back().x);
}

INSTANTIATE_TEST_SUITE_P(StrokeModes, TestStrokeEchoMode, Values(GREQUEST, GSAMPLE, GEVENT));

class TestValuatorPrompt : public TestGraphicalInput, public WithParamInterface<Gint> {};

TEST_P(TestValuatorPrompt, displaysTheSameMeasureThatRequestReturns)
{
    const Gint pet = GetParam();
    const Gdefval setup{pet, {10, 90, 10, 90}, 6, 2, 10};
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 1, &setup));
    workstation->script.events = {{gks::InputEventKind::Position, {90, 50}},
        {gks::InputEventKind::Trigger, {}}};
    Gqval result{};

    ASSERT_EQ(GERROR_NONE, greqval(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(10, result.value);
    ASSERT_EQ(3u, workstation->script.echoes.size());
    ASSERT_TRUE(workstation->script.echoes[0]);
    ASSERT_TRUE(workstation->script.echoes[1]);
    EXPECT_FALSE(workstation->script.echoes[2]);
    if (pet == 2)
    {
        EXPECT_FLOAT_EQ(50, workstation->script.echoes[0]->paths.at(1).points.at(0).x);
        EXPECT_FLOAT_EQ(90, workstation->script.echoes[1]->paths.at(1).points.at(0).x);
    }
    else
    {
        EXPECT_EQ("6", workstation->script.echoes[0]->labels.at(0).text);
        EXPECT_EQ("10", workstation->script.echoes[1]->labels.at(0).text);
    }
}

INSTANTIATE_TEST_SUITE_P(ValuatorPrompts, TestValuatorPrompt, Values(2, 3));

TEST_F(TestGraphicalInput, skipsDisabledChoiceAlternatives)
{
    Gint prompts[]{1, 0, 1};
    Gdefchoice setup{2, {0, 100, 0, 100}, 3};
    setup.prompts = prompts;
    ASSERT_EQ(GERROR_NONE, ginitchoice(wsId, 1, 0, &setup));
    prompts[1] = 1;
    workstation->script.events = {{gks::InputEventKind::Key, {}, '2'},
        {gks::InputEventKind::Trigger, {}}};
    Gchoice result{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &result));

    EXPECT_EQ(GC_NOCHOICE, result.status);
}

TEST_F(TestGraphicalInput, selectsAnOwnedStringFromTheChoiceMenu)
{
    Gchar first[]{"first"};
    const Gchar *labels[]{first, "second"};
    Gdefchoice setup{3, {0, 100, 0, 100}, 2};
    setup.strings = labels;
    ASSERT_EQ(GERROR_NONE, ginitchoice(wsId, 1, 0, &setup));
    first[0] = 'x';
    workstation->script.events = {{gks::InputEventKind::Position, {25, 75}},
        {gks::InputEventKind::Trigger, {}}};
    Gchoice result{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &result));

    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(1, result.choice);
    ASSERT_TRUE(workstation->script.echoes.front());
    EXPECT_NE(std::string::npos, workstation->script.echoes.front()->labels.front().text.find("first"));
}

TEST_F(TestGraphicalInput, choosesTheFirstExactTypedMatch)
{
    const Gchar *labels[]{"red", "green", "red"};
    Gdefchoice setup{4, {0, 100, 0, 100}, 3};
    setup.strings = labels;
    ASSERT_EQ(GERROR_NONE, ginitchoice(wsId, 1, 0, &setup));
    workstation->script.events = {{gks::InputEventKind::Key, {}, 'r'},
        {gks::InputEventKind::Key, {}, 'e'}, {gks::InputEventKind::Key, {}, 'd'},
        {gks::InputEventKind::Trigger, {}}};
    Gchoice result{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &result));

    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(1, result.choice);
}

class TestSegmentChoiceMenu : public TestGraphicalInput
{
protected:
    static constexpr Gint menu = 42;
    static constexpr Gint leftIdentifier = 31;
    static constexpr Gint rightIdentifier = 72;
    const Glimit area{10, 90, 30, 70};

    void createMenu()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gcreateseg(menu));
        Gpoint left[]{{0.25f, 0.25f}, {0.25f, 0.75f}};
        Gpoint right[]{{0.75f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gsetpickid(leftIdentifier));
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(left), left));
        ASSERT_EQ(GERROR_NONE, gsetpickid(rightIdentifier));
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(right), right));
        ASSERT_EQ(GERROR_NONE, gcloseseg());

        const Gint identifiers[]{rightIdentifier, leftIdentifier};
        Gdefchoice setup{5, area, 2};
        setup.menuSegment = menu;
        setup.pickIdentifiers = identifiers;
        ASSERT_EQ(GERROR_NONE, ginitchoice(wsId, 1, 0, &setup));
    }
};

TEST_F(TestSegmentChoiceMenu, selectsByPickIdentifierAfterDeletingTheSource)
{
    createMenu();
    ASSERT_EQ(GERROR_NONE, gdelseg(menu));
    workstation->script.events = {{gks::InputEventKind::Position, {30, 50}},
        {gks::InputEventKind::Trigger, {}}};
    Gchoice result{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &result));

    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(2, result.choice);
}

TEST_F(TestSegmentChoiceMenu, mapsTheUnitSquareOntoTheEntireEchoArea)
{
    createMenu();
    workstation->script.events = {{gks::InputEventKind::Trigger, {}}};
    Gchoice result{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &result));

    ASSERT_FALSE(workstation->script.echoes.empty());
    const std::optional<gks::InputEcho> &frame = workstation->script.echoes.front();
    ASSERT_TRUE(frame);
    ASSERT_EQ(2u, frame->paths.size());
    const std::vector<Gpoint> &left = frame->paths.front().points;
    ASSERT_EQ(2u, left.size());
    EXPECT_FLOAT_EQ(30, left.front().x);
    EXPECT_FLOAT_EQ(40, left.front().y);
    EXPECT_FLOAT_EQ(60, left.back().y);
    ASSERT_TRUE(workstation->script.echoes.back() == std::nullopt);
}

class TestPickPrompt : public TestGraphicalInput, public WithParamInterface<Gint>
{
protected:
    const Glimit area{0, 100, 0, 100};

    void createScene()
    {
        Glimit viewport = area;
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gcreateseg(17));
        Gpoint picked[]{{0.1f, 0.25f}, {0.7f, 0.25f}};
        Gpoint grouped[]{{0.2f, 0.5f}, {0.7f, 0.5f}};
        Gpoint unrelated[]{{0.2f, 0.75f}, {0.7f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gsetpickid(4));
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(picked), picked));
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(grouped), grouped));
        ASSERT_EQ(GERROR_NONE, gsetpickid(9));
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(unrelated), unrelated));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        const Gfloat shift[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
        ASSERT_EQ(GERROR_NONE, gsetsegtran(17, shift));
        ASSERT_EQ(GERROR_NONE, gsetdet(17, GDETECTABLE));
        const Gpick initial{};
        const Gdefpick setup{GetParam(), {30, 90, 10, 90}};
        ASSERT_EQ(GERROR_NONE, ginitpick(wsId, 1, &initial, &setup));
        workstation->script.events = {{gks::InputEventKind::Position, {40, 25}},
            {gks::InputEventKind::Trigger, {}}};
    }
};

TEST_P(TestPickPrompt, brieflyHighlightsTheSelectedScope)
{
    createScene();
    Gqpick picked{};

    ASSERT_EQ(GERROR_NONE, greqpick(wsId, 1, &picked));

    ASSERT_EQ(2u, workstation->script.echoes.size());
    const std::optional<gks::InputEcho> &frame = workstation->script.echoes.front();
    ASSERT_TRUE(frame);
    ASSERT_EQ(static_cast<std::size_t>(GetParam()), frame->paths.size());
    EXPECT_FLOAT_EQ(30, frame->paths[0].points.front().x);
    EXPECT_FLOAT_EQ(82.5f, frame->paths[0].points.back().x);
    EXPECT_FALSE(workstation->script.echoes[1]);
}

TEST_P(TestPickPrompt, keepsThePickReportWithEchoDisabled)
{
    createScene();
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GREQUEST, GNOECHO));
    Gqpick picked{};

    ASSERT_EQ(GERROR_NONE, greqpick(wsId, 1, &picked));

    ASSERT_EQ(GP_OK, picked.status);
    EXPECT_EQ(17, picked.pick.segment);
    EXPECT_EQ(4, picked.pick.identifier);
    EXPECT_TRUE(std::none_of(workstation->script.echoes.begin(), workstation->script.echoes.end(),
        [](const std::optional<gks::InputEcho> &echo) { return echo.has_value(); }));
}

INSTANTIATE_TEST_SUITE_P(PickPrompts, TestPickPrompt, Values(1, 2, 3));

TEST_F(TestGraphicalInput, showsTheInitialValuatorPromptOnEnteringSampleMode)
{
    const Gdefval setup{3, {10, 90, 10, 90}, 6, 2, 10};
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 1, &setup));
    workstation->script.continuousInput = true;

    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GSAMPLE, GECHO));

    ASSERT_FALSE(workstation->script.echoes.empty());
    const std::optional<gks::InputEcho> &frame = workstation->script.echoes.back();
    ASSERT_TRUE(frame);
    ASSERT_EQ(1u, frame->labels.size());
    EXPECT_EQ("6", frame->labels.front().text);
}

TEST_F(TestGraphicalInput, removesAChoicePromptWhenSwitchingToNoEcho)
{
    const Gchar *labels[]{"first", "second"};
    Gdefchoice setup{3, {10, 90, 10, 90}, 2};
    setup.strings = labels;
    ASSERT_EQ(GERROR_NONE, ginitchoice(wsId, 1, 0, &setup));
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GECHO));
    ASSERT_TRUE(workstation->script.echoes.back());

    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GNOECHO));

    EXPECT_FALSE(workstation->script.echoes.back());
}

class TestStrokePromptChecks : public TestGraphicalInput
{
protected:
    Glimit viewport{0, 100, 0, 100};

    void SetUp() override
    {
        TestGraphicalInput::SetUp();
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }
};

TEST_F(TestStrokePromptChecks, showsTheDigitalStrokePosition)
{
    const Gdefstroke setup{2, viewport, 4};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    workstation->script.events = {{gks::InputEventKind::Position, {25, 50}},
        {gks::InputEventKind::Trigger, {}}};
    Gpoint points[4]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, numOf(points), &result));

    ASSERT_EQ(2u, workstation->script.echoes.size());
    const std::optional<gks::InputEcho> &frame = workstation->script.echoes.front();
    ASSERT_TRUE(frame);
    ASSERT_EQ(1u, frame->labels.size());
    EXPECT_EQ("25, 50", frame->labels.front().text);
}

TEST_F(TestStrokePromptChecks, echoesEveryStrokePointWithAMarker)
{
    const Gdefstroke setup{3, viewport, 4};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    workstation->script.events = {{gks::InputEventKind::Position, {25, 25}},
        {gks::InputEventKind::Position, {75, 75}}, {gks::InputEventKind::Trigger, {}}};
    Gpoint points[4]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, numOf(points), &result));

    ASSERT_EQ(3u, workstation->script.echoes.size());
    ASSERT_TRUE(workstation->script.echoes[0]);
    ASSERT_TRUE(workstation->script.echoes[1]);
    const std::size_t first = workstation->script.echoes[0]->paths.size();
    EXPECT_GT(first, 0u);
    EXPECT_EQ(2 * first, workstation->script.echoes[1]->paths.size());
}

TEST_F(TestStrokePromptChecks, replacesStrokePointsAtTheConfiguredEditingPosition)
{
    Gdefstroke setup{4, viewport, 4};
    setup.editingPosition = 1;
    const Gpoint initial[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, initial, numOf(initial), &setup));
    workstation->script.events = {{gks::InputEventKind::Position, {50, 50}},
        {gks::InputEventKind::Trigger, {}}};
    Gpoint points[4]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, numOf(points), &result));

    ASSERT_EQ(2u, result.count);
    EXPECT_FLOAT_EQ(0.5f, points[0].x);
    EXPECT_FLOAT_EQ(0.75f, points[1].x);
}

TEST_F(TestStrokePromptChecks, suppressesStrokePointsWithinTheSpatialInterval)
{
    Gdefstroke setup{4, viewport, 4};
    setup.interval = {0.1f, 0.1f};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    workstation->script.events = {{gks::InputEventKind::Position, {25, 25}},
        {gks::InputEventKind::Position, {26, 26}}, {gks::InputEventKind::Position, {50, 25}},
        {gks::InputEventKind::Trigger, {}}};
    Gpoint points[4]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, numOf(points), &result));

    ASSERT_EQ(2u, result.count);
    EXPECT_FLOAT_EQ(0.5f, points[1].x);
}

TEST_F(TestGraphicalInput, reportsTheGraphicalPromptCapabilitiesInDefaultInquiries)
{
    Gdefloc locator{};
    Gdefstroke stroke{};
    Gdefval valuator{};
    Gdefchoice choice{};
    Gdefpick pick{};

    ASSERT_EQ(GERROR_NONE, ginqdefloc(workstationType(), 1, &locator));
    ASSERT_EQ(GERROR_NONE, ginqdefstroke(workstationType(), 1, &stroke));
    ASSERT_EQ(GERROR_NONE, ginqdefval(workstationType(), 1, &valuator));
    ASSERT_EQ(GERROR_NONE, ginqdefchoice(workstationType(), 1, &choice));
    ASSERT_EQ(GERROR_NONE, ginqdefpick(workstationType(), 1, &pick));

    EXPECT_EQ(0x3fu, locator.supportedPromptEchoTypes);
    EXPECT_EQ(0x0fu, stroke.supportedPromptEchoTypes);
    EXPECT_EQ(0x07u, valuator.supportedPromptEchoTypes);
    EXPECT_EQ(0x1fu, choice.supportedPromptEchoTypes);
    EXPECT_EQ(0x07u, pick.supportedPromptEchoTypes);
}

TEST_F(TestGraphicalInput, preservesTheChoiceCapabilitiesInDeviceState)
{
    const Gint enabled[]{1, 1};
    Gdefchoice setup{2, {10, 90, 10, 90}, 2};
    setup.prompts = enabled;
    ASSERT_EQ(GERROR_NONE, ginitchoice(wsId, 1, 1, &setup));
    Gint initialChoice = 0;
    Gdefchoice state{};

    ASSERT_EQ(GERROR_NONE, ginqchoicest(wsId, 1, &initialChoice, &state));

    EXPECT_EQ(0x1fu, state.supportedPromptEchoTypes);
}

TEST_F(TestGraphicalInput, advertisesRubberBandLocatorEcho)
{
    Gdefloc setup{};

    ASSERT_EQ(GERROR_NONE, ginqdefloc(graphicalWorkstationType, 1, &setup));

    EXPECT_NE(0u, setup.supportedPromptEchoTypes & (1u << 3));
}

TEST_F(TestGraphicalInput, drawsRubberBandOutsideRetainedOutputInRequestMode)
{
    initializeRubberBand();
    workstation->script.events = {motion, {gks::InputEventKind::Trigger, {}}};
    Gqloc measure{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &measure));

    ASSERT_EQ(2u, workstation->script.echoes.size());
    ASSERT_TRUE(workstation->script.echoes.front());
    expectRubberBand(*workstation->script.echoes.front());
    EXPECT_FALSE(workstation->script.echoes.back());
    EXPECT_TRUE(workstation->lines.empty());
}

TEST_F(TestGraphicalInput, drawsAndClearsRubberBandWhenLeavingSampleMode)
{
    initializeRubberBand();
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    workstation->script.events = {motion};
    workstation->script.echoes.clear();
    Gloc measure{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &measure));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GECHO));

    ASSERT_EQ(2u, workstation->script.echoes.size());
    ASSERT_TRUE(workstation->script.echoes.front());
    expectRubberBand(*workstation->script.echoes.front());
    EXPECT_FALSE(workstation->script.echoes.back());
}

TEST_F(TestGraphicalInput, drawsRubberBandBeforeAQueuedLocatorReport)
{
    initializeRubberBand();
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));
    workstation->script.events = {motion, {gks::InputEventKind::Trigger, {}}};
    workstation->script.echoes.clear();
    Gevent event{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));

    EXPECT_EQ(GLOCATOR, event.inputClass);
    ASSERT_EQ(1u, workstation->script.echoes.size());
    ASSERT_TRUE(workstation->script.echoes.front());
    expectRubberBand(*workstation->script.echoes.front());
}

TEST_F(TestGraphicalInput, clearsRubberBandOnRequestBreak)
{
    initializeRubberBand();
    workstation->script.events = {motion, {gks::InputEventKind::Break, {}}};
    Gqloc measure{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &measure));

    ASSERT_EQ(GNONE, measure.status);
    ASSERT_EQ(2u, workstation->script.echoes.size());
    EXPECT_FALSE(workstation->script.echoes.back());
}

TEST_F(TestGraphicalInput, samplesLocatorUsingTheCurrentDeferredViewport)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit initialViewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &initialViewport));
    Gpoint line[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GBNIG, GSUPPRESSED));
    Glimit deferredViewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &deferredViewport));
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {motion, motion};
    Gloc pending{}, applied{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &pending));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &applied));

    EXPECT_FLOAT_EQ(0.75f, pending.position.x);
    EXPECT_FLOAT_EQ(0.375f, applied.position.x);
}
#endif

class TestAdditionalNormalization : public TestPolylineDispatch,
    public WithParamInterface<Gint>
{
};

TEST_P(TestAdditionalNormalization, mapsOutputThroughTheSelectedTransform)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    const Gint selected = GetParam();
    Glimit window{0, 2, 0, 2};
    Glimit viewport{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(selected, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewport(selected, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(selected));
    Gpoint points[]{{0, 0}, {2, 2}};

    const Gint result = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, workstation->lines.size());
    EXPECT_FLOAT_EQ(0.25f, workstation->lines[0].points.front().x);
    EXPECT_FLOAT_EQ(0.75f, workstation->lines[0].points.back().x);
}

INSTANTIATE_TEST_SUITE_P(Transform, TestAdditionalNormalization, Range(3, 11));

TEST_F(TestPolylineDispatch, mapsTheHighestPriorityContainingViewport)
{
    Glimit device{0, 200, 0, 100};
    Glimit viewport{0.25f, 0.75f, 0.25f, 0.75f};
    Glimit window{10, 20, 30, 40};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &device));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetviewport(2, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetwindow(2, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewportinputpri(1, 0, GHIGHER));
    ASSERT_EQ(GERROR_NONE, gsetviewportinputpri(2, 1, GHIGHER));

    const Gloc input = gks::mapInputPosition(wsId, {50, 50});

    EXPECT_EQ(2, input.transform);
    EXPECT_FLOAT_EQ(15, input.position.x);
    EXPECT_FLOAT_EQ(35, input.position.y);
}

TEST_F(TestPolylineDispatch, mapsAnInputPointOutsideTheRaisedViewportThroughIdentity)
{
    Glimit device{0, 100, 0, 100};
    Glimit viewport{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &device));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetviewportinputpri(1, 0, GHIGHER));

    const Gloc input = gks::mapInputPosition(wsId, {10, 20});

    EXPECT_EQ(0, input.transform);
    EXPECT_FLOAT_EQ(0.1f, input.position.x);
    EXPECT_FLOAT_EQ(0.2f, input.position.y);
}

TEST_F(TestPolylineDispatch, requestsTheTriggeredLocatorMeasure)
{
    Glimit device{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &device));
    workstation->script.events = {{gks::InputEventKind::Position, {75, 25}},
        {gks::InputEventKind::Trigger, {}}};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(0, result.loc.transform);
    EXPECT_FLOAT_EQ(0.75f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.25f, result.loc.position.y);
}

TEST_F(TestPolylineDispatch, reportsLocatorBreakWithoutAMeasure)
{
    workstation->script.events = {{gks::InputEventKind::Break, {}}};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNONE, result.status);
}

TEST_F(TestPolylineDispatch, selectsOneViewportForTheCompleteStroke)
{
    Glimit device{0, 100, 0, 100};
    Glimit viewport{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &device));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetviewportinputpri(1, 0, GHIGHER));
    workstation->script.events = {{gks::InputEventKind::Position, {50, 50}},
        {gks::InputEventKind::Position, {90, 80}}, {gks::InputEventKind::Trigger, {}}};
    Gpoint points[4]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, points, numOf(points), &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    ASSERT_EQ(2u, result.count);
    EXPECT_EQ(0, result.transform);
    EXPECT_FLOAT_EQ(0.5f, points[0].x);
    EXPECT_FLOAT_EQ(0.9f, points[1].x);
}

TEST_F(TestPolylineDispatch, capsTheStrokeAtTheDeviceBufferSize)
{
    const Gdefstroke setup{1, {0, 100, 0, 100}, 1};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    workstation->script.events = {{gks::InputEventKind::Position, {10, 10}},
        {gks::InputEventKind::Position, {20, 20}}, {gks::InputEventKind::Trigger, {}}};
    Gpoint points[2]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, points, numOf(points), &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(1u, result.count);
}

TEST_F(TestPolylineDispatch, requestsTheInitialValuatorValue)
{
    const Gdefval setup{1, {0, 100, 0, 100}, 2, 0, 10};
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 1, &setup));
    workstation->script.events = {{gks::InputEventKind::Trigger, {}}};
    Gqval result{};

    const Gint status = greqval(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(2, result.value);
}

TEST_F(TestPolylineDispatch, adjustsTheValuatorWithinItsRange)
{
    const Gdefval setup{1, {0, 100, 0, 100}, 2, 0, 10};
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 1, &setup));
    workstation->script.events = {{gks::InputEventKind::Position, {75, 50}},
        {gks::InputEventKind::Trigger, {}}};
    Gqval result{};

    const Gint status = greqval(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(7.5f, result.value);
}

TEST_F(TestPolylineDispatch, requestsTheSelectedChoice)
{
    workstation->script.events = {{gks::InputEventKind::Key, {}, '3'},
        {gks::InputEventKind::Trigger, {}}};
    Gchoice result{};

    const Gint status = greqchoice(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(3, result.choice);
}

class TestChoiceWithoutSelection : public TestPolylineDispatch,
    public WithParamInterface<gks::InputEventKind>
{
};

TEST_P(TestChoiceWithoutSelection, distinguishesNoChoiceFromBreak)
{
    workstation->script.events = {{GetParam(), {}}};
    Gchoice result{};

    const Gint status = greqchoice(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GetParam() == gks::InputEventKind::Break ? GC_NONE : GC_NOCHOICE,
        result.status);
}

INSTANTIATE_TEST_SUITE_P(Choice, TestChoiceWithoutSelection,
    Values(gks::InputEventKind::Trigger, gks::InputEventKind::Break),
    [](const TestParamInfo<gks::InputEventKind> &info) {
        return info.param == gks::InputEventKind::Break ? "Break" : "NoChoice";
    });

TEST_F(TestPolylineDispatch, editsStringAtTheInitialCursor)
{
    const Gdefstring setup{1, {0, 100, 0, 100}, 72, 2};
    ASSERT_EQ(GERROR_NONE, ginitstring(wsId, 1, "ac", &setup));
    workstation->script.events = {{gks::InputEventKind::Key, {}, 'b'},
        {gks::InputEventKind::Trigger, {}}};
    Gchar output[8]{};
    Gistat status = GNONE;

    const Gint result = greqstring(wsId, 1, output, sizeof(output), &status);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(GOK, status);
    EXPECT_STREQ("abc", output);
}

TEST_F(TestPolylineDispatch, boundsStringEditingByDeviceCapacity)
{
    const Gdefstring setup{1, {0, 100, 0, 100}, 2, 3};
    ASSERT_EQ(GERROR_NONE, ginitstring(wsId, 1, "ab", &setup));
    workstation->script.events = {{gks::InputEventKind::Key, {}, 'c'},
        {gks::InputEventKind::Trigger, {}}};
    Gchar output[8]{};
    Gistat status = GNONE;

    const Gint result = greqstring(wsId, 1, output, sizeof(output), &status);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_STREQ("ab", output);
}

TEST_F(TestPolylineDispatch, ownsTheInitialString)
{
    char initial[] = "abc";
    const Gdefstring setup{1, {0, 100, 0, 100}, 72, 2};
    ASSERT_EQ(GERROR_NONE, ginitstring(wsId, 1, initial, &setup));
    initial[0] = 'z';
    char value[8]{};
    Gdefstring state{};

    const Gint result = ginqstringst(wsId, 1, value, sizeof(value), &state);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_STREQ("abc", value);
}

TEST_F(TestPolylineDispatch, setsStringRequestEchoOff)
{
    char initial[1]{};
    Gdefstring state{};

    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GREQUEST, GNOECHO));

    ASSERT_EQ(GERROR_NONE, ginqstringst(wsId, 1, initial, sizeof(initial), &state));
    EXPECT_EQ(GNOECHO, state.echo);
}

TEST_F(TestPolylineDispatch, getsTheCurrentLocatorWithoutConsumingIt)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Position, {90.0f, 180.0f}},
        {gks::InputEventKind::Trigger, {}}};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
    Gloc first{};
    Gloc second{};

    const Gint firstStatus = ggetloc(&first);
    const Gint secondStatus = ggetloc(&second);

    ASSERT_EQ(GERROR_NONE, firstStatus);
    ASSERT_EQ(GERROR_NONE, secondStatus);
    EXPECT_NEAR(0.25f, first.position.x, 0.01f);
    EXPECT_FLOAT_EQ(first.position.x, second.position.x);
}

TEST_F(TestPolylineDispatch, rejectsGetForANonmatchingClass)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Trigger, {}}};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
    Gfloat value{};

    const Gint status = ggetval(&value);

    EXPECT_EQ(GERROR_NO_INPUT_CLASS_IN_REPORT, status);
}

TEST_F(TestPolylineDispatch, retriesGetStrokeWithALargerBuffer)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Position, {10.0f, 20.0f}},
        {gks::InputEventKind::Position, {30.0f, 40.0f}}, {gks::InputEventKind::Trigger, {}}};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
    Gpoint points[2]{};
    Gqstroke measure{};

    const Gint shortStatus = ggetstroke(points, 1, &measure);
    const Gint retryStatus = ggetstroke(points, 2, &measure);

    EXPECT_EQ(GERROR_INITIAL_STROKE_POINTS_EXCEED_BUFFER, shortStatus);
    ASSERT_EQ(GERROR_NONE, retryStatus);
    EXPECT_EQ(2u, measure.count);
}

TEST_F(TestPolylineDispatch, getsTheStringCapturedAtTriggerTime)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Key, {}, 'a'},
        {gks::InputEventKind::Trigger, {}}, {gks::InputEventKind::Key, {}, 'b'}};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
    char value[3]{};

    const Gint status = ggetstring(value, sizeof(value));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_STREQ("a", value);
}

TEST_F(TestPolylineDispatch, reportsMoreEventsFromTheSameTrigger)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Trigger, {}}};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
    Gsimultev more = GNOMORE;

    const Gint status = ginqmoreevents(&more);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GMORE, more);
}

TEST_F(TestPolylineDispatch, excludesEventsFromTheNextTriggerGroup)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Trigger, {}},
        {gks::InputEventKind::Trigger, {}}};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
    Gsimultev more = GMORE;

    const Gint status = ginqmoreevents(&more);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNOMORE, more);
}

TEST_F(TestPolylineDispatch, flushesOnlyReportsFromTheSelectedDevice)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Trigger, {}}};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));

    const Gint status = gflushevents(wsId, GCHOICE, 1);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
    EXPECT_EQ(GISTRING, event.inputClass);
}

TEST_F(TestPolylineDispatch, reportsOverflowWhileStillReturningTheOldestEvent)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events.assign(21, {gks::InputEventKind::Trigger, {}});
    Gevent event{};

    const Gint status = gawaitevent(0.0f, &event);

    EXPECT_EQ(GERROR_INPUT_QUEUE_OVERFLOW, status);
    EXPECT_EQ(GLOCATOR, event.inputClass);
}

TEST_F(TestPolylineDispatch, inquiresTheDeviceThatOverflowedTheQueue)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events.assign(21, {gks::InputEventKind::Trigger, {}});
    Gevent event{};
    ASSERT_EQ(GERROR_INPUT_QUEUE_OVERFLOW, gawaitevent(0.0f, &event));
    Gevent overflow{};

    const Gint status = ginqinputoverflow(&overflow);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(wsId, overflow.wsId);
    EXPECT_EQ(GLOCATOR, overflow.inputClass);
}

TEST(TestInputQueue, rejectsAWholeGroupWhenOnlyOneSlotIsFree)
{
    gks::InputQueue queue;
    for (int index = 0; index < 19; ++index)
    {
        queue.push({{12, 1, GFN_REQUEST_LOCATOR, Gloc{}}});
    }

    queue.push({{12, 1, GFN_REQUEST_LOCATOR, Gloc{}},
        {12, 1, GFN_REQUEST_CHOICE, Gchoice{GC_OK, 3}}});
    int count = 0;
    while (queue.pop())
    {
        ++count;
    }

    EXPECT_EQ(19, count);
}

TEST_F(TestPolylineDispatch, clearsQueuedReportsWhenAWorkstationIdIsReused)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Trigger, {}},
        {gks::InputEventKind::Trigger, {}}};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, "recording", GWSTYPE_TEK4105));
    const Gint status = gawaitevent(0.0f, &event);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNCLASS, event.inputClass);
}

TEST_F(TestPolylineDispatch, resetsContinuousModeWhenTheConnectionFails)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Closed, {}}};
    Gloc measure{};

    const Gint status = gsampleloc(wsId, 1, &measure);

    ASSERT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
    Gdefloc setup{};
    ASSERT_EQ(GERROR_NONE, ginqlocst(wsId, 1, &measure, &setup));
    EXPECT_EQ(GREQUEST, setup.mode);
}

TEST_F(TestPolylineDispatch, awaitsAnAvailableLocatorTrigger)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Position, {90.0f, 180.0f}},
        {gks::InputEventKind::Trigger, {}}};
    Gevent event{};

    const Gint status = gawaitevent(0.0f, &event);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GLOCATOR, event.inputClass);
    EXPECT_EQ(wsId, event.wsId);
    EXPECT_EQ(1, event.device);
}

TEST_F(TestPolylineDispatch, returnsNoEventAtTimeout)
{
    Gevent event{wsId, 1, GLOCATOR};

    const Gint status = gawaitevent(0.001f, &event);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNCLASS, event.inputClass);
}

TEST_F(TestPolylineDispatch, rejectsANegativeEventTimeout)
{
    Gevent event{};

    const Gint status = gawaitevent(-1.0f, &event);

    EXPECT_EQ(GERROR_INVALID_TIMEOUT, status);
}

TEST_F(TestPolylineDispatch, samplesEditedStringWithoutATrigger)
{
    workstation->script.continuousInput = true;
    Gdefstring initial{1, {0, 100, 0, 100}, 72, 2};
    ASSERT_EQ(GERROR_NONE, ginitstring(wsId, 1, "ac", &initial));
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Key, {}, 'b'}};
    char value[4]{};

    const Gint status = gsamplestring(wsId, 1, value, sizeof(value));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_STREQ("abc", value);
}

TEST_F(TestPolylineDispatch, preservesStringWhenSampleBufferIsTooSmall)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Key, {}, 'x'}};
    char value[1]{'z'};

    const Gint status = gsamplestring(wsId, 1, value, sizeof(value));

    EXPECT_EQ(GERROR_STRING_EXCEEDS_BUFFER, status);
    EXPECT_EQ('z', value[0]);
}

TEST_F(TestPolylineDispatch, samplesAChoiceWithoutATrigger)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Key, {}, '3'}};
    Gchoice value{};

    const Gint status = gsamplechoice(wsId, 1, &value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GC_OK, value.status);
    EXPECT_EQ(3, value.choice);
}

TEST_F(TestPolylineDispatch, samplesNoChoiceAfterAnInvalidKey)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Key, {}, 'x'}};
    Gchoice value{};

    const Gint status = gsamplechoice(wsId, 1, &value);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GC_NOCHOICE, value.status);
}

TEST_F(TestPolylineDispatch, samplesAValuatorWhileTyping)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Key, {}, '.'},
        {gks::InputEventKind::Key, {}, '5'}};
    Gfloat value = -1.0f;

    const Gint status = gsampleval(wsId, 1, &value);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.5f, value);
}

TEST_F(TestPolylineDispatch, samplesAStrokeWithoutATrigger)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Position, {90.0f, 180.0f}}};
    Gpoint point{};
    Gqstroke result{};

    const Gint status = gsamplestroke(wsId, 1, &point, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, result.count);
    EXPECT_NEAR(0.25f, point.x, 0.01f);
}

TEST_F(TestPolylineDispatch, samplesLocatorWithoutATrigger)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.events = {{gks::InputEventKind::Position, {90.0f, 180.0f}}};
    Gloc result{};

    const Gint status = gsampleloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NEAR(0.25f, result.position.x, 0.01f);
    EXPECT_NEAR(0.5f, result.position.y, 0.01f);
}

TEST_F(TestPolylineDispatch, samplesInitialLocatorWhenIdle)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    Gloc result{};

    const Gint status = gsampleloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.5f, result.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.position.y);
}

TEST_F(TestPolylineDispatch, changesToSampleMode)
{
    workstation->script.continuousInput = true;
    Gloc initial{};
    Gdefloc state{};

    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));

    ASSERT_EQ(GERROR_NONE, ginqlocst(wsId, 1, &initial, &state));
    EXPECT_EQ(GSAMPLE, state.mode);
}

TEST_F(TestPolylineDispatch, keepsModeAfterBackendRejectsTransition)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    workstation->script.continuousInput = false;
    Gloc initial{};
    Gdefloc state{};

    EXPECT_EQ(GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE, gsetlocmode(wsId, 1, GEVENT, GECHO));

    ASSERT_EQ(GERROR_NONE, ginqlocst(wsId, 1, &initial, &state));
    EXPECT_EQ(GSAMPLE, state.mode);
}

TEST_F(TestPolylineDispatch, rejectsInitializationInEventMode)
{
    workstation->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));
    Gloc initial{};
    Gdefloc setup{1, {0, 100, 0, 100}, {0.5f, 0.5f}};

    const Gint result = ginitloc(wsId, 1, &initial, &setup);

    EXPECT_EQ(GERROR_INPUT_DEVICE_NOT_REQUEST_MODE, result);
}

TEST_F(TestPolylineDispatch, rejectsEventModeUntilSupported)
{
    const Gint result = gsetlocmode(wsId, 1, GEVENT, GECHO);

    EXPECT_EQ(GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE, result);
}

TEST_F(TestPolylineDispatch, rejectsInputOnAnOutputOnlyConnection)
{
    workstation->interactiveInput = false;
    Gdefstring setup{1, {0, 100, 0, 100}, 72, 1};

    const Gint result = ginitstring(wsId, 1, "", &setup);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

class TestDevicePixelRead : public TestPolylineDispatch
{
protected:
    Gint read(const Gpixelread &request, Gint *pixels, Gint capacity, Gint *required)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        Gescout output{};
        output.extension = pixels;
        return gescape(GESC_DISPLAY_READ_PIXELS, &input, capacity, pixels ? &output : nullptr, required);
    }

    const Gpixelread region{{1, 3}, {2, 2}, GPIXEL_INDEX};
};

TEST_F(TestDevicePixelRead, returnsDevicePixelsInTopToBottomOrder)
{
    workstation->readablePixels = true;
    Gint pixels[4]{};

    const Gint result = read(region, pixels, sizeof(pixels), nullptr);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ((std::vector<Gint>{31, 32, 21, 22}),
        (std::vector<Gint>{std::begin(pixels), std::end(pixels)}));
}

TEST_F(TestDevicePixelRead, discoversBufferSizeWithoutPresentingThePicture)
{
    workstation->readablePixels = true;
    Gint required = 0;

    const Gint result = read(region, nullptr, 0, &required);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(4 * sizeof(Gint), required);
    EXPECT_EQ(0, workstation->updates);
}

TEST_F(TestDevicePixelRead, rejectsAnUndersizedBuffer)
{
    workstation->readablePixels = true;
    Gint pixels[3]{-1, -1, -1};
    Gint required = 0;

    const Gint result = read(region, pixels, sizeof(pixels), &required);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, result);
    EXPECT_EQ(4 * sizeof(Gint), required);
    EXPECT_EQ((std::vector<Gint>{-1, -1, -1}),
        (std::vector<Gint>{std::begin(pixels), std::end(pixels)}));
}

TEST_F(TestDevicePixelRead, rejectsARegionOutsideTheRaster)
{
    workstation->readablePixels = true;
    const Gpixelread outside{{1, 0}, {2, 2}, GPIXEL_INDEX};
    Gint required = 0;

    const Gint result = read(outside, nullptr, 0, &required);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, result);
}

TEST_F(TestDevicePixelRead, reportsUnavailableRasterData)
{
    Gint required = 0;

    const Gint result = read(region, nullptr, 0, &required);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, result);
}

TEST_F(TestPolylineDispatch, rejectsPixelInquiriesWithoutReadback)
{
    Gpoint point{};
    Gint color = 57;

    const Gint result = ginqpixel(wsId, &point, &color);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, result);
    EXPECT_EQ(57, color);
    EXPECT_TRUE(g_recordedErrors.empty());
}

TEST_F(TestPolylineDispatch, usesInclusiveRoundedPixelDimensions)
{
    workstation->readablePixels = true;
    const Grect rectangle{{0.0f, 5.6f / 359.0f}, {7.1f / 359.0f, 0.0f}};
    Gipoint dimensions{};

    const Gint result = ginqpixelarraydim(wsId, &rectangle, &dimensions);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(8, dimensions.x);
    EXPECT_EQ(7, dimensions.y);
}

TEST_F(TestPolylineDispatch, marksOutsidePixelsInTopToBottomOrder)
{
    workstation->readablePixels = true;
    const Gpoint upperLeft{-1.0f / 359.0f, 1.0f / 359.0f};
    const Gipoint dimensions{3, 2};
    Gint colors[6]{};
    Gpxarray array{GABSENT, colors};

    const Gint result = ginqpixelarray(wsId, &upperLeft, &dimensions, 6, &array);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GPRESENT, array.covalid);
    EXPECT_EQ((std::vector<Gint>{-1, 10, 11, -1, 0, 1}),
        (std::vector<Gint>{std::begin(colors), std::end(colors)}));
}

TEST_F(TestPolylineDispatch, pixelQueriesUseTheCurrentWorkstationMapping)
{
    workstation->readablePixels = true;
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const Gpoint point{1.0f / 359.0f, 0.0f};
    Gint color = -1;

    const Gint result = ginqpixel(wsId, &point, &color);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1, color);
}

TEST_F(TestPolylineDispatch, emergencyClosesAnActiveWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    const Gint result = gemergencyclosegks();

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GGKCL, getGksOpState());

    EXPECT_EQ(GERROR_NONE, gopengks(stderr, 0));
}

TEST_F(TestPolylineDispatch, rejectsMetafileReadOnAnOutputWorkstation)
{
    Ggksmit item{};

    const Gint result = ggetgksm(wsId, &item);

    EXPECT_TRUE(expectError(result, GERROR_WS_NOT_MI, GFN_GET_METAFILE_ITEM_TYPE));
}

TEST_F(TestPolylineDispatch, inquiresAnActiveWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gwsstate state{};

    const Gint result = ginqwsst(wsId, &state);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GACTIVE, state);
}

TEST_F(TestPolylineDispatch, appliesAnAllowedPendingRegeneration)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint result = gsetdeferst(wsId, GASTI, GALLOWED);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(2u, workstation->lines.size());
    EXPECT_EQ(64, workstation->lines.back().transform.v.xmax);
}

class TestOutputDeferral : public TestPolylineDispatch,
    public WithParamInterface<Gdefmode>
{
};

TEST_P(TestOutputDeferral, schedulesPolylinePresentation)
{
    const Gdefmode mode = GetParam();
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, mode, GSUPPRESSED));
    Gpoint line[]{{0.1f, 0.1f}, {0.9f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(line), line));

    EXPECT_EQ(mode == GASAP ? 1 : 0, workstation->updates);
}

INSTANTIATE_TEST_SUITE_P(Modes, TestOutputDeferral,
    Values(GASAP, GBNIG, GBNIL, GASTI));

TEST_F(TestPolylineDispatch, inquiresTheSelectedDeferralMode)
{
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GBNIL, GSUPPRESSED));
    Gwsdus state{};

    const Gint result = ginqwsdeferupdatest(wsId, &state);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GBNIL, state.defmode);
}

TEST_F(TestPolylineDispatch, inquiresAPendingNewFrame)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gwsdus state{};

    const Gint result = ginqwsdeferupdatest(wsId, &state);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GYES, state.nframe);
}

TEST_F(TestPolylineDispatch, usesBundledLineTypeWithIndividualWidth)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    ASSERT_EQ(GERROR_NONE, gsetlineind(2));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2.5f));
    Gpoint points[]{{0, 0}, {1, 1}};

    const Gint result = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, workstation->lines.size());
    EXPECT_EQ(GLN_DASHED, workstation->lines.front().type);
    EXPECT_FLOAT_EQ(2.5f, workstation->lines.front().widthScale);
}

TEST_F(TestPolylineDispatch, usesBundleOneForAnUnrepresentedLineIndex)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DOTTED));
    ASSERT_EQ(GERROR_NONE, gsetlineind(100));
    Gpoint points[]{{0, 0}, {1, 1}};

    const Gint result = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, workstation->lines.size());
    EXPECT_EQ(GLN_SOLID, workstation->lines.front().type);
}

TEST_F(TestPolylineDispatch, retainsTheRealizedBundleAcrossRegeneration)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    aspects.ln_width = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    ASSERT_EQ(GERROR_NONE, gsetlineind(5));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gsetlineind(2));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint result = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(2u, workstation->lines.size());
    EXPECT_EQ(GLN_SOLID, workstation->lines.back().type);
    EXPECT_FLOAT_EQ(1.0f, workstation->lines.back().widthScale);
}

TEST_F(TestPolylineDispatch, dispatchesTheIndividualLineWidthScale)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2.5f));
    Gpoint points[]{{0, 0}, {1, 1}};

    const Gint status = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, workstation->lines.size());
    EXPECT_FLOAT_EQ(2.5f, workstation->lines.front().widthScale);
}

TEST_F(TestPolylineDispatch, replaysTheWidthScaleBoundAtSubmission)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(3.5f));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(0));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(2u, workstation->lines.size());
    EXPECT_FLOAT_EQ(3.5f, workstation->lines.back().widthScale);
}

TEST_F(TestPolylineDispatch, replaysTheOriginalNormalizedPatternGeometry)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit window{0, 4, 0, 8};
    Glimit viewport{0.25f, 0.75f, 0.125f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    Gpoint size{2, 2};
    Gpoint reference{1, 2};
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
    Gpoint points[]{{0, 0}, {4, 0}, {4, 8}};
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gselntran(0));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&reference));
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&size));
    Glimit workstationViewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &workstationViewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(2u, workstation->fills.size());
    const gks::FillArea &fill = workstation->fills.back();
    EXPECT_FLOAT_EQ(0.25f, fill.patternWidth.x);
    EXPECT_FLOAT_EQ(0.0f, fill.patternWidth.y);
    EXPECT_FLOAT_EQ(0.0f, fill.patternHeight.x);
    EXPECT_FLOAT_EQ(0.125f, fill.patternHeight.y);
    EXPECT_FLOAT_EQ(0.375f, fill.patternReference.x);
    EXPECT_FLOAT_EQ(0.25f, fill.patternReference.y);
}

class TestCellArrayDispatch : public TestPolylineDispatch
{
protected:
    Grect rect{{0.75f, 0.25f}, {0.25f, 0.75f}};
    Gidim dims{3, 2};
    Gint colors[6]{2, 0, 3, 4, 5, 1};
};

TEST_F(TestCellArrayDispatch, rejectsOutputWithoutActiveWorkstation)
{
    const Gint status = gcellarray(&rect, &dims, colors);

    EXPECT_TRUE(expectError(status, GERROR_NOT_STATE_WSAC_SGOP, GFN_CELL_ARRAY));
}

TEST_F(TestCellArrayDispatch, dispatchesRowsWithDirectedNormalizedCorners)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit window{0, 1, 0, 1};
    Glimit viewport{0.125f, 0.625f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));

    const Gint status = gcellarray(&rect, &dims, colors);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, workstation->arrays.size());
    const gks::CellArray &array = workstation->arrays.front();
    EXPECT_EQ(3u, array.dimensions.x_dim);
    EXPECT_EQ(2u, array.dimensions.y_dim);
    EXPECT_EQ(3u, array.rowStride);
    EXPECT_EQ((std::vector<Gint>{2, 0, 3, 4, 5, 1}), array.colors);
    EXPECT_FLOAT_EQ(0.5f, array.rectangle.ul.x);
    EXPECT_FLOAT_EQ(0.375f, array.rectangle.ul.y);
    EXPECT_FLOAT_EQ(0.25f, array.rectangle.lr.x);
    EXPECT_FLOAT_EQ(0.625f, array.rectangle.lr.y);
    ASSERT_TRUE(array.clip.has_value());
    EXPECT_FLOAT_EQ(viewport.xmin, array.clip->xmin);
    EXPECT_FLOAT_EQ(viewport.xmax, array.clip->xmax);
    EXPECT_FLOAT_EQ(viewport.ymin, array.clip->ymin);
    EXPECT_FLOAT_EQ(viewport.ymax, array.clip->ymax);
}

TEST_F(TestCellArrayDispatch, realizesUnavailableColorsAsForeground)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    colors[0] = -1;
    colors[3] = std::numeric_limits<Gint>::max();

    const Gint status = gcellarray(&rect, &dims, colors);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, workstation->arrays.size());
    EXPECT_EQ((std::vector<Gint>{1, 0, 3, 1, 5, 1}), workstation->arrays.front().colors);
}

TEST_F(TestCellArrayDispatch, replayUsesOwnedCells)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcellarray(&rect, &dims, colors));
    colors[0] = 7;
    rect.ul.x = 0;
    dims.x_dim = 1;
    Glimit viewport{0, 32, 0, 32};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(2u, workstation->arrays.size());
    const gks::CellArray &replayed = workstation->arrays.back();
    EXPECT_EQ((std::vector<Gint>{2, 0, 3, 4, 5, 1}), replayed.colors);
    EXPECT_FLOAT_EQ(0.75f, replayed.rectangle.ul.x);
    EXPECT_EQ(3u, replayed.dimensions.x_dim);
    EXPECT_FLOAT_EQ(32.0f, workstation->arrayTransform.v.xmax);
}

TEST_F(TestCellArrayDispatch, replaysArraysInPrimitiveOrder)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcellarray(&rect, &dims, colors));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    workstation->drawOrder.clear();
    Glimit viewport{0, 32, 0, 32};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<GFunction>{GFN_POLYLINE, GFN_CELL_ARRAY, GFN_POLYLINE}),
        workstation->drawOrder);
}

class TestNullCellArray : public TestCellArrayDispatch, public testing::WithParamInterface<int>
{
};

TEST_P(TestNullCellArray, rejectsMissingInput)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    const Gint status = gcellarray(GetParam() == 0 ? nullptr : &rect,
        GetParam() == 1 ? nullptr : &dims, GetParam() == 2 ? nullptr : colors);

    EXPECT_TRUE(expectError(status, GERROR_C_NULLPTR, GFN_CELL_ARRAY));
    EXPECT_TRUE(workstation->arrays.empty());
}

INSTANTIATE_TEST_SUITE_P(Arguments, TestNullCellArray, testing::Values(0, 1, 2));

class TestCellArrayDimensions : public TestCellArrayDispatch,
    public testing::WithParamInterface<Gidim>
{
};

TEST_P(TestCellArrayDimensions, rejectsInvalidExtent)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    dims = GetParam();

    const Gint status = gcellarray(&rect, &dims, colors);

    EXPECT_TRUE(expectError(status, GERROR_INVALID_COLOR_DIMENSIONS, GFN_CELL_ARRAY));
    EXPECT_TRUE(workstation->arrays.empty());
}

INSTANTIATE_TEST_SUITE_P(Extents, TestCellArrayDimensions,
    testing::Values(Gidim{0, 2}, Gidim{3, 0},
        Gidim{std::numeric_limits<Guint>::max(), std::numeric_limits<Guint>::max()}));

TEST(TestCellArrayGeometry, derivesSharedEdgesFromTheUnclippedRectangle)
{
    const gks::CellArray array{{{1, 0}, {0, 1}}, {3, 2}, 4, {1, 2, 3, 9, 4, 5, 6, 9},
        Glimit{0.2f, 0.8f, 0.125f, 0.875f}};

    const Grect first = array.cellRectangle(0, 0);
    const Grect last = array.cellRectangle(2, 1);

    EXPECT_FLOAT_EQ(1.0f, first.ul.x);
    EXPECT_FLOAT_EQ(0.0f, first.ul.y);
    EXPECT_FLOAT_EQ(2.0f / 3.0f, first.lr.x);
    EXPECT_FLOAT_EQ(0.5f, first.lr.y);
    EXPECT_FLOAT_EQ(first.lr.x, array.cellRectangle(1, 0).ul.x);
    EXPECT_FLOAT_EQ(1.0f / 3.0f, last.ul.x);
    EXPECT_FLOAT_EQ(0.5f, last.ul.y);
    EXPECT_FLOAT_EQ(0.0f, last.lr.x);
    EXPECT_FLOAT_EQ(1.0f, last.lr.y);
}

TEST(TestCellArrayGeometry, addressesColorsWithTheRowStride)
{
    const gks::CellArray array{{{0, 1}, {1, 0}}, {2, 2}, 3, {0, 1, 9, 2, 3, 9}, {}};

    const Gint color = array.colorAt(1, 1);

    EXPECT_EQ(3, color);
}

TEST_F(TestPolylineDispatch, rejectsOutputWithoutActiveWorkstation)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};

    const Gint status = gpolyline(numOf(points), points);

    EXPECT_TRUE(expectError(status, GERROR_NOT_STATE_WSAC_SGOP, GFN_POLYLINE));
    EXPECT_TRUE(workstation->lines.empty());
}

TEST_F(TestPolylineDispatch, rejectsTooFewPoints)
{
    Gpoint points[]{{0.0f, 0.0f}};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    const Gint status = gpolyline(numOf(points), points);

    EXPECT_TRUE(expectError(status, GERROR_INVALID_NUM_POINTS, GFN_POLYLINE));
    EXPECT_TRUE(workstation->lines.empty());
}

TEST_F(TestPolylineDispatch, dispatchesLineAttributes)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(0));

    const Gint status = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, workstation->lines.size());
    EXPECT_EQ(GLN_DASHED, workstation->lines.front().type);
    EXPECT_EQ(0, workstation->lines.front().colorIndex);
}

TEST_F(TestPolylineDispatch, regenerationReplaysOriginalPolyline)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(0));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    points[1] = {0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(1));
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(2u, workstation->lines.size());
    const PolylineWorkstation::Line &replayed = workstation->lines.back();
    EXPECT_FLOAT_EQ(window.xmin, replayed.transform.w.xmin);
    EXPECT_FLOAT_EQ(window.ymax, replayed.transform.w.ymax);
    EXPECT_EQ(GLN_DASHED, replayed.type);
    EXPECT_EQ(0, replayed.colorIndex);
    ASSERT_EQ(2u, replayed.points.size());
    EXPECT_FLOAT_EQ(1.0f, replayed.points.back().x);
    EXPECT_FLOAT_EQ(1.0f, replayed.points.back().y);
}

TEST_F(TestPolylineDispatch, postponedRegenerationPreservesCurrentMapping)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));

    const Gint status = gupdatews(wsId, GPOSTPONE);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, workstation->lines.size());
    Gwsti transform{};
    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));
    EXPECT_EQ(GPENDING, transform.wstus);
    EXPECT_FLOAT_EQ(0.0f, transform.current.w.xmin);
    EXPECT_FLOAT_EQ(window.xmin, transform.request.w.xmin);
}

TEST_F(TestPolylineDispatch, clearDiscardsLinesFromFutureReplay)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1u, workstation->lines.size());
}

TEST_F(TestPolylineDispatch, retriesReplayAfterFailedUpdate)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    workstation->failUpdate = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gupdatews(wsId, GPERFORM));
    workstation->lines.clear();
    workstation->failUpdate = false;

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, workstation->lines.size());
    EXPECT_FLOAT_EQ(window.xmin, workstation->lines.front().transform.w.xmin);
}

TEST_F(TestPolylineDispatch, rendersClippedMarkerStrokesUsingMarkerColor)
{
    Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
    Gpoint points[]{{0.0f, 0.5f}, {-0.5f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(7));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));

    const Gint status = gpolymarker(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(2u, workstation->lines.size());
    const PolylineWorkstation::Line &horizontal = workstation->lines[0];
    EXPECT_EQ(GLN_SOLID, horizontal.type);
    EXPECT_EQ(7, horizontal.colorIndex);
    ASSERT_EQ(2u, horizontal.points.size());
    EXPECT_FLOAT_EQ(0.0f, horizontal.points[0].x);
    EXPECT_FLOAT_EQ(0.06f, horizontal.points[1].x);
    const PolylineWorkstation::Line &vertical = workstation->lines[1];
    ASSERT_EQ(2u, vertical.points.size());
    EXPECT_FLOAT_EQ(0.44f, vertical.points[0].y);
    EXPECT_FLOAT_EQ(0.56f, vertical.points[1].y);
}

TEST_F(TestPolylineDispatch, markerReplayPreservesDeviceSizeAfterRemapping)
{
    Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    workstation->lines.clear();
    Glimit largerViewport{0.0f, 200.0f, 0.0f, 200.0f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &largerViewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(2u, workstation->lines.size());
    const PolylineWorkstation::Line &horizontal = workstation->lines.front();
    ASSERT_EQ(2u, horizontal.points.size());
    EXPECT_FLOAT_EQ(0.485f, horizontal.points.front().x);
    EXPECT_FLOAT_EQ(0.515f, horizontal.points.back().x);
}

class TestMultipleWorkstations : public TestGKSOpen
{
protected:
    static constexpr Gint firstId = 17;
    static constexpr Gint secondId = 42;
    PolylineWorkstation *first = nullptr;
    PolylineWorkstation *second = nullptr;
    std::vector<Gint> openIds;
    std::vector<Gint> activeIds;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this](const Gconn *connection)
        {
            std::unique_ptr<PolylineWorkstation> backend = std::make_unique<PolylineWorkstation>();
            PolylineWorkstation *&recording = connection[0] == 'f' ? first : second;
            recording = backend.get();
            return backend;
        });
        ASSERT_EQ(GERROR_NONE, open(firstId, "first", GWSTYPE_TEK4105));
        ASSERT_EQ(GERROR_NONE, open(secondId, "second", GWSTYPE_TEK4205));
    }

    void TearDown() override
    {
        gks::setWorkstationFactoryForTest({});
        for (Gint id : activeIds)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(id));
        }
        for (Gint id : openIds)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(id));
        }

        TestGKSOpen::TearDown();
    }

    Gint open(Gint id, const Gconn *connection, Gwstype type)
    {
        const Gint status = gopenws(id, connection, type);
        if (status == GERROR_NONE)
        {
            openIds.push_back(id);
        }
        return status;
    }

    void activateBoth()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(firstId));
        activeIds.push_back(firstId);
        ASSERT_EQ(GERROR_NONE, gactivatews(secondId));
        activeIds.push_back(secondId);
    }
};

TEST_F(TestMultipleWorkstations, flushesUndeliveredBackendReportsForOneWorkstation)
{
    first->script.continuousInput = true;
    second->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(firstId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(secondId, 1, GEVENT, GNOECHO));
    first->script.events = {{gks::InputEventKind::Trigger, {}}};
    second->script.events = {{gks::InputEventKind::Trigger, {}}};
    Gevent event{};

    ASSERT_EQ(GERROR_NONE, gflushevents(firstId, GLOCATOR, 1));
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));

    EXPECT_EQ(secondId, event.wsId);
}

TEST_F(TestMultipleWorkstations, deliversAnEventWhileAnotherWorkstationIsSampling)
{
    first->script.continuousInput = true;
    second->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(firstId, 1, GSAMPLE, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(secondId, 1, GEVENT, GNOECHO));
    first->script.events = {{gks::InputEventKind::Position, {90.0f, 180.0f}}};
    second->script.events = {{gks::InputEventKind::Key, {}, '3'},
        {gks::InputEventKind::Trigger, {}}};
    Gloc measure{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(firstId, 1, &measure));
    Gevent event{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));

    EXPECT_EQ(secondId, event.wsId);
    EXPECT_EQ(GCHOICE, event.inputClass);
}

TEST_F(TestMultipleWorkstations, presentsBnigOutputBeforeAnInteractionOnAnotherWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gsetdeferst(firstId, GBNIG, GSUPPRESSED));

    const gks::InputInteraction interaction(secondId, GFN_UPDATE_WORKSTATION);

    ASSERT_EQ(GERROR_NONE, interaction.status());
    EXPECT_EQ(1, first->updates);
}

TEST_F(TestMultipleWorkstations, presentsBnilOutputForTheLocalInteraction)
{
    ASSERT_EQ(GERROR_NONE, gsetdeferst(firstId, GBNIL, GSUPPRESSED));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(secondId, GBNIL, GSUPPRESSED));

    const gks::InputInteraction interaction(secondId, GFN_UPDATE_WORKSTATION);

    ASSERT_EQ(GERROR_NONE, interaction.status());
    EXPECT_EQ(0, first->updates);
    EXPECT_EQ(1, second->updates);
}

TEST_F(TestMultipleWorkstations, leavesAstiOutputDeferredAtAnInteractionBoundary)
{
    ASSERT_EQ(GERROR_NONE, gsetdeferst(firstId, GASTI, GSUPPRESSED));

    const gks::InputInteraction interaction(firstId, GFN_UPDATE_WORKSTATION);

    ASSERT_EQ(GERROR_NONE, interaction.status());
    EXPECT_EQ(0, first->updates);
}

TEST_F(TestMultipleWorkstations, presentsBnigOutputDuringAnInteraction)
{
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(firstId, GBNIG, GSUPPRESSED));
    const gks::InputInteraction interaction(secondId, GFN_UPDATE_WORKSTATION);
    ASSERT_EQ(GERROR_NONE, interaction.status());
    first->updates = 0;
    Gpoint line[]{{0, 0}, {1, 1}};

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(line), line));

    EXPECT_EQ(1, first->updates);
}

TEST_F(TestMultipleWorkstations, reportsPresentationFailureBeforeStartingAnInteraction)
{
    ASSERT_EQ(GERROR_NONE, gsetdeferst(firstId, GBNIG, GSUPPRESSED));
    first->failUpdate = true;

    const gks::InputInteraction interaction(secondId, GFN_UPDATE_WORKSTATION);

    EXPECT_TRUE(expectError(interaction.status(), GERROR_IO_ERROR_WHILE_WRITING_WS,
        GFN_UPDATE_WORKSTATION));
}

TEST_F(TestMultipleWorkstations, dispatchesWithEachWorkstationMapping)
{
    Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(secondId, &viewport));
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};

    const Gint status = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, first->lines.size());
    ASSERT_EQ(1u, second->lines.size());
    EXPECT_FLOAT_EQ(479.0f, first->lines.front().transform.v.xmax);
    EXPECT_FLOAT_EQ(100.0f, second->lines.front().transform.v.xmax);
}

TEST_F(TestMultipleWorkstations, deactivationRemovesTheRequestedRecipient)
{
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    ASSERT_EQ(GERROR_NONE, gdeactivatews(firstId));
    activeIds.erase(activeIds.begin());
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};

    const Gint status = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(first->lines.empty());
    EXPECT_EQ(1u, second->lines.size());
    EXPECT_EQ(GWSAC, getGksOpState());
}

TEST_F(TestMultipleWorkstations, colorRepresentationBelongsToTheRequestedWorkstation)
{
    Gcobundl color{0.25f, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(secondId, 0, &color));
    Gcobundl firstColor{};
    Gcobundl secondColor{};

    const Gint firstStatus = ginqcolorrep(firstId, 0, &firstColor);
    const Gint secondStatus = ginqcolorrep(secondId, 0, &secondColor);

    ASSERT_EQ(GERROR_NONE, firstStatus);
    ASSERT_EQ(GERROR_NONE, secondStatus);
    EXPECT_FLOAT_EQ(0.0f, firstColor.red);
    EXPECT_FLOAT_EQ(color.red, secondColor.red);
}

TEST_F(TestMultipleWorkstations, closingOnePreservesOtherOpenWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(secondId));
    activeIds.push_back(secondId);
    ASSERT_EQ(GERROR_NONE, gclosews(firstId));
    openIds.erase(openIds.begin());
    Gint listedId = -1;
    Gintlist ids{0, &listedId};
    Gint count = 0;

    const Gint status = ginqopenws(1, 0, &ids, &count);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1, count);
    EXPECT_EQ(secondId, listedId);
    EXPECT_EQ(GWSAC, getGksOpState());
}

TEST_F(TestMultipleWorkstations, listsOpenIdsInOpeningOrder)
{
    Gint listedId = -1;
    Gintlist ids{0, &listedId};
    Gint count = 0;

    const Gint status = ginqopenws(1, 1, &ids, &count);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(2, count);
    ASSERT_EQ(1, ids.number);
    EXPECT_EQ(secondId, listedId);
}

TEST_F(TestMultipleWorkstations, routesAMessageToTheRequestedOpenWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(firstId));
    activeIds.push_back(firstId);

    const Gint result = gmessage(secondId, "Load paper");

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_TRUE(first->messages.empty());
    EXPECT_EQ((std::vector<std::string>{"Load paper"}), second->messages);
}

TEST_F(TestMultipleWorkstations, rejectsMessagesForClosedWorkstations)
{
    const Gint result = gmessage(123, "Load paper");

    EXPECT_TRUE(expectError(result, GERROR_WS_NOT_OPEN, GFN_MESSAGE));
}

TEST_F(TestMultipleWorkstations, appendsDefinedLineIndicesToThePredefinedList)
{
    const Glnbundl selected{GLN_DASHED, 1.0f, 2};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(secondId, 9, &selected));
    Gint last = 0;
    Gint total = 0;
    Gintlist indices{0, &last};

    const Gint result = ginqlineindices(secondId, 1, 5, &indices, &total);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(6, total);
    ASSERT_EQ(1, indices.number);
    EXPECT_EQ(9, last);
}

TEST_F(TestMultipleWorkstations, realizesTheRequestedLineBundleOnItsWorkstation)
{
    const Glnbundl selected{GLN_DASHED, 4.0f, 2};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(secondId, 2, &selected));
    Glnbundl realized{};

    const Gint result = ginqlinerep(secondId, 2, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GLN_DASHED, realized.type);
    EXPECT_FLOAT_EQ(1.0f, realized.width);
    EXPECT_EQ(2, realized.color);
}

TEST_F(TestMultipleWorkstations, dispatchesEachWorkstationsOwnLineBundle)
{
    activateBoth();
    const Glnbundl selected{GLN_DASHED, 1.0f, 2};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(secondId, 1, &selected));
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    aspects.ln_color = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    Gpoint points[]{{0, 0}, {1, 1}};

    const Gint result = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->lines.size());
    ASSERT_EQ(1u, second->lines.size());
    EXPECT_EQ(GLN_SOLID, first->lines.front().type);
    EXPECT_EQ(GLN_DASHED, second->lines.front().type);
    EXPECT_EQ(2, second->lines.front().colorIndex);
}

TEST_F(TestMultipleWorkstations, realizesTheRequestedMarkerBundle)
{
    const Gmkbundl requested{GMK_PLUS, 0.0f, 2};
    ASSERT_EQ(GERROR_NONE, gsetmarkerrep(secondId, 8, &requested));
    Gmkbundl realized{};

    const Gint result = ginqmarkerrep(secondId, 8, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GMK_PLUS, realized.type);
    EXPECT_GT(realized.size, requested.size);
    EXPECT_EQ(2, realized.color);
}

TEST_F(TestMultipleWorkstations, dispatchesEachWorkstationsOwnTextBundle)
{
    activateBoth();
    const Gtxbundl requested{{1, GP_STROKE}, 2.0f, 0.0f, 2};
    ASSERT_EQ(GERROR_NONE, gsettextrep(secondId, 1, &requested));
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.tx_exp = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    Gpoint anchor{0.25f, 0.25f};

    const Gint result = gtext(&anchor, "A");

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->texts.size());
    ASSERT_EQ(1u, second->texts.size());
    EXPECT_FLOAT_EQ(1.0f, first->texts.front().expansion);
    EXPECT_FLOAT_EQ(2.0f, second->texts.front().expansion);
}

TEST_F(TestMultipleWorkstations, dispatchesEachWorkstationsOwnFillBundle)
{
    activateBoth();
    const Gflbundl requested{GSOLID, 1, 3};
    ASSERT_EQ(GERROR_NONE, gsetfillrep(secondId, 1, &requested));
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.fl_inter = GBUNDLED;
    aspects.fl_color = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    Gpoint triangle[]{{0, 0}, {1, 0}, {0, 1}};

    const Gint result = gfillarea(numOf(triangle), triangle);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->fills.size());
    ASSERT_EQ(1u, second->fills.size());
    EXPECT_EQ(GHOLLOW, first->fills.front().interior);
    EXPECT_EQ(GSOLID, second->fills.front().interior);
    EXPECT_EQ(3, second->fills.front().colorIndex);
}

TEST_F(TestMultipleWorkstations, copiesCustomPatternCellsOnSubmission)
{
    Gint source[]{2, 3, 4, 5};
    const Gptbundl pattern{{2, 2}, source};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(secondId, 4, 4, &pattern));
    source[0] = 0;
    Gint cells[4]{};
    Gptbundl value{{}, cells};

    const Gint result = ginqpatrep(secondId, 4, GSET, 4, &value);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(2u, value.dimensions.x_dim);
    EXPECT_EQ(2u, value.dimensions.y_dim);
    EXPECT_EQ((std::vector<Gint>{2, 3, 4, 5}),
        (std::vector<Gint>{std::begin(cells), std::end(cells)}));
}

TEST_F(TestMultipleWorkstations, usesTheCustomPatternOnlyOnItsWorkstation)
{
    activateBoth();
    Gint colors[]{2, 3};
    const Gptbundl pattern{{2, 1}, colors};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(secondId, 1, 2, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    Gpoint points[]{{0, 0}, {1, 0}, {0, 1}};

    const Gint result = gfillarea(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->fills.size());
    ASSERT_EQ(1u, second->fills.size());
    EXPECT_FALSE(first->fills.front().indexedPattern);
    ASSERT_TRUE(second->fills.front().indexedPattern);
    EXPECT_EQ((std::vector<Gint>{2, 3}), second->fills.front().indexedPattern->colors);
}

TEST_F(TestMultipleWorkstations, listsActiveIdsInActivationOrder)
{
    activateBoth();
    Gint listedId = -1;
    Gintlist ids{0, &listedId};
    Gint count = 0;

    const Gint status = ginqactivews(1, 1, &ids, &count);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(2, count);
    ASSERT_EQ(1, ids.number);
    EXPECT_EQ(secondId, listedId);
}

class TestSegments : public TestMultipleWorkstations
{
    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        TestMultipleWorkstations::TearDown();
    }
};

class TestResidentSegments : public TestSegments
{
protected:
    void SetUp() override
    {
        TestMultipleWorkstations::SetUp();
        ASSERT_NO_FATAL_FAILURE(activateBoth());
        second->residentSegments = true;
        ASSERT_EQ(GERROR_NONE, gcreateseg(9));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        first->lines.clear();
        second->segmentOutput.clear();
    }
};

TEST_F(TestResidentSegments, definesAndPresentsSegmentOnCapableWorkstation)
{
    const Gint status = gredrawsegws(secondId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<std::string>{"begin 1", "polyline", "end"}), second->segmentOutput);
}

TEST_F(TestResidentSegments, replaysOnWorkstationWithoutResidentSegments)
{
    const Gint status = gredrawsegws(firstId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1u, first->lines.size());
    EXPECT_TRUE(first->segmentOutput.empty());
}

TEST_F(TestSegments, inquiresSegmentDetectability)
{
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(9, GDETECTABLE));
    Gsegattr attributes{};

    const Gint status = ginqsegattr(9, &attributes);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GDETECTABLE, attributes.det);
}

class TestPickGeometry : public TestSegments
{
protected:
    void SetUp() override
    {
        TestSegments::SetUp();
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(firstId, &viewport));
        ASSERT_NO_FATAL_FAILURE(activateBoth());
    }

    void addLine(Gint segment, Gfloat priority, Gsegdet detectability)
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
        ASSERT_EQ(GERROR_NONE, gsetpickid(segment + 10));
        Gpoint line[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(line), line));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gsetsegpri(segment, priority));
        ASSERT_EQ(GERROR_NONE, gsetdet(segment, detectability));
    }
};

TEST_F(TestPickGeometry, picksTheHighestPriorityVisibleLine)
{
    ASSERT_NO_FATAL_FAILURE(addLine(1, 0.75f, GDETECTABLE));
    ASSERT_NO_FATAL_FAILURE(addLine(2, 0.25f, GDETECTABLE));

    const std::optional<Gpick> hit = gks::pickInputGeometry(firstId, {50, 50});

    ASSERT_TRUE(hit);
    EXPECT_EQ(1, hit->segment);
    EXPECT_EQ(11, hit->identifier);
}

TEST_F(TestPickGeometry, excludesGeometryOutsideTheStoredClip)
{
    Glimit viewport{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_NO_FATAL_FAILURE(addLine(1, 0.75f, GDETECTABLE));
    const Gfloat translation[2][3]{{1, 0, 0.25f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(1, translation));

    const std::optional<Gpick> hit = gks::pickInputGeometry(firstId, {80, 55});

    EXPECT_FALSE(hit);
}

TEST_F(TestPickGeometry, picksTheVisibleArmOfAClippedMarker)
{
    Glimit clip{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(4.0f));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint center{0.24f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));

    const std::optional<Gpick> hit = gks::pickInputGeometry(firstId, {32, 50});

    ASSERT_TRUE(hit);
    EXPECT_EQ(1, hit->segment);
}

TEST_F(TestPickGeometry, hitsAnAffineCellInsideTheTransformedOutline)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Grect rectangle{{0.25f, 0.5f}, {0.5f, 0.25f}};
    Gidim size{1, 1};
    Gint color = 1;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &size, &color));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Gfloat shear[2][3]{{1, 0, 0}, {0.5f, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(1, shear));
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));

    const std::optional<Gpick> hit = gks::pickInputGeometry(firstId, {60, 40});

    ASSERT_TRUE(hit);
    EXPECT_EQ(1, hit->segment);
}

TEST_F(TestPickGeometry, samplesPickWithoutATrigger)
{
    ASSERT_NO_FATAL_FAILURE(addLine(1, 0.75f, GDETECTABLE));
    first->script.continuousInput = true;
    ASSERT_EQ(GERROR_NONE, gsetpickmode(firstId, 1, GSAMPLE, GNOECHO));
    first->script.events = {{gks::InputEventKind::Position, {50, 50}}};
    Gqpick result{};

    const Gint status = gsamplepick(firstId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(11, result.pick.identifier);
}

TEST_F(TestPickGeometry, missesTheUninkedCenterOfACircleMarker)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(4.0f));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));

    const std::optional<Gpick> hit = gks::pickInputGeometry(firstId, {50, 50});

    EXPECT_FALSE(hit);
}

TEST_F(TestPickGeometry, requestsTheTriggeredPick)
{
    ASSERT_NO_FATAL_FAILURE(addLine(1, 0.75f, GDETECTABLE));
    first->script.events = {{gks::InputEventKind::Position, {50, 50}},
        {gks::InputEventKind::Trigger, {}}};
    Gqpick result{};

    const Gint status = greqpick(firstId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(1, result.pick.segment);
    EXPECT_EQ(11, result.pick.identifier);
}

TEST_F(TestPickGeometry, reportsATriggerWithoutAPick)
{
    first->script.events = {{gks::InputEventKind::Position, {50, 50}},
        {gks::InputEventKind::Trigger, {}}};
    Gqpick result{};

    const Gint status = greqpick(firstId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GP_NOPICK, result.status);
}

TEST_F(TestPickGeometry, skipsAHiddenSegment)
{
    ASSERT_NO_FATAL_FAILURE(addLine(1, 0.75f, GDETECTABLE));
    ASSERT_EQ(GERROR_NONE, gsetvis(1, GINVISIBLE));

    const std::optional<Gpick> hit = gks::pickInputGeometry(firstId, {50, 50});

    EXPECT_FALSE(hit);
}

TEST_F(TestPickGeometry, picksTheMostRecentlyDrawnOfEqualPriorities)
{
    ASSERT_NO_FATAL_FAILURE(addLine(11, 0.5f, GDETECTABLE));
    ASSERT_NO_FATAL_FAILURE(addLine(7, 0.5f, GDETECTABLE));

    const std::optional<Gpick> pick = gks::pickInputGeometry(firstId, {50, 50});

    ASSERT_TRUE(pick);
    EXPECT_EQ(7, pick->segment);
}

TEST_F(TestPickGeometry, accountsForAnUndetectableOccluder)
{
    ASSERT_NO_FATAL_FAILURE(addLine(1, 0.75f, GUNDETECTABLE));
    ASSERT_NO_FATAL_FAILURE(addLine(2, 0.25f, GDETECTABLE));

    const std::optional<Gpick> hit = gks::pickInputGeometry(firstId, {50, 50});

    EXPECT_FALSE(hit);
}

TEST_F(TestSegments, opensANamedSegment)
{
    activateBoth();

    const Gint status = gcreateseg(9);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GSGOP, getGksOpState());
    Gint name = 0;
    ASSERT_EQ(GERROR_NONE, ginqnameopenseg(&name));
    EXPECT_EQ(9, name);
}

TEST_F(TestSegments, associatesTheSegmentWithEachActiveWorkstation)
{
    activateBoth();
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    Gint ids[2]{};
    Gintlist list{0, ids};
    Gint count = 0;

    const Gint result = ginqassocws(9, 2, 0, &list, &count);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(2, count);
    EXPECT_EQ(firstId, ids[0]);
    EXPECT_EQ(secondId, ids[1]);
}

TEST_F(TestSegments, returnsToWorkstationActiveWhenTheSegmentCloses)
{
    activateBoth();
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));

    const Gint status = gcloseseg();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GWSAC, getGksOpState());
}

TEST_F(TestSegments, replaysTheSegmentWithTheCurrentWorkstationBundle)
{
    activateBoth();
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    aspects.ln_type = GINDIVIDUAL;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    const Glnbundl selected{GLN_DASHED, 1.0f, 2};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(secondId, 1, &selected));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(secondId, &viewport));

    const Gint result = gupdatews(secondId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(2u, second->lines.size());
    EXPECT_EQ(GLN_DASHED, second->lines.back().type);
}

TEST_F(TestSegments, renamesAnOpenSegmentWithoutBreakingItsIdentity)
{
    activateBoth();
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));

    const Gint result = grenameseg(9, 10);

    ASSERT_EQ(GERROR_NONE, result);
    Gint name = 0;
    ASSERT_EQ(GERROR_NONE, ginqnameopenseg(&name));
    EXPECT_EQ(10, name);
}

TEST_F(TestSegments, removesOnlyTheSelectedWorkstationAssociation)
{
    activateBoth();
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    const Gint result = gdelsegws(firstId, 9);

    ASSERT_EQ(GERROR_NONE, result);
    Gint id = 0;
    Gintlist ids{0, &id};
    Gint count = 0;
    ASSERT_EQ(GERROR_NONE, ginqassocws(9, 1, 0, &ids, &count));
    EXPECT_EQ(1, count);
    EXPECT_EQ(secondId, id);
}

TEST_F(TestSegments, removesADeletedSegmentFromGlobalInquiries)
{
    activateBoth();
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    const Gint result = gdelseg(9);

    ASSERT_EQ(GERROR_NONE, result);
    Gsegattr attributes{};
    EXPECT_EQ(GERROR_SEGMENT_NOT_EXIST, ginqsegattr(9, &attributes));
}

TEST_F(TestGKSOpen, evaluatesWorldCoordinatesUsingTheCurrentNormalization)
{
    Glimit window{0, 4, 0, 8};
    Glimit viewport{0.25f, 0.75f, 0.125f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    const Gpoint fixed{2.0f, 4.0f};
    const Gpoint shift{1.0f, 2.0f};
    const Gpoint scale{2.0f, 3.0f};
    Gfloat matrix[2][3]{};

    const Gint result = gevaltran(&fixed, &shift, 0.0f, &scale, GWC, matrix);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_FLOAT_EQ(2.0f, matrix[0][0]);
    EXPECT_FLOAT_EQ(3.0f, matrix[1][1]);
    EXPECT_FLOAT_EQ(-0.375f, matrix[0][2]);
    EXPECT_FLOAT_EQ(-0.625f, matrix[1][2]);
}

TEST_F(TestGKSOpen, accumulatesTheNewTransformationAfterTheExistingMatrix)
{
    Gfloat matrix[2][3]{{1, 0, 2}, {0, 1, 3}};
    const Gpoint origin{0, 0};
    const Gpoint scale{2, 4};

    const Gint result = gaccumtran(matrix, &origin, &origin, 0, &scale, GNDC, matrix);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_FLOAT_EQ(4.0f, matrix[0][2]);
    EXPECT_FLOAT_EQ(12.0f, matrix[1][2]);
}

TEST_F(TestSegments, clipsAStoredPolylineAfterItsSegmentTransformation)
{
    activateBoth();
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    Gpoint points[]{{1.25f, 0.5f}, {1.5f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_TRUE(first->lines.empty());
    const Gfloat matrix[2][3]{{1, 0, -0.75f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(9, matrix));

    const Gint result = gupdatews(firstId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->lines.size());
    EXPECT_FLOAT_EQ(0.5f, first->lines.back().points.front().x);
    EXPECT_FLOAT_EQ(0.75f, first->lines.back().points.back().x);
}

TEST_F(TestSegments, leavesInvisibleSegmentsOutOfRegeneration)
{
    activateBoth();
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetvis(9, GINVISIBLE));

    const Gint result = gupdatews(firstId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1u, first->lines.size());
}

TEST_F(TestSegments, marksTheVisibleSegmentWithAHighlightOutline)
{
    activateBoth();
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsethighlight(9, GHIGHLIGHTED));

    const Gint result = gupdatews(firstId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(3u, first->lines.size());
    EXPECT_EQ(5u, first->lines.back().points.size());
}

TEST_F(TestSegments, regeneratesAnOverlapWithTheHighestPriorityLast)
{
    activateBoth();
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(9, 0.75f));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(firstId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    ASSERT_FALSE(first->lines.empty());
    EXPECT_EQ(2, first->lines.back().colorIndex);
}

TEST_F(TestSegments, redrawsSegmentsWithTheHighestPriorityLast)
{
    activateBoth();
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetsegpri(9, 0.75f));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(10, 0.25f));

    const Gint result = gredrawsegws(firstId);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(4u, first->lines.size());
    EXPECT_EQ(3, first->lines[2].colorIndex);
    EXPECT_EQ(2, first->lines[3].colorIndex);
}

class TestWissTransfer : public TestSegments
{
protected:
    static constexpr Gint wissId = 29;
    static constexpr Gint source = 9;
    Gpoint points[2]{{0.25f, 0.25f}, {0.75f, 0.75f}};

    void SetUp() override
    {
        TestSegments::SetUp();
        ASSERT_EQ(GERROR_NONE, open(wissId, nullptr, GWSTYPE_WISS));
        ASSERT_EQ(GERROR_NONE, gactivatews(wissId));
        activeIds.push_back(wissId);
    }

    static Gint interpretViewport(std::string_view viewport)
    {
        const Ggksmit item{72, static_cast<Gint>(viewport.size())};
        return ginterpret(&item, viewport.data());
    }

    void storeLine()
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(source));
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_F(TestWissTransfer, replaysAViewportOnTheActiveDisplays)
{
    ASSERT_NO_FATAL_FAILURE(activateBoth());

    const Gint result = interpretViewport("0 100 0 100");

    ASSERT_EQ(GERROR_NONE, result);
    for (Gint id : {firstId, secondId})
    {
        Gwsti state{};
        ASSERT_EQ(GERROR_NONE, ginqwstran(id, &state));
        EXPECT_FLOAT_EQ(100.0f, state.current.v.xmax);
    }
}

TEST_F(TestWissTransfer, validatesEveryDisplayBeforeApplyingAViewport)
{
    constexpr Gint wideId = 43;
    ASSERT_EQ(GERROR_NONE, open(wideId, "wide", GWSTYPE_TEK4014));
    ASSERT_EQ(GERROR_NONE, gactivatews(wideId));
    activeIds.push_back(wideId);
    ASSERT_EQ(GERROR_NONE, gactivatews(firstId));
    activeIds.push_back(firstId);
    Gwsti before{};
    ASSERT_EQ(GERROR_NONE, ginqwstran(wideId, &before));

    const Gint result = interpretViewport("0 500 0 100");

    ASSERT_EQ(GERROR_INVALID_ITEM_CONTENT_DATA, result);
    Gwsti after{};
    ASSERT_EQ(GERROR_NONE, ginqwstran(wideId, &after));
    EXPECT_FLOAT_EQ(before.request.v.xmax, after.request.v.xmax);
}

TEST_F(TestWissTransfer, associatesAnInactiveWorkstationOnce)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    ASSERT_EQ(GERROR_NONE, gassocsegws(firstId, source));

    const Gint status = gassocsegws(firstId, source);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1u, first->lines.size());
}

TEST_F(TestWissTransfer, redrawsAnAssociatedSegmentWithANewTransform)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    ASSERT_EQ(GERROR_NONE, gassocsegws(firstId, source));
    const Gfloat matrix[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(source, matrix));

    const Gint status = gredrawsegws(firstId);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_FALSE(first->lines.empty());
    EXPECT_FLOAT_EQ(0.375f, first->lines.back().points.front().x);
}

TEST_F(TestWissTransfer, copiesTransformedGeometryToTheSelectedWorkstation)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    const Gfloat matrix[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(source, matrix));

    const Gint result = gcopysegws(firstId, source);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->lines.size());
    EXPECT_FLOAT_EQ(0.375f, first->lines.front().points.front().x);
    EXPECT_TRUE(second->lines.empty());
}

TEST_F(TestWissTransfer, copiedOutputSurvivesDeletingTheSource)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    ASSERT_EQ(GERROR_NONE, gcopysegws(firstId, source));
    ASSERT_EQ(GERROR_NONE, gdelseg(source));
    first->lines.clear();
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(firstId, &viewport));

    const Gint result = gupdatews(firstId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1u, first->lines.size());
}

TEST_F(TestWissTransfer, insertsWithTheSourceTransformAppliedFirst)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    const Gfloat sourceMatrix[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    const Gfloat insertMatrix[2][3]{{0.5f, 0, 0}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(source, sourceMatrix));

    const Gint result = ginsertseg(source, insertMatrix);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->lines.size());
    EXPECT_FLOAT_EQ(0.1875f, first->lines.front().points.front().x);
}

TEST_F(TestWissTransfer, insertsIntoTheOpenSegment)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    const Gfloat identity[2][3]{{1, 0, 0}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, ginsertseg(source, identity));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gdelseg(source));

    const Gint result = gassocsegws(firstId, 10);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1u, first->lines.size());
}

TEST_F(TestWissTransfer, rejectsANonfiniteInsertionMatrix)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    const Gfloat matrix[2][3]{{1, 0, std::numeric_limits<Gfloat>::infinity()}, {0, 1, 0}};

    const Gint result = ginsertseg(source, matrix);

    EXPECT_TRUE(expectError(result, GERROR_MATH_ERROR, GFN_INSERT_SEGMENT));
}

TEST_F(TestWissTransfer, rejectsAnOverflowingEntryBeforePublishingAnyOutput)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    const Gfloat large = std::numeric_limits<Gfloat>::max() / 4.0f;
    const Gfloat nested[2][3]{{large, 0, 0}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, ginsertseg(source, nested));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    const Gfloat scale[2][3]{{8, 0, 0}, {0, 1, 0}};

    const Gint result = ginsertseg(10, scale);

    EXPECT_TRUE(expectError(result, GERROR_MATH_ERROR, GFN_INSERT_SEGMENT));
    EXPECT_TRUE(first->lines.empty());
    EXPECT_TRUE(second->lines.empty());
}

TEST_F(TestWissTransfer, rejectsInsertingTheOpenSegmentIntoItself)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(source));
    const Gfloat identity[2][3]{{1, 0, 0}, {0, 1, 0}};

    const Gint result = ginsertseg(source, identity);

    EXPECT_EQ(GERROR_SEGMENT_IS_OPEN, result);
}

struct TransferErrorCase
{
    const char *name;
    Gint (*transfer)(Gint wsId, Gint segment);
    GFunction function;
    Gint wsId;
    Gint segment;
    GError error;
};

void PrintTo(const TransferErrorCase &testCase, std::ostream *output)
{
    *output << testCase.name;
}

class TestWissTransferError : public TestWissTransfer,
    public WithParamInterface<TransferErrorCase>
{
public:
    static constexpr TransferErrorCase cases[]{
        {"AssociateInvalidId", gassocsegws, GFN_ASSOCIATE_SEGMENT_WITH_WORKSTATION,
            -1, 0, GERROR_INVALID_WSID},
        {"AssociateClosedDestination", gassocsegws, GFN_ASSOCIATE_SEGMENT_WITH_WORKSTATION,
            43, 0, GERROR_WS_NOT_OPEN},
        {"AssociateInvalidName", gassocsegws, GFN_ASSOCIATE_SEGMENT_WITH_WORKSTATION,
            firstId, 0, GERROR_INVALID_SEGMENT_NAME},
        {"AssociateMissingSegment", gassocsegws, GFN_ASSOCIATE_SEGMENT_WITH_WORKSTATION,
            firstId, source, GERROR_SEGMENT_NOT_EXIST_ON_WISS},
        {"CopyInvalidId", gcopysegws, GFN_COPY_SEGMENT_TO_WORKSTATION,
            -1, 0, GERROR_INVALID_WSID},
        {"CopyClosedDestination", gcopysegws, GFN_COPY_SEGMENT_TO_WORKSTATION,
            43, 0, GERROR_WS_NOT_OPEN},
        {"CopyToWiss", gcopysegws, GFN_COPY_SEGMENT_TO_WORKSTATION,
            wissId, 0, GERROR_WS_IS_WISS},
        {"CopyMissingSegment", gcopysegws, GFN_COPY_SEGMENT_TO_WORKSTATION,
            firstId, source, GERROR_SEGMENT_NOT_EXIST_ON_WISS},
    };
};

TEST_P(TestWissTransferError, reportsTheFirstApplicableError)
{
    const TransferErrorCase &testCase = GetParam();

    const Gint result = testCase.transfer(testCase.wsId, testCase.segment);

    EXPECT_TRUE(expectError(result, testCase.error, testCase.function));
}

INSTANTIATE_TEST_SUITE_P(Transfer, TestWissTransferError, ValuesIn(TestWissTransferError::cases),
    [](const TestParamInfo<TransferErrorCase> &info) { return info.param.name; });

TEST_F(TestWissTransfer, associatesUsingEachDestinationsLineBundle)
{
    Gasfs flags{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&flags));
    flags.ln_type = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&flags));
    ASSERT_EQ(GERROR_NONE, gsetlineind(2));
    const Glnbundl dashed{GLN_DASHED, 1, 1};
    const Glnbundl dotted{GLN_DOTTED, 1, 1};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(firstId, 2, &dashed));
    ASSERT_EQ(GERROR_NONE, gsetlinerep(secondId, 2, &dotted));
    ASSERT_NO_FATAL_FAILURE(storeLine());

    const Gint firstResult = gassocsegws(firstId, source);
    const Gint secondResult = gassocsegws(secondId, source);

    ASSERT_EQ(GERROR_NONE, firstResult);
    ASSERT_EQ(GERROR_NONE, secondResult);
    ASSERT_EQ(1u, first->lines.size());
    ASSERT_EQ(1u, second->lines.size());
    EXPECT_EQ(GLN_DASHED, first->lines.front().type);
    EXPECT_EQ(GLN_DOTTED, second->lines.front().type);
}

TEST_F(TestWissTransfer, replacesTheSourceClipWhenInserting)
{
    Glimit oldClip{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &oldClip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_NO_FATAL_FAILURE(storeLine());
    ASSERT_EQ(GERROR_NONE, gselntran(0));
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    const Gfloat shift[2][3]{{1, 0, 0.375f}, {0, 1, 0}};

    const Gint result = ginsertseg(source, shift);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->lines.size());
    EXPECT_FLOAT_EQ(0.75f, first->lines.front().points.front().x);
    EXPECT_FLOAT_EQ(1.0f, first->lines.front().points.back().x);
}

TEST_F(TestWissTransfer, composesASegmentShearBeforeInsertionScale)
{
    ASSERT_NO_FATAL_FAILURE(storeLine());
    const Gfloat shear[2][3]{{1, 0, 0}, {0.5f, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(source, shear));
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    const Gfloat scale[2][3]{{1, 0, 0}, {0, 2, 0}};

    const Gint result = ginsertseg(source, scale);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->lines.size());
    EXPECT_FLOAT_EQ(0.375f, first->lines.front().points.front().x);
    EXPECT_FLOAT_EQ(0.5f, first->lines.front().points.front().y);
}

TEST_F(TestWissTransfer, transformsRetainedTextVectorsWithoutTranslation)
{
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.125f));
    ASSERT_EQ(GERROR_NONE, gcreateseg(source));
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "Text"));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_NO_FATAL_FAILURE(activateBoth());
    const Gfloat matrix[2][3]{{1, 0, 0.125f}, {0.5f, 2, 0}};

    const Gint result = ginsertseg(source, matrix);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->texts.size());
    const gks::Text &text = first->texts.front();
    EXPECT_FLOAT_EQ(0.5f, text.anchor.x);
    EXPECT_FLOAT_EQ(0.5f, text.anchor.y);
    EXPECT_FLOAT_EQ(0.0625f, text.up.x);
    EXPECT_FLOAT_EQ(0.25f, text.up.y);
}

TEST_F(TestWissTransfer, redrawsCopiedCellWithItsAffineGeometry)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(source));
    Grect rectangle{{0.25f, 0.5f}, {0.5f, 0.25f}};
    Gidim dimensions{1, 1};
    Gint color = 3;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &color));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Gfloat shear[2][3]{{1, 0, 0}, {0.5f, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(source, shear));
    ASSERT_EQ(GERROR_NONE, gcopysegws(firstId, source));
    first->fills.clear();
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(firstId, &viewport));

    const Gint result = gupdatews(firstId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, first->fills.size());
    const gks::FillArea &cell = first->fills.front();
    ASSERT_EQ(4u, cell.points.size());
    EXPECT_FLOAT_EQ(0.5f, cell.points[0].x);
    EXPECT_FLOAT_EQ(0.75f, cell.points[1].x);
    EXPECT_FLOAT_EQ(0.625f, cell.points[2].x);
    EXPECT_FLOAT_EQ(0.375f, cell.points[3].x);
    EXPECT_EQ(3, cell.colorIndex);
}

class TestMetafile : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 33;
    static constexpr Gint inputId = 34;
    std::string path;
    bool inputOpen = false;

    void replayFile()
    {
        Ggksmit item{};
        ASSERT_EQ(GERROR_NONE, ggetgksm(inputId, &item));
        while (item.type != 0)
        {
            std::vector<Gchar> payload(item.length);
            ASSERT_EQ(GERROR_NONE, greadgksm(inputId, item.length, payload.data()));
            ASSERT_EQ(GERROR_NONE, ginterpret(&item, payload.data()));
            ASSERT_EQ(GERROR_NONE, ggetgksm(inputId, &item));
        }
    }

    void reopenForReplay(PolylineWorkstation *&recording)
    {
        ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gclosews(wsId));
        ASSERT_EQ(GERROR_NONE, gopenws(inputId, path.c_str(), GWSTYPE_GKSM_INPUT));
        inputOpen = true;
        recording = openRecording();
        ASSERT_NE(nullptr, recording);
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    PolylineWorkstation *openRecording()
    {
        PolylineWorkstation *recording = nullptr;
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<PolylineWorkstation> backend = std::make_unique<PolylineWorkstation>();
            recording = backend.get();
            return backend;
        });
        const Gint result = gopenws(wsId, "recording", GWSTYPE_TEK4105);
        gks::setWorkstationFactoryForTest({});
        EXPECT_EQ(GERROR_NONE, result);
        return recording;
    }

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        path = std::string{test->test_suite_name()} + "-" + test->name() + ".gksm";
        std::replace(path.begin(), path.end(), '/', '-');
    }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        if (inputOpen)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(inputId));
        }
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);
        TestGKSOpen::TearDown();
    }
};

TEST_F(TestMetafile, reopensAnOutputFileAsMetafileInput)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));

    const Gint result = gopenws(wsId, path.c_str(), GWSTYPE_GKSM_INPUT);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GWSOP, getGksOpState());
}

TEST_F(TestMetafile, rejectsActivationOfAnInputWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_INPUT));

    const Gint result = gactivatews(wsId);

    EXPECT_TRUE(expectError(result, GERROR_WS_IS_MI, GFN_ACTIVATE_WORKSTATION));
}

struct MetafileOutputOperation
{
    const char *name;
    GFunction function;
    Gint (*apply)(Gint id);
};

void PrintTo(const MetafileOutputOperation &operation, std::ostream *output)
{
    *output << operation.name;
}

class TestMetafileInputCategory : public TestMetafile,
    public WithParamInterface<MetafileOutputOperation>
{
protected:
    void SetUp() override
    {
        TestMetafile::SetUp();
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
        ASSERT_EQ(GERROR_NONE, gclosews(wsId));
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_INPUT));
    }
};

TEST_P(TestMetafileInputCategory, rejectsAnOutputOperation)
{
    const MetafileOutputOperation &operation = GetParam();

    const Gint result = operation.apply(wsId);

    EXPECT_TRUE(expectError(result, GERROR_WS_IS_MI, operation.function));
}

const MetafileOutputOperation metafileOutputOperations[]{
    {"Window", GFN_SET_WORKSTATION_WINDOW, [](Gint id) {
        Glimit window{0, 1, 0, 1};
        return gsetwswindow(id, &window);
    }},
    {"Viewport", GFN_SET_WORKSTATION_VIEWPORT, [](Gint id) {
        Glimit viewport{0, 100, 0, 100};
        return gsetwsviewport(id, &viewport);
    }},
    {"Line", GFN_SET_LINE_REPRESENTATION, [](Gint id) {
        const Glnbundl bundle{GLN_SOLID, 1, 1};
        return gsetlinerep(id, 1, &bundle);
    }},
    {"Marker", GFN_SET_MARKER_REPRESENTATION, [](Gint id) {
        const Gmkbundl bundle{GMK_DOT, 1, 1};
        return gsetmarkerrep(id, 1, &bundle);
    }},
    {"Text", GFN_SET_TEXT_REPRESENTATION, [](Gint id) {
        const Gtxbundl bundle{{1, GP_STRING}, 1, 0, 1};
        return gsettextrep(id, 1, &bundle);
    }},
    {"Fill", GFN_SET_FILL_REPRESENTATION, [](Gint id) {
        const Gflbundl bundle{GHOLLOW, 1, 1};
        return gsetfillrep(id, 1, &bundle);
    }},
    {"Pattern", GFN_SET_PATTERN_REPRESENTATION, [](Gint id) {
        Gint color = 1;
        const Gptbundl pattern{{1, 1}, &color};
        return gsetpatrep(id, 1, 1, &pattern);
    }},
    {"Color", GFN_SET_COLOR_REPRESENTATION, [](Gint id) {
        Gcobundl color{1, 1, 1};
        return gsetcolorrep(id, 1, &color);
    }},
};

INSTANTIATE_TEST_SUITE_P(OutputOperations, TestMetafileInputCategory,
    ValuesIn(metafileOutputOperations), [](const TestParamInfo<MetafileOutputOperation> &info) {
        return info.param.name;
    });

TEST_F(TestMetafile, writesUserItemsWithoutChangingTheirBytes)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    const Gchar payload[]{'A', 0, 'B'};

    const Gint result = gwritegksm(wsId, 101, numOf(payload), payload);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    std::ifstream file(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    EXPECT_NE(std::string::npos, bytes.find(std::string("101 3\nA\0B\n", 10)));
}

TEST_F(TestMetafile, inspectingAnItemDoesNotAdvanceTheInput)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gwritegksm(wsId, 101, 3, "abc"));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_INPUT));
    Ggksmit first{}, second{};

    const Gint result = ggetgksm(wsId, &first);
    const Gint again = ggetgksm(wsId, &second);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(GERROR_NONE, again);
    EXPECT_EQ(101, first.type);
    EXPECT_EQ(3, first.length);
    EXPECT_EQ(first.type, second.type);
    EXPECT_EQ(first.length, second.length);
}

TEST_F(TestMetafile, readingAPrefixSkipsTheRestOfTheCurrentItem)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gwritegksm(wsId, 101, 3, "abc"));
    ASSERT_EQ(GERROR_NONE, gwritegksm(wsId, 102, 1, "d"));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_INPUT));
    Gchar prefix[2]{};

    const Gint result = greadgksm(wsId, numOf(prefix), prefix);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ("ab", std::string(prefix, numOf(prefix)));
    Ggksmit next{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(wsId, &next));
    EXPECT_EQ(102, next.type);
}

TEST_F(TestMetafile, interpretsAPolylineWrittenToAFile)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    Gpoint points[]{{0.25f, 0.5f}, {0.75f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_INPUT));
    Ggksmit item{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(wsId, &item));
    ASSERT_EQ(11, item.type);
    ASSERT_GT(item.length, 0);
    std::vector<Gchar> record(item.length);
    ASSERT_EQ(GERROR_NONE, greadgksm(wsId, item.length, record.data()));
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));

    const PolylineWorkstation *recording = openRecording();
    ASSERT_NE(nullptr, recording);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(1));

    const Gint result = ginterpret(&item, record.data());

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(1u, recording->lines.size());
    EXPECT_EQ(2, recording->lines.front().colorIndex);
    EXPECT_FLOAT_EQ(points[0].x, recording->lines.front().points.front().x);
    EXPECT_FLOAT_EQ(points[1].x, recording->lines.front().points.back().x);
}

TEST_F(TestMetafile, replaysATransformedSegmentCellArrayFromTheFile)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(17));
    Grect rect{{0.25f, 0.5f}, {0.5f, 0.25f}};
    Gidim dimensions{2, 1};
    Gint colors[]{2, 3};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rect, &dimensions, colors));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Gfloat matrix[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(17, matrix));
    PolylineWorkstation *recording = nullptr;
    ASSERT_NO_FATAL_FAILURE(reopenForReplay(recording));

    ASSERT_NO_FATAL_FAILURE(replayFile());
    const Gint result = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    ASSERT_EQ(2u, recording->arrays.size());
    const gks::CellArray &array = recording->arrays.back();
    EXPECT_FLOAT_EQ(0.375f, array.rectangle.ul.x);
    EXPECT_FLOAT_EQ(0.625f, array.rectangle.lr.x);
    EXPECT_EQ((std::vector<Gint>{2, 3}), array.colors);
}

TEST_F(TestMetafile, redrawsWithTheChangedSegmentBundle)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    ASSERT_EQ(GERROR_NONE, gsetlineind(2));
    const Glnbundl initial{GLN_SOLID, 1.0f, 1};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(wsId, 2, &initial));
    ASSERT_EQ(GERROR_NONE, gcreateseg(17));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Glnbundl changed{GLN_DASHED, 1.0f, 1};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(wsId, 2, &changed));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    PolylineWorkstation *recording = nullptr;
    ASSERT_NO_FATAL_FAILURE(reopenForReplay(recording));

    ASSERT_NO_FATAL_FAILURE(replayFile());

    ASSERT_EQ(2u, recording->lines.size());
    EXPECT_EQ(GLN_SOLID, recording->lines.front().type);
    EXPECT_EQ(GLN_DASHED, recording->lines.back().type);
}

TEST_F(TestMetafile, redrawsWithTheChangedSegmentPattern)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gint color = 2;
    const Gptbundl pattern{{1, 1}, &color};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, 1, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(1));
    ASSERT_EQ(GERROR_NONE, gcreateseg(17));
    Gpoint points[]{{0, 0}, {1, 0}, {0, 1}};
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    color = 3;
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, 1, &pattern));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    PolylineWorkstation *recording = nullptr;
    ASSERT_NO_FATAL_FAILURE(reopenForReplay(recording));

    ASSERT_NO_FATAL_FAILURE(replayFile());

    ASSERT_EQ(2u, recording->fills.size());
    ASSERT_TRUE(recording->fills.front().indexedPattern);
    ASSERT_TRUE(recording->fills.back().indexedPattern);
    EXPECT_EQ((std::vector<Gint>{2}), recording->fills.front().indexedPattern->colors);
    EXPECT_EQ((std::vector<Gint>{3}), recording->fills.back().indexedPattern->colors);
}

class TestWissMetafile : public TestMetafile
{
protected:
    static constexpr Gint wissId = 29;
    static constexpr Gint segment = 17;
    static constexpr Gint displayId = 36;
    const Gfloat shift[2][3]{{1, 0, 0.125f}, {0, 1, 0}};

    void SetUp() override
    {
        TestMetafile::SetUp();
        ASSERT_EQ(GERROR_NONE, gopenws(wissId, nullptr, GWSTYPE_WISS));
        ASSERT_EQ(GERROR_NONE, gactivatews(wissId));
        ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gdeactivatews(wissId));
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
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
        if (ginqwsst(displayId, &state) == GERROR_NONE)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(displayId));
        }
        TestMetafile::TearDown();
    }

    void openInput()
    {
        ASSERT_EQ(GERROR_NONE, gopenws(inputId, path.c_str(), GWSTYPE_GKSM_INPUT));
        inputOpen = true;
    }
};

TEST_F(TestWissMetafile, opensWissAlongsideDisplayAndBothMetafileCategories)
{
    ASSERT_NO_FATAL_FAILURE(openInput());
    ASSERT_EQ(GERROR_NONE, openStubWorkstation(displayId, "display", GWSTYPE_TEK4105));
    Gint ids[4]{};
    Gintlist list{0, ids};
    Gint count = 0;

    const Gint result = ginqopenws(numOf(ids), 0, &list, &count);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(4, count);
    ASSERT_EQ(numOf(ids), list.number);
    std::sort(std::begin(ids), std::end(ids));
    EXPECT_EQ((std::vector<Gint>{wissId, wsId, inputId, displayId}),
        std::vector<Gint>(std::begin(ids), std::end(ids)));
}

TEST_F(TestWissMetafile, rejectsMetafileInputBeforeCheckingTheSegmentName)
{
    ASSERT_NO_FATAL_FAILURE(openInput());

    const Gint result = gassocsegws(inputId, 0);

    EXPECT_TRUE(expectError(result, GERROR_WS_IS_MI, GFN_ASSOCIATE_SEGMENT_WITH_WORKSTATION));
}

TEST_F(TestWissMetafile, preservesPickIdentifierWhileAssociatingAndDecoding)
{
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gactivatews(wissId));
    ASSERT_EQ(GERROR_NONE, gsetpickid(37));
    ASSERT_EQ(GERROR_NONE, gcreateseg(segment + 1));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wissId));
    ASSERT_EQ(GERROR_NONE, gassocsegws(wsId, segment + 1));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    ASSERT_NO_FATAL_FAILURE(openInput());
    Ggksmit item{};
    std::vector<Gchar> record;

    do
    {
        ASSERT_EQ(GERROR_NONE, ggetgksm(inputId, &item));
        record.resize(item.length);
        ASSERT_EQ(GERROR_NONE, greadgksm(inputId, item.length, record.data()));
    } while (item.type != 11 && item.type != 0);

    ASSERT_EQ(11, item.type);
    const std::optional<gks::MetafilePrimitive> primitive =
        gks::decodeMetafilePrimitive(gks::MetafileItem::Polyline, {record.data(), record.size()});
    ASSERT_TRUE(primitive);
    EXPECT_EQ(37, primitive->pickIdentifier);
}

TEST_F(TestWissMetafile, replaysCopiedOutputWithItsPlacement)
{
    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, shift));
    ASSERT_EQ(GERROR_NONE, gcopysegws(wsId, segment));
    ASSERT_EQ(GERROR_NONE, gclosews(wissId));
    PolylineWorkstation *recording = nullptr;
    ASSERT_NO_FATAL_FAILURE(reopenForReplay(recording));

    ASSERT_NO_FATAL_FAILURE(replayFile());

    ASSERT_EQ(1u, recording->lines.size());
    EXPECT_FLOAT_EQ(0.375f, recording->lines.back().points.front().x);
}

TEST_F(TestWissMetafile, replaysInsertionIntoAnotherSegment)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(segment + 1));
    ASSERT_EQ(GERROR_NONE, ginsertseg(segment, shift));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gclosews(wissId));
    PolylineWorkstation *recording = nullptr;
    ASSERT_NO_FATAL_FAILURE(reopenForReplay(recording));

    ASSERT_NO_FATAL_FAILURE(replayFile());

    ASSERT_EQ(1u, recording->lines.size());
    EXPECT_FLOAT_EQ(0.375f, recording->lines.back().points.front().x);
}

TEST_F(TestWissMetafile, replaysLaterChangesToAnAssociatedSegment)
{
    ASSERT_EQ(GERROR_NONE, gassocsegws(wsId, segment));
    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, shift));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gclosews(wissId));
    PolylineWorkstation *recording = nullptr;
    ASSERT_NO_FATAL_FAILURE(reopenForReplay(recording));

    ASSERT_NO_FATAL_FAILURE(replayFile());

    ASSERT_EQ(2u, recording->lines.size());
    EXPECT_FLOAT_EQ(0.375f, recording->lines.back().points.front().x);
}

TEST_F(TestMetafile, rejectsMalformedPolylineItems)
{
    ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    const Gchar malformed[] = "1 1 1 0 2 0 0";
    const Ggksmit item{11, numOf(malformed) - 1};

    const Gint result = ginterpret(&item, malformed);

    EXPECT_TRUE(expectError(result, GERROR_INVALID_ITEM_CONTENT_DATA, GFN_INTERPRET_METAFILE_ITEM));
}

using PolylinePaths = std::vector<std::vector<Gpoint>>;

struct ClippingCase
{
    const char *name;
    Gclip clipping;
    PolylinePaths expected;
};

void PrintTo(const ClippingCase &testCase, std::ostream *output)
{
    *output << testCase.name << ": " << PrintToString(testCase.expected);
}

class TestPolylineClipping : public TestPolylineDispatch, public WithParamInterface<ClippingCase>
{
protected:
    void SetUp() override
    {
        TestPolylineDispatch::SetUp();
        if (HasFatalFailure())
        {
            return;
        }

        Glimit window{0.0f, 4.0f, 0.0f, 4.0f};
        Glimit viewport{0.25f, 0.75f, 0.25f, 0.75f};
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetwindow(2, &window));
        ASSERT_EQ(GERROR_NONE, gsetviewport(2, &viewport));
        ASSERT_EQ(GERROR_NONE, gselntran(2));
        ASSERT_EQ(GERROR_NONE, gsetclip(GetParam().clipping));
    }
};

TEST_P(TestPolylineClipping, dispatchesExpectedNdcPaths)
{
    Gpoint points[]{{-2.0f, 2.0f}, {2.0f, 2.0f}, {6.0f, 2.0f},
        {6.0f, 3.0f}, {2.0f, 3.0f}};
    const PolylinePaths &expected = GetParam().expected;

    const Gint status = gpolyline(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(expected.size(), workstation->lines.size());
    for (size_t path = 0; path < expected.size(); ++path)
    {
        const std::vector<Gpoint> &actual = workstation->lines[path].points;
        SCOPED_TRACE(PrintToString(actual));
        ASSERT_EQ(expected[path].size(), actual.size());
        for (size_t point = 0; point < actual.size(); ++point)
        {
            SCOPED_TRACE(point);
            EXPECT_FLOAT_EQ(expected[path][point].x, actual[point].x);
            EXPECT_FLOAT_EQ(expected[path][point].y, actual[point].y);
        }
    }
}

const ClippingCase clippingCases[] =
{
    {"Clipped", GCLIP,
        {{{0.25f, 0.5f}, {0.5f, 0.5f}, {0.75f, 0.5f}},
         {{0.75f, 0.625f}, {0.5f, 0.625f}}}},
    {"Unclipped", GNOCLIP,
        {{{0.0f, 0.5f}, {0.5f, 0.5f}, {1.0f, 0.5f},
          {1.0f, 0.625f}, {0.5f, 0.625f}}}}
};

INSTANTIATE_TEST_SUITE_P(ClippingModes, TestPolylineClipping, ValuesIn(clippingCases),
    [](const TestParamInfo<ClippingCase> &info) { return info.param.name; });
} // namespace

#include <TestGKSOpen.h>
#include <error.h>
#include <request_byte_stream.h>

#include <gks/gks.h>
#include <gks/tek4107.h>
#include <gks/tek_color_open.h>
#include <gks/tek4112.h>
#include <gks/tek4207.h>

namespace
{
class TestTekNativeLocator : public TestGKSOpen,
    public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 17;
    static constexpr Glimit echoArea{0, 95, 0, 95};
    RequestByteStream *terminal = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            switch (GetParam())
            {
            case GWSTYPE_TEK4112: return gks::openTek4112WithSink(std::move(sink));
            case GWSTYPE_TEK4207: return gks::openTek4207WithSink(std::move(sink));
            default: return gks::openTek4107WithSink(std::move(sink));
            }
        });
        const Gint status = gopenws(wsId, nullptr, GetParam());
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        Glimit viewport{0, 96, 0, 96};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        TestGKSOpen::TearDown();
    }

    void initializeRubberBand()
    {
        Gloc initial{0, {0.25f, 0.5f}};
        Gdefloc setup{4, echoArea, initial.position};
        ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
        terminal->output.clear();
    }
};

TEST_P(TestTekNativeLocator, anchorsTheNativeRubberBand)
{
    ASSERT_NO_FATAL_FAILURE(initializeRubberBand());
    terminal->reads = {"La  , ,Z"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIX0\x20\x60\x6c\x20\x46"));
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIR02\x1bIE01"));
}

TEST_P(TestTekNativeLocator, cancelsTheNativeRubberBand)
{
    ASSERT_NO_FATAL_FAILURE(initializeRubberBand());
    terminal->reads = {"Z"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNONE, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIR00"));
}

TEST_P(TestTekNativeLocator, leavesRubberBandDisabledWhenEchoIsOff)
{
    ASSERT_NO_FATAL_FAILURE(initializeRubberBand());
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));
    terminal->reads = {"a , ,"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1bIR02"));
}

INSTANTIATE_TEST_SUITE_P(Keyboard, TestTekNativeLocator,
    testing::Values(GWSTYPE_TEK4107, GWSTYPE_TEK4112, GWSTYPE_TEK4207));

struct TekGinSelection
{
    Gwstype type;
    gks::TekGinDevice device;
    const char *enable;
};

class TestTekGinDevice : public TestGKSOpen,
    public testing::WithParamInterface<TekGinSelection>
{
protected:
    static constexpr Gint wsId = 17;
    static constexpr Glimit echoArea{0, 95, 0, 95};
    RequestByteStream *terminal = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            return gks::openTekColorWithGinDevice(std::move(sink), GetParam().type, GetParam().device);
        });
        const Gint status = gopenws(wsId, nullptr, GetParam().type);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        Glimit viewport{0, 96, 0, 96};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void TearDown() override
    {
        EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        TestGKSOpen::TearDown();
    }
};

TEST_P(TestTekGinDevice, routesLocatorToTheSelectedNativeDevice)
{
    terminal->reads = {"La  , ,Z"};
    terminal->output.clear();
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find(GetParam().enable));
}

INSTANTIATE_TEST_SUITE_P(Native, TestTekGinDevice, testing::Values(
    TekGinSelection{GWSTYPE_TEK4107, gks::TekGinDevice::Keyboard, "\x1bIE01"},
    TekGinSelection{GWSTYPE_TEK4107, gks::TekGinDevice::Tablet0, "\x1bIE81"},
    TekGinSelection{GWSTYPE_TEK4112, gks::TekGinDevice::Thumbwheels, "\x1bIE01"},
    TekGinSelection{GWSTYPE_TEK4205, gks::TekGinDevice::Mouse, "\x1bIE" "D01"}));

TEST(TestTekGinSelection, rejectsATabletOnThe4205)
{
    std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();

    const std::unique_ptr<gks::Workstation> workstation =
        gks::openTekColorWithGinDevice(std::move(sink), GWSTYPE_TEK4205, gks::TekGinDevice::Tablet0);

    EXPECT_EQ(nullptr, workstation);
}

class TestTekNativeStroke : public TestTekGinDevice {};

TEST_P(TestTekNativeStroke, finishesAStrokeOnRelease)
{
    Gdefstroke setup{1, echoArea, 16};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    terminal->reads = {"L1  , ,LJ  8 8LO  0 0", "Z"};
    Gpoint points[16]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, points, 16, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(2, result.count);
}

TEST_P(TestTekNativeStroke, programsTheSymmetricIntegralDistanceFilter)
{
    Gdefstroke setup{1, echoArea, 16};
    setup.interval = {0.125f, 0.125f};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    terminal->reads = {"L1  , ,Z"};
    terminal->output.clear();
    Gpoint points[16]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, points, 16, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIF:<0"));
}

INSTANTIATE_TEST_SUITE_P(Tablet, TestTekNativeStroke,
    testing::Values(TekGinSelection{GWSTYPE_TEK4107, gks::TekGinDevice::Tablet0, "\x1bIE81"}));
}

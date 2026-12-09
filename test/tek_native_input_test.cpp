#include <TestGKSOpen.h>
#include <error.h>
#include <request_byte_stream.h>

#include <gks/gks.h>
#include <gks/tek4107.h>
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
}

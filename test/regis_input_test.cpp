#include <TestGKSOpen.h>
#include <error.h>
#include <request_byte_stream.h>

#include <gks/gks.h>
#include <gks/regis.h>

namespace
{
class TestRegisNativeRubberBand : public TestGKSOpen,
    public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 17;
    RequestByteStream *terminal = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            return GetParam() == GWSTYPE_VT330
                ? gks::openVT330WithSink(std::move(sink))
                : gks::openVT340WithSink(std::move(sink));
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

    void initializeLocator(Gint pet, const Gloc &initial, const Glimit &echoArea)
    {
        Gdefloc setup{pet, echoArea, initial.position};
        ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
        terminal->output.clear();
    }
};

class TestVT330NativeRubberBand : public TestRegisNativeRubberBand
{
protected:
    static constexpr Glimit fullDisplay{0, 799, 0, 479};
};

TEST_P(TestVT330NativeRubberBand, usesTheInitialLocatorPositionForTheNativeLine)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(4, {0, {0.25f, 0.5f}}, fullDisplay));
    terminal->reads = {"a[48,431]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, terminal->output.find("P[24,431]S(C(I3))R(I0)R(P(I))"));
}

TEST_P(TestVT330NativeRubberBand, restoresTheCrosshairAfterALineRequest)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(4, {0, {0.25f, 0.5f}}, fullDisplay));
    terminal->reads = {"a[48,431]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    constexpr std::string_view restore = "\x1bP1pS(C(I0))P(E)\x1b\\";
    const std::size_t offset = terminal->output.rfind(restore);
    ASSERT_NE(std::string::npos, offset);
    EXPECT_EQ(terminal->output.size(), offset + restore.size());
}

TEST_P(TestVT330NativeRubberBand, restoresTheCrosshairWhenTheLineRequestIsCancelled)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(4, {0, {0.25f, 0.5f}}, fullDisplay));
    terminal->reads = {"\x03" "[48,431]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    constexpr std::string_view restore = "\x1bP1pS(C(I0))P(E)\x1b\\";
    const std::size_t offset = terminal->output.rfind(restore);
    ASSERT_NE(std::string::npos, offset);
    EXPECT_EQ(terminal->output.size(), offset + restore.size());
}

TEST_P(TestVT330NativeRubberBand, selectsTheNativeRectangleCursor)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(5, {0, {0.25f, 0.5f}}, fullDisplay));
    terminal->reads = {"a[72,455]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, terminal->output.find("P[24,431]S(C(I4))R(I0)R(P(I))"));
}

TEST_P(TestVT330NativeRubberBand, restoresTheCrosshairAfterARectangleRequest)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(5, {0, {0.25f, 0.5f}}, fullDisplay));
    terminal->reads = {"a[72,455]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, terminal->output.find("S(C(I4))"));
    EXPECT_NE(std::string::npos, terminal->output.find("S(C(I0))P(E)"));
}

TEST_P(TestVT330NativeRubberBand, leavesTheBitmapAloneDuringANativeRectangle)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(5, {0, {0.25f, 0.5f}}, fullDisplay));
    terminal->reads = {"a[72,455]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(std::string::npos, terminal->output.find("V(W(C"));
}

INSTANTIATE_TEST_SUITE_P(VT330, TestVT330NativeRubberBand, testing::Values(GWSTYPE_VT330));

class TestVT340NativeRubberBand : public TestRegisNativeRubberBand
{
protected:
    static constexpr Glimit fullDisplay{0, 799, 0, 479};

    void drawIndexedPicture()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Grect rectangle{{0.1f, 0.8f}, {0.6f, 0.3f}};
        Gidim dimensions{2, 2};
        Gint pixels[]{2, 14, 15, 7};
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, pixels));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_P(TestVT340NativeRubberBand, usesTheNativeLineOverIndexedGraphics)
{
    ASSERT_NO_FATAL_FAILURE(drawIndexedPicture());
    ASSERT_NO_FATAL_FAILURE(initializeLocator(4, {0, {0.25f, 0.5f}}, fullDisplay));
    terminal->reads = {"a[48,431]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ("\x1bP1pP(B)P[24,431]S(C(I3))R(I0)R(P(I))\x1b\\"
        "\x1bP1pS(C(I0))P(E)\x1b\\", terminal->output);
}

TEST_P(TestVT340NativeRubberBand, usesTheNativeRectangleOverAnAsymmetricPicture)
{
    ASSERT_NO_FATAL_FAILURE(drawIndexedPicture());
    ASSERT_NO_FATAL_FAILURE(initializeLocator(5, {0, {0.25f, 0.5f}}, fullDisplay));
    terminal->reads = {"a[72,455]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ("\x1bP1pP(B)P[24,431]S(C(I4))R(I0)R(P(I))\x1b\\"
        "\x1bP1pS(C(I0))P(E)\x1b\\", terminal->output);
}

INSTANTIATE_TEST_SUITE_P(VT340, TestVT340NativeRubberBand, testing::Values(GWSTYPE_VT340));
}

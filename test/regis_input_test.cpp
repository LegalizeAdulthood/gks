#include <TestGKSOpen.h>
#include <error.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <gks/display_escapes.h>
#include <gks/gks.h>
#include <gks/regis.h>

namespace
{
class TestRegisInputWithSink : public TestGKSOpen,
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
            switch (GetParam())
            {
            case GWSTYPE_GIGI: return gks::openGigiWithSink(std::move(sink));
            case GWSTYPE_VT125: return gks::openVT125WithSink(std::move(sink));
            case GWSTYPE_VT330: return gks::openVT330WithSink(std::move(sink));
            default: return gks::openVT340WithSink(std::move(sink));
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

    void initializeLocator(Gint pet, const Gloc &initial, const Glimit &echoArea)
    {
        Gdefloc setup{pet, echoArea, initial.position};
        ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
        terminal->output.clear();
    }
};

class TestVt125ViewInput : public TestRegisInputWithSink
{
protected:
    Gint changeView(const Gdisplayview &view)
    {
        Gescin input{};
        input.workstation = {wsId, &view, sizeof(view)};
        return gescape(GESC_DISPLAY_SET_VIEW, &input, 0, nullptr, nullptr);
    }
};

TEST_P(TestVt125ViewInput, interpretsTheTerminalPositionInUnscaledMemoryCoordinates)
{
    const Gdisplayview view{{9, 228}, {2, 2}};
    ASSERT_EQ(GERROR_NONE, changeView(view));
    terminal->reads = {"\r[48,382]\r"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.y);
}

TEST_P(TestVt125ViewInput, restoresScaleAfterReadingNativeSizePixels)
{
    const Gdisplayview view{{9, 228}, {2, 2}};
    ASSERT_EQ(GERROR_NONE, changeView(view));
    terminal->reads = {"\x1bP1q@A\x1b\\"};
    terminal->output.clear();
    const Gpixelread request{{0, gks::vt125Height - 1}, {2, 2}, GPIXEL_MASK};
    Gescin input{};
    input.workstation = {wsId, &request, sizeof(request)};
    Gint pixels[4]{};
    Gescout output{};
    output.extension = pixels;

    ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_READ_PIXELS, &input, sizeof(pixels), &output, nullptr));

    EXPECT_EQ((terminal_test::TerminalBytes{
        "\x1b[?2i\x1bP1pS(S(X1Y1))S(H[0,0][1,3])\x1b\\\x1bP1pS(S(X2Y2))\x1b\\\x1b[?0i"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

INSTANTIATE_TEST_SUITE_P(Scaled, TestVt125ViewInput, testing::Values(GWSTYPE_VT125));

class TestGigiBlinkEcho : public TestRegisInputWithSink {};

TEST_P(TestGigiBlinkEcho, complementsWithoutChangingGroupAttributes)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(4, {0, {0.25f, 0.25f}}, {0, 95, 0, 95}));
    const Ggigiblink request{1};
    Gescin input{};
    input.workstation = {wsId, &request, sizeof(request)};
    ASSERT_EQ(GERROR_NONE, gescape(GESC_GIGI_SET_WRITE_BLINK, &input, 0, nullptr, nullptr));
    terminal->output.clear();
    terminal->reads = {"\x1b[C", "\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, terminal->output.find("V(W(C,N0,S0,P11111111,I))"));
}

INSTANTIATE_TEST_SUITE_P(Gigi, TestGigiBlinkEcho, testing::Values(GWSTYPE_GIGI));

class TestVT330NativeRubberBand : public TestRegisInputWithSink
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

class TestVT340NativeRubberBand : public TestRegisInputWithSink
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

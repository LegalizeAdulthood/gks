#include <TestGKSOpen.h>
#include <error.h>

#include <gks/character_terminal.h>
#include <gks/gks.h>
#include <gks/hp2393a.h>
#include <gks/hp2397a.h>
#include <gks/hp2623a.h>
#include <gks/hp2627a.h>
#include <gks/hp2648.h>
#include <gks/hp2648a.h>
#include <gks/regis.h>
#include <gks/request_input.h>
#include <gks/tek4014.h>
#include <gks/tek_profile.h>
#include <gks/tek.h>
#include <gks/tek4105.h>
#include <gks/tek4107.h>
#include <gks/tek4111.h>
#include <gks/tek4112.h>
#include <gks/tek4113.h>
#include <gks/tek4114.h>
#include <gks/tek4205.h>
#include <gks/tek4207.h>
#include <gks/tek_color_open.h>
#include <hp_test_stream.h>
#include <hp_vector_capture.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>
#include <tek_graph_capture.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <ostream>
#include <string>
#include <tuple>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace
{
TEST(TestTekProfile, describesTheEnhancedWireAndVisibleCoordinates)
{
    const gks::tek::Profile profile = gks::tek::storageProfile(GWSTYPE_TEK4014_ENHANCED);

    EXPECT_EQ(4096, profile.raster.x);
    EXPECT_EQ(3119, profile.wireMaximum.y);
    EXPECT_TRUE(profile.extraBits);
}
#ifdef _WIN32
class TestTerminalTransport : public testing::Test
{
protected:
    std::unique_ptr<void, decltype(&CloseHandle)> server{nullptr, CloseHandle};
    std::unique_ptr<gks::TerminalByteSink> transport;

    void SetUp() override
    {
        const std::string path = R"(\\.\pipe\gks-duplex-)" + std::to_string(GetCurrentProcessId());
        const HANDLE handle = CreateNamedPipeA(path.c_str(), PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 256, 256, 0, nullptr);
        ASSERT_NE(INVALID_HANDLE_VALUE, handle);
        server.reset(handle);
        const std::string connection = "duplex:" + path;
        transport = gks::openTerminalByteStream(connection.c_str());
        ASSERT_TRUE(transport);
    }
};

TEST_F(TestTerminalTransport, readsFromAHostDuplexConnection)
{
    DWORD sent = 0;
    ASSERT_TRUE(WriteFile(server.get(), "abc", 3, &sent, nullptr));
    ASSERT_EQ(3u, sent);
    char bytes[3]{};

    const gks::TerminalReadResult result = transport->readSome(bytes, sizeof(bytes));

    ASSERT_EQ(gks::TerminalReadStatus::Data, result.status);
    EXPECT_EQ("abc", std::string(bytes, result.count));
}

TEST_F(TestTerminalTransport, cancelsAnExpiredReadWithoutLosingTheConnection)
{
    char byte{};
    ASSERT_EQ(gks::TerminalReadStatus::Timeout, transport->readSome(&byte, 1).status);
    DWORD sent = 0;
    ASSERT_TRUE(WriteFile(server.get(), "x", 1, &sent, nullptr));

    const gks::TerminalReadResult result = transport->readSome(&byte, 1);

    ASSERT_EQ(gks::TerminalReadStatus::Data, result.status);
    EXPECT_EQ('x', byte);
}

TEST_F(TestTerminalTransport, reportsAClosedPeer)
{
    server.reset();
    char byte{};

    const gks::TerminalReadResult result = transport->readSome(&byte, 1);

    EXPECT_EQ(gks::TerminalReadStatus::Closed, result.status);
}
#endif

class TestTek4114Transport : public testing::Test
{
protected:
    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        workstation = gks::openTek4114WithSink(std::move(sink));
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }
};

TEST_F(TestTek4114Transport, waitsForAFragmentedStatusReportAfterPage)
{
    terminal->reads = {"%", "", "  ", "7?"};

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_TRUE(terminal->reads.empty());
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKC\x1b\x0c\x1bNT0\x1bNU0\x1b\x05"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_F(TestTek4114Transport, reportsAFailedPageWhenTheStatusReportIsTruncated)
{
    terminal->reads = {"%  "};

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
}

TEST_F(TestTek4114Transport, resynchronizesBeforeRetryingAnUnacknowledgedPage)
{
    terminal->reads = {"%  "};
    ASSERT_FALSE(workstation->clear(GALWAYS));
    terminal->output.clear();
    terminal->reads = {"%  7?"};

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ(0u, terminal->output.find("\x1bKC\x1b%!0"));
}

class TestTekRunlengthPixelTransfer : public testing::Test,
    public testing::WithParamInterface<Gwstype>
{
protected:
    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const bool threeGraphicsPlanes = GetParam() == GWSTYPE_TEK4113_OPTION21;

    void SetUp() override
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        if (GetParam() == GWSTYPE_TEK4112)
        {
            workstation = gks::openTek4112WithSink(std::move(sink));
        }
        else
        {
            workstation = gks::openTek4113WithSink(std::move(sink), GetParam());
        }
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }
};

TEST_P(TestTekRunlengthPixelTransfer, decodesFragmentedRunlengthRowsInRasterOrder)
{
    terminal->reads = {"\x1bR", "", threeGraphicsPlanes ? "L1A7\x1bRL2" : "L1;\x1bRL2",
        threeGraphicsPlanes ? ":8\x1e" : "64\x1e"};
    const Gint highest = threeGraphicsPlanes ? 7 : 3;
    std::array<Gint, 6> pixels{-1, -1, -1, -1, -1, -1};

    ASSERT_TRUE(workstation->readPixels({10, 21}, {2, 2}, pixels.data(), 3));

    EXPECT_EQ((std::array<Gint, 6>{highest, highest, -1, 2, 0, -1}), pixels);
}

TEST_P(TestTekRunlengthPixelTransfer, requestsRunlengthPixelsOnTheGraphicsSurface)
{
    terminal->reads = {threeGraphicsPlanes ? "\x1bRL1?\x1e" : "\x1bRL17\x1e"};
    const std::string operations = threeGraphicsPlanes ? "\x1bRU1;3" : "\x1bRU1;2";
    Gint pixel = -1;

    ASSERT_TRUE(workstation->readPixels({10, 21}, {1, 1}, &pixel, 1));

    const terminal_test::TerminalBytes expected{operations + "\x1bNT0\x1bNU0"
        "\x1bRS\x20\x66\x65\x20\x42\x20\x66\x65\x20\x42"
        "\x1bNE1A>\x1bJV3RUN!03H0:\x1bNE0"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestTekRunlengthPixelTransfer, leavesSamplesUnchangedForAnOverlongRun)
{
    terminal->reads = {threeGraphicsPlanes ? "\x1bRL1A7\x1e" : "\x1bRL1;\x1e"};
    Gint pixel = -1;

    const bool read = workstation->readPixels({10, 21}, {1, 1}, &pixel, 1);

    ASSERT_FALSE(read);
    EXPECT_EQ(-1, pixel);
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestTekRunlengthPixelTransfer,
    testing::Values(GWSTYPE_TEK4112, GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

class TestTek4111PixelTransfer : public testing::Test
{
protected:
    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        workstation = gks::openTek4111WithSink(std::move(sink));
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }
};

TEST_F(TestTek4111PixelTransfer, readsFragmentedRowsFromThePixelViewport)
{
    terminal->reads = {"\x07\x0f", std::string{"\x01\0~", 3}};
    std::array<Gint, 6> colors{-1, -1, -1, -1, -1, -1};

    ASSERT_TRUE(workstation->readPixels({10, 21}, {2, 2}, colors.data(), 3));

    EXPECT_EQ((std::array<Gint, 6>{7, 15, -1, 1, 0, -1}), colors);
}

TEST_F(TestTek4111PixelTransfer, copiesNormalizedPixelsToTheHostPort)
{
    terminal->reads = {"\x07~"};
    Gint color = -1;

    ASSERT_TRUE(workstation->readPixels({10, 21}, {1, 1}, &color, 1));

    const terminal_test::TerminalBytes expected{
        "\x1bRU1;4\x1bRT110\x1bNT0\x1bNU0"
        "\x1bRS\x20\x66\x65\x20\x42\x20\x66\x65\x20\x42"
        "\x1bNE1G>\x1bJC4PX:103H0:\x1bNE0"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{terminal->output}));
}

TEST_F(TestTek4111PixelTransfer, leavesColorsUnchangedWhenTheTransferIsTruncated)
{
    terminal->reads = {"\x07"};
    Gint color = -1;

    const bool read = workstation->readPixels({10, 21}, {1, 1}, &color, 1);

    ASSERT_FALSE(read);
    EXPECT_EQ(-1, color);
}

class RequestTerminalProtocol : public gks::TerminalProtocol
{
public:
    void open([[maybe_unused]] std::string &output) override {}
    void resynchronize([[maybe_unused]] std::string &output) override {}
    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}
    void clear([[maybe_unused]] std::string &output) override {}
    void close([[maybe_unused]] std::string &output) override {}
    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return true; }
    void beginInput([[maybe_unused]] const gks::InputPrompt &prompt, std::string &output) override
    {
        output += '<';
    }
    void endInput(std::string &output) override { output += '>'; }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes,
        [[maybe_unused]] std::string &output) override
    {
        if (!bytes.empty() && bytes.front() == 'P')
        {
            if (bytes.size() < 3)
            {
                return std::nullopt;
            }
            const Gpoint position{static_cast<Gfloat>(bytes[1]), static_cast<Gfloat>(bytes[2])};
            bytes.erase(0, 3);
            return gks::InputEvent{gks::InputEventKind::Position, position};
        }
        return gks::decodeTerminalKey(bytes);
    }
};

class TestTerminalRequests : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    RequestByteStream *stream = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            stream = sink.get();
            return gks::openCharacterTerminal(std::move(sink), std::make_unique<RequestTerminalProtocol>());
        });
        const Gint status = gopenws(wsId, nullptr, GWSTYPE_TEK4105);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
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
};

TEST_F(TestTerminalRequests, pollsAFragmentedReportAcrossIdleReads)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    stream->reads = {"P", "2"};
    Gloc result{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));
    stream->reads = {"2"};

    const Gint status = gsampleloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.5f, result.position.x);
}

TEST_F(TestTerminalRequests, routesKeyboardBytesToTheirSubscribedDevice)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    stream->reads = {"P"};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
    ASSERT_EQ(GNCLASS, event.inputClass);
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GSAMPLE, GNOECHO));
    stream->reads = {"X"};
    char result[3]{};

    const Gint status = gsamplestring(wsId, 1, result, sizeof(result));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_STREQ("X", result);
}

TEST_F(TestTerminalRequests, decodesAFragmentedHpCursorReport)
{
    std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
    RequestByteStream *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation = gks::openHp2648aWithSink(std::move(sink));
    terminal->output.clear();
    terminal->reads = {"+00080,+", "00040,065\r"};

    gks::RequestInput *input = workstation->requestInput();
    ASSERT_NE(nullptr, input);
    ASSERT_TRUE(input->begin({GECHO, {0, 719, 0, 359}}));
    const gks::InputEvent report = input->read();
    input->end();

    ASSERT_EQ(gks::InputEventKind::Position, report.kind);
    EXPECT_FLOAT_EQ(80, report.position.x);
    EXPECT_FLOAT_EQ(40, report.position.y);
    EXPECT_EQ("\x1b*dK\x1b*s4^\x11\r\x1b*dL", terminal->output);
}

class TestTek4207Output : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        workstation = gks::openTek4207WithSink(std::move(sink));
        ASSERT_NE(nullptr, workstation);
    }

    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestTek4207Output, opensTheFullFourBitRasterWindow)
{
    const std::string &commands = terminal->output;

    EXPECT_NE(std::string::npos, commands.find(
        "\x1bRD14\x1bRC1\x1bTM110\x1bRW\x20\x60\x60\x20\x40#ow$_"));
}

TEST_F(TestTek4207Output, programsSurfaceOneAtIndexFifteen)
{
    terminal->output.clear();

    workstation->setColor(15, {0.25f, 0.5f, 0.75f});
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_EQ("\x1bTG14?A9C2D;", terminal->output);
}

TEST_F(TestTek4207Output, reusesAnIdenticalRgbPaletteEntry)
{
    const Gcobundl color{0.25f, 0.5f, 0.75f};
    workstation->setColor(15, color);
    ASSERT_TRUE(workstation->update());
    terminal->output.clear();

    workstation->setColor(15, color);
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_TRUE(terminal->output.empty());
}

TEST_F(TestTek4207Output, clipsAVectorToTheFullRasterBounds)
{
    terminal->output.clear();
    const Gtran transform{{0, 639, 0, 479}, {0, 639, 0, 479}};
    const std::vector<Gpoint> points{{630, 470}, {650, 490}};

    workstation->polyline(points, transform, GLN_DASHED, 15, 1, nullptr);
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bMV3\x1bML?\x1bLF#ju$]\x1bLG#ow$_"}),
        terminal_test::expandTekNativeVectors(terminal->output));
}

TEST_F(TestTek4207Output, drawsANativeMarkerAtTheHighestColorIndex)
{
    terminal->output.clear();
    const Gtran transform{{0, 639, 0, 479}, {0, 639, 0, 479}};

    const bool drawn = workstation->drawMarker({0, 0}, transform, nullptr, GMK_DOT, 1, 15, 1);
    const bool written = workstation->update();

    ASSERT_TRUE(drawn);
    ASSERT_TRUE(written);
    EXPECT_EQ("\x1bML?\x1bMM0\x1bLH\x20\x60\x60\x20\x40", terminal->output);
}

TEST_F(TestTek4207Output, emitsNativeGraphicText)
{
    terminal->output.clear();
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::Text text{{0.25f, 0.25f}, {0.09f, 0}, {0, 0.09f}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 15, 1, 0};

    workstation->drawText(text, transform);
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_EQ("\x1bMQ1\x1bMG1\x1bMN0\x1bMR00\x1bMC090\x1bMT?"
        "\x1bLF\x20\x65\x66\x20\x46\x1bLT1A", terminal->output);
}

TEST_F(TestTek4207Output, reportsTheNativeGraphicTextExtent)
{
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::Text text{{0.25f, 0.25f}, {0.09f, 0}, {0, 0.09f}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 15, 1, 0};
    Gextent extent{};

    const bool realized = workstation->textExtent(text, transform, extent);

    ASSERT_TRUE(realized);
    EXPECT_FLOAT_EQ(0.32f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(0.34f, extent.corner_3.y);
}

TEST_F(TestTek4207Output, clipsANativePatternPanel)
{
    terminal->output.clear();
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::FillArea area{{{0, 0}, {0.5f, 0}, {0.5f, 0.5f}},
        Glimit{0.25f, 0.75f, 0, 1}, GPATTERN, 16, 15, {}, {}, {}, {}};

    workstation->fillArea(area, transform);
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_EQ(0u, terminal->output.find("\x1bML?\x1bMPA0\x1bLP\x20\x65\x66\x20\x46"));
}

TEST_F(TestTek4207Output, readsAReversedClippedCellNearTheFarRasterEdge)
{
    const Gtran transform{{0, 639, 0, 479}, {0, 639, 0, 479}};
    const gks::CellArray array{{{639, 479}, {620, 450}}, {2, 1}, 2, {15, 1},
        Glimit{625, 638, 452, 478}};
    workstation->cellArray(array, transform);
    ASSERT_TRUE(workstation->update());
    Gint color = -1;

    const bool read = workstation->readPixels({637, 477}, {1, 1}, &color, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(15, color);
}

class TestTek4107Output : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        workstation = gks::openTek4107WithSink(std::move(sink));
        ASSERT_NE(nullptr, workstation);
    }

    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestTek4107Output, opensThe4107WithItsFullRasterWindow)
{
    const std::string &commands = terminal->output;

    EXPECT_NE(std::string::npos, commands.find("\x1bRW\x20\x60\x60\x20\x40#ow$_"));
}

TEST_F(TestTek4107Output, programsThe4107SuperSurfacePalette)
{
    terminal->output.clear();

    workstation->setColor(15, {0.25f, 0.5f, 0.75f});
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_EQ("\x1bTG!4?A9C2D;", terminal->output);
}

TEST_F(TestTek4107Output, selectsThe4107NativeDashedLineStyle)
{
    terminal->output.clear();
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const std::vector<Gpoint> points{{0, 0}, {1, 1}};

    workstation->polyline(points, transform, GLN_DASHED, 15, 1, nullptr);
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_EQ(0u, terminal->output.find("\x1bMV7\x1bML?"));
}

TEST_F(TestTek4107Output, selectsThe4107NativeMarkerAtTheHighestColorIndex)
{
    terminal->output.clear();
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    const bool drawn = workstation->drawMarker({0, 0}, transform, nullptr, GMK_DOT, 1, 15, 1);
    const bool written = workstation->update();

    ASSERT_TRUE(drawn);
    ASSERT_TRUE(written);
    EXPECT_EQ("\x1bML?\x1bMM0\x1bLH\x20\x60\x60\x20\x40", terminal->output);
}

TEST_F(TestTek4107Output, emitsThe4107NativeGraphicText)
{
    terminal->output.clear();
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::Text text{{0.25f, 0.25f}, {0.09f, 0}, {0, 0.09f}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 15, 1, 0};

    workstation->drawText(text, transform);
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_EQ("\x1bMQ1\x1bMG1\x1bMN0\x1bMR00\x1bMC090\x1bMT?"
        "\x1bLF\x20\x65\x66\x20\x46\x1bLT1A", terminal->output);
}

TEST_F(TestTek4107Output, reportsTheNativeGraphicTextExtent)
{
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::Text text{{0.25f, 0.25f}, {0.09f, 0}, {0, 0.09f}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 15, 1, 0};
    Gextent extent{};

    const bool realized = workstation->textExtent(text, transform, extent);

    ASSERT_TRUE(realized);
    EXPECT_FLOAT_EQ(0.32f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(0.34f, extent.corner_3.y);
}

TEST_F(TestTek4107Output, clipsASolidTriangleAsANativePanel)
{
    terminal->output.clear();
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::FillArea area{{{0, 0}, {0.5f, 0}, {0.5f, 0.5f}},
        Glimit{0.25f, 0.75f, 0, 1}, GSOLID, 1, 15, {}, {}, {}, {}};

    workstation->fillArea(area, transform);
    const bool written = workstation->update();

    ASSERT_TRUE(written);
    EXPECT_EQ(0u, terminal->output.find("\x1bML?\x1bMP/\x1bLP"));
}

TEST_F(TestTek4107Output, opensOneFourBitGraphicsSurface)
{
    const std::string &commands = terminal->output;

    EXPECT_NE(std::string::npos, commands.find("\x1bRD14"));
}

TEST_F(TestTek4107Output, readsAClippedReversedCellAtIndexFifteen)
{
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::CellArray array{{{1, 0.5f}, {0, 0}}, {2, 1}, 2, {15, 1},
        Glimit{0.25f, 0.75f, 0, 1}};
    workstation->cellArray(array, transform);
    ASSERT_TRUE(workstation->update());
    Gint color = -1;

    const bool read = workstation->readPixels({60, 10}, {1, 1}, &color, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(15, color);
}

TEST_F(TestTerminalRequests, mapsThe4205GinReportToFullCoordinates)
{
    std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
    RequestByteStream *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation = gks::openTek4205WithSink(std::move(sink));
    terminal->output.clear();
    terminal->reads = {"  *", "! "};

    gks::RequestInput *input = workstation->requestInput();
    ASSERT_NE(nullptr, input);
    ASSERT_TRUE(input->begin({GECHO, {0, 479, 0, 359}}));
    const gks::InputEvent report = input->read();
    input->end();

    ASSERT_EQ(gks::InputEventKind::Position, report.kind);
    EXPECT_FLOAT_EQ(40, report.position.x);
    EXPECT_FLOAT_EQ(128, report.position.y);
    EXPECT_EQ("\x1b\x1a\x1f", terminal->output);
}

TEST_F(TestTerminalRequests, showsThe4105DialogForTextInput)
{
    std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
    RequestByteStream *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation = gks::openTek4105WithSink(std::move(sink));
    terminal->output.clear();
    terminal->reads = {"5\r"};

    gks::RequestInput *input = workstation->requestInput();
    ASSERT_NE(nullptr, input);
    ASSERT_TRUE(input->begin({GECHO, {}, {}, GFN_REQUEST_CHOICE}));
    const gks::InputEvent key = input->read();
    input->end();

    EXPECT_EQ('5', key.key);
    EXPECT_EQ("\x1bKA1\x1f\x1bLV1\rChoice: \x1bLV0\x1bKA0\x1f", terminal->output);
}

TEST_F(TestTerminalRequests, requestsValuatorThroughKeyboardBytes)
{
    stream->reads = {"0.25\r"};
    Gqval result{};

    const Gint status = greqval(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.25f, result.value);
}

TEST_F(TestTerminalRequests, decodesAStorageTubeGinReport)
{
    std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
    RequestByteStream *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation = gks::openTek4014WithSink(std::move(sink));
    terminal->reads = {" ", "0 ", "( "};

    gks::RequestInput *input = workstation->requestInput();
    ASSERT_NE(nullptr, input);
    ASSERT_TRUE(input->begin({GECHO, {0, 1023, 0, 1023}}));
    const gks::InputEvent report = input->read();
    const gks::InputEvent trigger = input->read();
    input->end();

    EXPECT_EQ(gks::InputEventKind::Position, report.kind);
    EXPECT_FLOAT_EQ(512, report.position.x);
    EXPECT_FLOAT_EQ(256, report.position.y);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
    EXPECT_EQ("\x1f\x1b\x1a\x1f", terminal->output);
}

TEST_F(TestTerminalRequests, decodesAFragmentedLocatorReport)
{
    stream->reads = {"P", std::string(1, 50), std::string(1, 25) + "\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.25f, result.loc.position.y);
}

TEST_F(TestTerminalRequests, accumulatesStrokeReports)
{
    stream->reads = {"P22P33\r"};
    Gpoint output[2]{};
    Gqstroke stroke{};

    const Gint status = greqstroke(wsId, 1, output, 2, &stroke);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, stroke.status);
    EXPECT_EQ(2u, stroke.count);
}

TEST_F(TestTerminalRequests, requestsValuatorThroughCursorReports)
{
    stream->reads = {"P22\r"};
    Gqval result{};

    const Gint status = greqval(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_GT(result.value, 0);
}

TEST_F(TestTerminalRequests, requestsChoiceThroughKeyboardBytes)
{
    stream->reads = {"3\r"};
    Gchoice result{};

    const Gint status = greqchoice(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(3, result.choice);
}

TEST_F(TestTerminalRequests, requestsStringAcrossReadBoundaries)
{
    stream->reads = {"ab", "c\r"};
    Gchar output[4]{};
    Gistat outcome = GNONE;

    const Gint status = greqstring(wsId, 1, output, sizeof(output), &outcome);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, outcome);
    EXPECT_STREQ("abc", output);
}

TEST_F(TestTerminalRequests, requestsPickThroughCursorReports)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
    stream->reads = {"P22\r"};
    Gqpick result{};

    const Gint status = greqpick(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(1, result.pick.segment);
}

TEST_F(TestTerminalRequests, restoresTheModeAfterKeyboardBreak)
{
    stream->reads = {"\x1b"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNONE, result.status);
    EXPECT_EQ("<>", stream->output);
}

class TestNativeTerminalRequests : public TestGKSOpen,
    public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 17;
    RequestByteStream *terminal = nullptr;
    bool useInteractiveReports = true;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            switch (GetParam())
            {
            case GWSTYPE_VT125: return gks::openVT125WithSink(std::move(sink));
            case GWSTYPE_VT240: return gks::openVT240WithSink(std::move(sink));
            case GWSTYPE_VT241: return gks::openVT241WithSink(std::move(sink));
            case GWSTYPE_VT330: return gks::openVT330WithSink(std::move(sink));
            case GWSTYPE_VT340: return gks::openVT340WithSink(std::move(sink));
            case GWSTYPE_GIGI: return gks::openGigiWithSink(std::move(sink));
            case GWSTYPE_HP2648A: return gks::openHp2648aWithSink(std::move(sink));
            case GWSTYPE_HP2393A: return gks::openHp2393aWithSink(std::move(sink));
            case GWSTYPE_HP2397A: return gks::openHp2397aWithSink(std::move(sink));
            case GWSTYPE_HP2623A: return gks::openHp2623aWithSink(std::move(sink));
            case GWSTYPE_HP2627A: return gks::openHp2627aWithSink(std::move(sink));
            case GWSTYPE_TEK4105: return gks::openTek4105WithSink(std::move(sink));
            case GWSTYPE_TEK4107: return gks::openTek4107WithSink(std::move(sink));
            case GWSTYPE_TEK4111: return gks::openTek4111WithSink(std::move(sink));
            case GWSTYPE_TEK4112: return gks::openTek4112WithSink(std::move(sink));
            case GWSTYPE_TEK4114: return gks::openTek4114WithSink(std::move(sink));
            case GWSTYPE_TEK4113:
            case GWSTYPE_TEK4113_OPTION21:
                return gks::openTek4113WithSink(std::move(sink), GetParam());
            case GWSTYPE_TEK4205: return gks::openTek4205WithSink(std::move(sink));
            case GWSTYPE_TEK4207:
            case GWSTYPE_TEK4208:
            case GWSTYPE_TEK4209: return gks::openTek4207WithSink(std::move(sink));
            case GWSTYPE_TEK4224: return gks::openTek4224WithSink(std::move(sink));
            case GWSTYPE_TEK4225:
            case GWSTYPE_TEK4237: return gks::openTek4237WithSink(std::move(sink));
            case GWSTYPE_TEK4237_8PLANE:
            case GWSTYPE_TEK4236:
            case GWSTYPE_TEK4235_8PLANE: return gks::openTek4225WithSink(std::move(sink));
            case GWSTYPE_TEK4235: return gks::openTek4235WithSink(std::move(sink));
            default: return gks::openTek4014WithSink(std::move(sink), GetParam());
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

    bool storageTube() const
    {
        return GetParam() == GWSTYPE_TEK4010 || GetParam() == GWSTYPE_TEK4014 ||
            GetParam() == GWSTYPE_TEK4014_ENHANCED;
    }

    bool usesHpStatusCursor() const
    {
        return GetParam() == GWSTYPE_HP2393A || GetParam() == GWSTYPE_HP2397A
            || GetParam() == GWSTYPE_HP2623A || GetParam() == GWSTYPE_HP2627A;
    }

    std::string cursorReport(char key)
    {
        if (GetParam() == GWSTYPE_GIGI)
        {
            if (useInteractiveReports)
            {
                return (key == '.' ? std::string{} : std::string(1, key)) + "[48,382]\r";
            }
            return std::string(1, key == '.' ? '\r' : ' ') + "[48,382]\r";
        }
        if (GetParam() == GWSTYPE_VT330 || GetParam() == GWSTYPE_VT340)
        {
            const char prefix = useInteractiveReports ? key : key == '.' ? '\r' : ' ';
            return std::string(1, prefix) + "[48,431]\r";
        }
        if ((GetParam() == GWSTYPE_VT240 || GetParam() == GWSTYPE_VT241) && useInteractiveReports)
        {
            return std::string(1, key) + "[48,382]\r";
        }
        if (GetParam() == GWSTYPE_VT125 || GetParam() == GWSTYPE_VT240 || GetParam() == GWSTYPE_VT241)
        {
            return std::string(1, key == '.' ? '\r' : ' ') + "[48,382]\r";
        }
        if (usesHpStatusCursor() && !useInteractiveReports)
        {
            return key + std::string("+00048,+00048\r");
        }
        if (GetParam() == GWSTYPE_HP2648A || usesHpStatusCursor())
        {
            return "+00048,+00048,0" + std::to_string(static_cast<int>(key)) + "\r";
        }
        const bool baseline = GetParam() == GWSTYPE_TEK4010 || GetParam() == GWSTYPE_TEK4014;
        return key + std::string(baseline ? "!0!0" : " , ,");
    }
};

TEST_F(TestTerminalRequests, reselectsEnhancedVectorStyleAfterGin)
{
    std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
    RequestByteStream *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation =
        gks::openTek4014WithSink(std::move(sink), GWSTYPE_TEK4014_ENHANCED);
    const std::vector<Gpoint> line{{0, 0}, {1, 1}};
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    workstation->polyline(line, transform, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input->begin({GECHO, {0, 100, 0, 100}}));
    input->end();
    terminal->output.clear();

    workstation->polyline(line, transform, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0u, terminal->output.find("\x1b" "c"));
}

TEST_P(TestNativeTerminalRequests, locatesTheGraphicsCursor)
{
    terminal->reads = {cursorReport('a')};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.y);
}

TEST_P(TestNativeTerminalRequests, assemblesAFragmentedCursorReport)
{
    const std::string report = cursorReport('a');
    terminal->reads = {report.substr(0, 2), report.substr(2)};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.y);
}

TEST_P(TestNativeTerminalRequests, collectsAStroke)
{
    terminal->reads = {cursorReport('a'), cursorReport('.')};
    Gpoint points[3]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, 3, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(2u, result.count);
}

TEST_P(TestNativeTerminalRequests, entersAValuator)
{
    terminal->reads = {storageTube() ? cursorReport('a') : "0.25\r"};
    Gqval result{};

    ASSERT_EQ(GERROR_NONE, greqval(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    Gdefval setup{};
    ASSERT_EQ(GERROR_NONE, ginqvalst(wsId, 1, &setup));
    const Gfloat fraction = (48.0f - setup.echoArea.xmin) /
        (setup.echoArea.xmax - setup.echoArea.xmin);
    EXPECT_FLOAT_EQ(storageTube() ? (1.0f - fraction) * setup.low + fraction * setup.high
        : 0.25f, result.value);
}

TEST_P(TestNativeTerminalRequests, entersAChoice)
{
    terminal->reads = {"3\r"};
    Gchoice result{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &result));

    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(3, result.choice);
}

TEST_P(TestNativeTerminalRequests, entersAString)
{
    terminal->reads = {"a", "b\r"};
    char result[3]{};
    Gistat outcome = GNONE;

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, result, sizeof(result), &outcome));

    ASSERT_EQ(GOK, outcome);
    EXPECT_STREQ("ab", result);
}

TEST_P(TestNativeTerminalRequests, picksTheSegmentUnderTheCursor)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
    terminal->reads = {cursorReport('a')};
    Gqpick result{};

    ASSERT_EQ(GERROR_NONE, greqpick(wsId, 1, &result));

    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(1, result.pick.segment);
}

TEST_P(TestNativeTerminalRequests, cancelsACursorRequest)
{
    const char *cancel = "\x1b";
    switch (GetParam())
    {
    case GWSTYPE_GIGI: cancel = "\r"; break;
    case GWSTYPE_VT125:
    case GWSTYPE_VT240:
    case GWSTYPE_VT241:
    case GWSTYPE_VT330:
    case GWSTYPE_VT340: cancel = "\x03"; break;
    }
    terminal->reads = {cancel};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(GNONE, result.status);
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4010, GWSTYPE_TEK4014, GWSTYPE_TEK4014_ENHANCED,
        GWSTYPE_TEK4105, GWSTYPE_TEK4205, GWSTYPE_HP2648A));

INSTANTIATE_TEST_SUITE_P(Tek4107, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4107));

INSTANTIATE_TEST_SUITE_P(Tek4207, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4207));

INSTANTIATE_TEST_SUITE_P(Tek4208, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4208));

INSTANTIATE_TEST_SUITE_P(Tek4209, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4209));

INSTANTIATE_TEST_SUITE_P(Tek4224, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4224));

INSTANTIATE_TEST_SUITE_P(Tek4225, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4225));

class TestTek4225EdgeRequest : public TestNativeTerminalRequests
{
};

TEST_P(TestTek4225EdgeRequest, mapsLegacyCursorReportsBeyondX1023)
{
    Glimit viewport{256, 1279, 0, 1023};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    terminal->reads = {"a\x29\x3f\x27\x3f"};
    Gqloc report{};

    const Gint status = greqloc(wsId, 1, &report);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, report.status);
    EXPECT_FLOAT_EQ(1020.0f / 1023.0f, report.loc.position.x);
    EXPECT_FLOAT_EQ(1020.0f / 1023.0f, report.loc.position.y);
}

INSTANTIATE_TEST_SUITE_P(Tek4225, TestTek4225EdgeRequest,
    testing::Values(GWSTYPE_TEK4225));

INSTANTIATE_TEST_SUITE_P(Tek4235, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4235, GWSTYPE_TEK4235_8PLANE));

INSTANTIATE_TEST_SUITE_P(Tek4235, TestTek4225EdgeRequest,
    testing::Values(GWSTYPE_TEK4235, GWSTYPE_TEK4235_8PLANE));

INSTANTIATE_TEST_SUITE_P(Tek4236, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4236));

INSTANTIATE_TEST_SUITE_P(Tek4236, TestTek4225EdgeRequest,
    testing::Values(GWSTYPE_TEK4236));

INSTANTIATE_TEST_SUITE_P(Tek4237, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4237, GWSTYPE_TEK4237_8PLANE));

INSTANTIATE_TEST_SUITE_P(Tek4237, TestTek4225EdgeRequest,
    testing::Values(GWSTYPE_TEK4237, GWSTYPE_TEK4237_8PLANE));

INSTANTIATE_TEST_SUITE_P(VT125, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_VT125));

INSTANTIATE_TEST_SUITE_P(VT240, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_VT240));

class TestRegisRubberBand : public TestNativeTerminalRequests
{
protected:
    void initializeLocator(Gint pet, const Gloc &initial, const Glimit &echoArea)
    {
        Gdefloc setup{pet, echoArea, initial.position};
        ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
        terminal->output.clear();
    }
};

TEST_P(TestRegisRubberBand, erasesTheSameLineOnCancellation)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(4, {0, {0.25f, 0.25f}}, {0, 95, 0, 95}));
    terminal->reads = {"\x1b[C", "\x03"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GNONE, result.status);
    const std::size_t start = terminal->output.find("P(B)P[");
    ASSERT_NE(std::string::npos, start);
    const std::size_t end = terminal->output.find("P(E)", start);
    ASSERT_NE(std::string::npos, end);
    const std::string command = terminal->output.substr(start, end - start + 4);
    EXPECT_NE(std::string::npos, terminal->output.find(command, end + 4));
}

TEST_P(TestRegisRubberBand, clipsTheRectangleWithoutTogglingItsCornersTwice)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(5, {0, {0.25f, 0.25f}}, {25, 95, 0, 95}));
    terminal->reads = {"\x1b[C", "\x1b[A", "\x03"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, terminal->output.find("V(W(C"));
    EXPECT_EQ(std::string::npos, terminal->output.find("R(P(I))"));
}

TEST_P(TestRegisRubberBand, leavesTheRasterAloneWhenEchoIsOff)
{
    ASSERT_NO_FATAL_FAILURE(initializeLocator(4, {0, {0.25f, 0.25f}}, {0, 95, 0, 95}));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));
    terminal->reads = {"\x1b[C", "\x03"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(std::string::npos, terminal->output.find("V(W(C"));
}

INSTANTIATE_TEST_SUITE_P(Reversible, TestRegisRubberBand, testing::Values(
    GWSTYPE_VT125, GWSTYPE_VT240, GWSTYPE_VT241, GWSTYPE_VT330, GWSTYPE_VT340, GWSTYPE_GIGI));

class TestGigiRubberBand : public TestRegisRubberBand {};

TEST_P(TestGigiRubberBand, retainsTheForegroundOfTheColorGroupUnderTheEcho)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Grect rectangle{{0.25f, 0.5f}, {0.5f, 0}};
    Gidim dimensions{1, 1};
    Gint red = 2;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &red));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(initializeLocator(4, {0, {0.25f, 0.25f}}, {0, 95, 0, 95}));
    terminal->reads = {"\x1b[C", "\x03"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, terminal->output.find("P11111111,A0,I2))"));
}

INSTANTIATE_TEST_SUITE_P(Gigi, TestGigiRubberBand, testing::Values(GWSTYPE_GIGI));

class TestVT240ReportFraming : public TestNativeTerminalRequests
{
};

TEST_P(TestVT240ReportFraming, decodesAReportAfterAMultibyteKey)
{
    terminal->reads = {"\x1b[", "11~[48,382]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
}

INSTANTIATE_TEST_SUITE_P(VT240, TestVT240ReportFraming, testing::Values(GWSTYPE_VT240));

INSTANTIATE_TEST_SUITE_P(VT241, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_VT241));

INSTANTIATE_TEST_SUITE_P(VT241, TestVT240ReportFraming, testing::Values(GWSTYPE_VT241));

INSTANTIATE_TEST_SUITE_P(VT330, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_VT330));

class TestVT330ReportFraming : public TestNativeTerminalRequests
{
};

TEST_P(TestVT330ReportFraming, decodesFractionalCoordinates)
{
    terminal->reads = {"a[48.", "5,431]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(48.5f / 96, result.loc.position.x);
}

TEST_P(TestVT330ReportFraming, selectsOneShotReporting)
{
    terminal->reads = {cursorReport('a')};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, terminal->output.find("R(I0)R(P(I))"));
}

INSTANTIATE_TEST_SUITE_P(VT330, TestVT330ReportFraming, testing::Values(GWSTYPE_VT330));

INSTANTIATE_TEST_SUITE_P(VT340, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_VT340));

INSTANTIATE_TEST_SUITE_P(VT340, TestVT330ReportFraming, testing::Values(GWSTYPE_VT340));

INSTANTIATE_TEST_SUITE_P(Gigi, TestNativeTerminalRequests, testing::Values(GWSTYPE_GIGI));

INSTANTIATE_TEST_SUITE_P(Hp2393a, TestNativeTerminalRequests, testing::Values(GWSTYPE_HP2393A));

INSTANTIATE_TEST_SUITE_P(Hp2397a, TestNativeTerminalRequests, testing::Values(GWSTYPE_HP2397A));

INSTANTIATE_TEST_SUITE_P(Hp2623a, TestNativeTerminalRequests, testing::Values(GWSTYPE_HP2623A));

class TestHp2623aCursorRequests : public TestNativeTerminalRequests {};

TEST_P(TestHp2623aCursorRequests, releasesTheCursorAfterBreakingAWait)
{
    terminal->output.clear();
    terminal->reads = {"\x03"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNONE, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1b*dL"));
}

TEST_P(TestHp2623aCursorRequests, readsThePositionAfterASilentKey)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));
    terminal->output.clear();
    terminal->reads = {"a", "+00048,", "+00096\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(1.0f, result.loc.position.y);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1b*s3^\x11\r"));
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1b*s4^"));
}

TEST_P(TestHp2623aCursorRequests, keepsWaitingForADocumentedKeyboardTrigger)
{
    terminal->reads = {"+00024,+00024,128\r", "+00048,+00048,065\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
}

INSTANTIATE_TEST_SUITE_P(Hp2623a, TestHp2623aCursorRequests, testing::Values(GWSTYPE_HP2623A));

INSTANTIATE_TEST_SUITE_P(Hp2627a, TestNativeTerminalRequests, testing::Values(GWSTYPE_HP2627A));

class TestHp2627aCursorRequests : public TestNativeTerminalRequests {};

TEST_P(TestHp2627aCursorRequests, readsAnImmediatePositionAfterASilentKey)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));
    terminal->output.clear();
    terminal->reads = {"a", "+00048,", "+00096\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(1.0f, result.loc.position.y);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1b*s3^\x11\r"));
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1b*s4^"));
}

TEST_P(TestHp2627aCursorRequests, waitsForAKeyAfterAnUnverifiedPeripheralCode)
{
    terminal->reads = {"+00024,+00024,128\r", "+00048,+00048,065\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
}

INSTANTIATE_TEST_SUITE_P(Hp2627a, TestHp2627aCursorRequests, testing::Values(GWSTYPE_HP2627A));

class TestGigiReportFraming : public TestNativeTerminalRequests {};

TEST_P(TestGigiReportFraming, requestsTheInteractivePosition)
{
    terminal->reads = {"[48,382]\r"};
    Gqloc result{};
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, terminal->output.find("R(P(I))\x1b\\"));
}

TEST_P(TestGigiReportFraming, acceptsBarePositionsFollowingAnsiTraffic)
{
    terminal->reads = {"\x1b[12;", "5R[48,", "382]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
}

TEST_P(TestGigiReportFraming, stopsAtTheDeleteCancellationReply)
{
    terminal->reads = {"\r", "[48,382]\r"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNONE, result.status);
}

TEST_P(TestGigiReportFraming, queriesPositionWithoutEnteringTheLocatorForNoEcho)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));
    terminal->reads = {"\r", "[48,382]\r"};
    terminal->output.clear();
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, terminal->output.find("R(P)\x1b\\"));
}

INSTANTIATE_TEST_SUITE_P(Gigi, TestGigiReportFraming, testing::Values(GWSTYPE_GIGI));

class TestNativeTerminalContinuousInput : public TestNativeTerminalRequests
{
protected:
    TestNativeTerminalContinuousInput() { useInteractiveReports = false; }

    std::string cursorSample()
    {
        return usesHpStatusCursor() || GetParam() == GWSTYPE_HP2648A
            ? "+00048,+00048\r" : cursorReport('a');
    }

    Gevent awaitReport()
    {
        Gevent event{};
        EXPECT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
        return event;
    }
};

TEST_P(TestNativeTerminalContinuousInput, samplesTheCursorWithoutBlocking)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {cursorSample()};
    Gloc measure{};

    const Gint status = gsampleloc(wsId, 1, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.5f, measure.position.x);
}

TEST_P(TestNativeTerminalContinuousInput, samplesTheCurrentStroke)
{
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {cursorSample()};
    Gpoint point{};
    Gqstroke measure{};

    const Gint status = gsamplestroke(wsId, 1, &point, 1, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1u, measure.count);
}

TEST_P(TestNativeTerminalContinuousInput, samplesTheCurrentValuator)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {storageTube() ? cursorReport('a') : "0.25"};
    Gfloat measure{};

    const Gint status = gsampleval(wsId, 1, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_GT(measure, 0.0f);
}

TEST_P(TestNativeTerminalContinuousInput, samplesTheCurrentChoice)
{
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {"3"};
    Gchoice measure{};

    const Gint status = gsamplechoice(wsId, 1, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(3, measure.choice);
}

TEST_P(TestNativeTerminalContinuousInput, samplesTheCurrentPick)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint line[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(line), line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {cursorSample()};
    Gqpick measure{};

    const Gint status = gsamplepick(wsId, 1, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GP_OK, measure.status);
}

TEST_P(TestNativeTerminalContinuousInput, samplesTheCurrentString)
{
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {"a", "b"};
    char measure[3]{};

    const Gint status = gsamplestring(wsId, 1, measure, sizeof(measure));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_STREQ("ab", measure);
}

TEST_P(TestNativeTerminalContinuousInput, deliversLocatorEvents)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {cursorReport('a')};

    const Gevent event = awaitReport();

    EXPECT_EQ(GLOCATOR, event.inputClass);
}

TEST_P(TestNativeTerminalContinuousInput, deliversStrokeEvents)
{
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {cursorReport('a'), cursorReport('.')};

    const Gevent event = awaitReport();

    EXPECT_EQ(GISTROKE, event.inputClass);
}

TEST_P(TestNativeTerminalContinuousInput, deliversValuatorEvents)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {storageTube() ? cursorReport('a') : "0.25\r"};

    const Gevent event = awaitReport();

    EXPECT_EQ(GVALUATOR, event.inputClass);
}

TEST_P(TestNativeTerminalContinuousInput, deliversChoiceEvents)
{
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {"3\r"};

    const Gevent event = awaitReport();

    EXPECT_EQ(GCHOICE, event.inputClass);
}

TEST_P(TestNativeTerminalContinuousInput, deliversPickEvents)
{
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {cursorReport('a')};

    const Gevent event = awaitReport();

    EXPECT_EQ(GPICK, event.inputClass);
}

TEST_P(TestNativeTerminalContinuousInput, deliversStringEvents)
{
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {"ab\r"};

    const Gevent event = awaitReport();

    EXPECT_EQ(GISTRING, event.inputClass);
}

TEST_P(TestNativeTerminalContinuousInput, rearmsAfterDeliveringACursorReport)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {cursorReport('a')};
    ASSERT_EQ(GLOCATOR, awaitReport().inputClass);
    terminal->reads = {cursorReport('b')};

    const Gevent event = awaitReport();

    EXPECT_EQ(GLOCATOR, event.inputClass);
}

class TestHp2648aSampling : public TestNativeTerminalContinuousInput {};

TEST_P(TestHp2648aSampling, mapsASplitImmediateReportThroughBothTransforms)
{
    Glimit world{100, 140, 200, 280};
    Glimit normalized{0.1f, 0.9f, 0.1f, 0.9f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &world));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &normalized));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetviewportinputpri(1, 0, GHIGHER));
    Gloc initial{1, {120, 240}};
    const Glimit area{0, 96, 0, 96};
    const Gdefloc setup{1, area, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {"+00030,+", "00066\r"};
    Gloc measure{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &measure));

    EXPECT_EQ(1, measure.transform);
    EXPECT_NEAR(110.625f, measure.position.x, 0.0001f);
    EXPECT_NEAR(258.75f, measure.position.y, 0.0001f);
}

TEST_P(TestHp2648aSampling, positionsTheCursorBeforeTheImmediateReport)
{
    Gloc initial{0, {0.25f, 0.75f}};
    const Glimit area{0, 96, 0, 96};
    const Gdefloc setup{1, area, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {"+00024,+00072\r"};
    terminal->output.clear();
    Gloc measure{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &measure));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b*d24,72O\x1b*s3^\x11\r"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestHp2648aSampling, rearmsWithAKeyedReportAfterLeavingSampleMode)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {"+00048,+00048\r"};
    Gloc measure{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &measure));
    terminal->output.clear();
    terminal->reads = {cursorReport('a')};
    Gqloc requested{};

    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GECHO));
    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &requested));

    EXPECT_EQ(GOK, requested.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1b*s4^\x11"));
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1b*s3^\x11"));
}

static Gint setHp2648aZoom(Gint wsId, const Ghp2648azoom &view)
{
    Gescin input{};
    input.workstation = {wsId, &view, sizeof(view)};
    return gescape(GESC_HP2648A_SET_ZOOM, &input, 0, nullptr, nullptr);
}

TEST_P(TestHp2648aSampling, reportsMemoryCoordinatesUnderHardwareZoom)
{
    const Ghp2648azoom view{1, 8, {40, 70}};
    ASSERT_EQ(GERROR_NONE, setHp2648aZoom(wsId, view));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {"+00024,+00072\r"};
    Gloc measure{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &measure));

    EXPECT_FLOAT_EQ(0.25f, measure.position.x);
    EXPECT_FLOAT_EQ(0.75f, measure.position.y);
}

TEST_P(TestHp2648aSampling, restoresTheCommittedViewAfterAShortPanWrite)
{
    const Ghp2648azoom view{1, 8, {100, 200}};
    ASSERT_EQ(GERROR_NONE, setHp2648aZoom(wsId, view));
    terminal->failNextWrite = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, setHp2648aZoom(wsId, {1, 8, {120, 200}}));
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, setHp2648aZoom(wsId, view));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b*dC\x1b*d8i100,200jG"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestHp2648aSampling, restoresTheRequestedCenterAfterTheCursorCanPan)
{
    const Ghp2648azoom view{1, 8, {100, 200}};
    ASSERT_EQ(GERROR_NONE, setHp2648aZoom(wsId, view));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {"+00024,+00072\r"};
    Gloc measure{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &measure));
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, setHp2648aZoom(wsId, view));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b*d100,200J"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

INSTANTIATE_TEST_SUITE_P(Hp2648a, TestHp2648aSampling, testing::Values(GWSTYPE_HP2648A));

INSTANTIATE_TEST_SUITE_P(Storage, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4010, GWSTYPE_TEK4014, GWSTYPE_TEK4014_ENHANCED));

class TestColorTerminalContinuousInput : public TestNativeTerminalRequests {};

TEST_P(TestColorTerminalContinuousInput, restoresTheDialogAfterLeavingSampleMode)
{
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GSAMPLE, GECHO));
    terminal->output.clear();
    terminal->reads = {"x"};
    char measure[2]{};
    ASSERT_EQ(GERROR_NONE, gsamplestring(wsId, 1, measure, sizeof(measure)));

    const Gint status = gsetstringmode(wsId, 1, GREQUEST, GNOECHO);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("\x1bKA1\x1f\x1bLV1\rString: \rString: x\x1bLV0\x1bKA0\x1f",
        terminal->output);
}

INSTANTIATE_TEST_SUITE_P(Tek4105, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4105));

INSTANTIATE_TEST_SUITE_P(Tek4105, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4105));

INSTANTIATE_TEST_SUITE_P(Tek4107, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4107));

INSTANTIATE_TEST_SUITE_P(Tek4107, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4107));

INSTANTIATE_TEST_SUITE_P(Tek4111, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4111));

INSTANTIATE_TEST_SUITE_P(Tek4111, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4111));

INSTANTIATE_TEST_SUITE_P(Tek4111, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4111));

class TestTek4111Input : public TestNativeTerminalRequests {};

TEST_P(TestTek4111Input, keepsAPartialReportAcrossAPollTimeout)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    const std::string report = cursorReport('a');
    terminal->reads = {report.substr(0, 3)};
    Gloc position{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &position));
    terminal->reads = {report.substr(3)};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &position));

    EXPECT_FLOAT_EQ(0.5f, position.position.x);
}

TEST_P(TestTek4111Input, cancelsTheTerminalGinModeAfterAKeyboardBreak)
{
    terminal->output.clear();
    terminal->reads = {"\x1b"};
    Gqloc position{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &position));

    const std::string_view cancel = "\x1bKC";
    ASSERT_GE(terminal->output.size(), cancel.size());
    EXPECT_EQ(cancel, std::string_view{terminal->output}.substr(terminal->output.size() - cancel.size()));
}

TEST_P(TestTek4111Input, finishesACompletedReportWithoutFlushingTerminalQueues)
{
    terminal->output.clear();
    terminal->reads = {cursorReport('a')};
    Gqloc position{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &position));

    EXPECT_EQ(std::string::npos, terminal->output.find("\x1bKC"));
}

INSTANTIATE_TEST_SUITE_P(Tek4111, TestTek4111Input,
    testing::Values(GWSTYPE_TEK4111));

INSTANTIATE_TEST_SUITE_P(Tek4112, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4112));

INSTANTIATE_TEST_SUITE_P(Tek4112, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4112));

INSTANTIATE_TEST_SUITE_P(Tek4112, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4112));

INSTANTIATE_TEST_SUITE_P(Tek4113, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

INSTANTIATE_TEST_SUITE_P(Tek4113, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

INSTANTIATE_TEST_SUITE_P(Tek4113, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

class TestTek4113Dialog : public TestNativeTerminalRequests {};

TEST_P(TestTek4113Dialog, setsWhiteTextOverTheTransparentDialogSurface)
{
    const std::string &output = terminal->output;

    const std::size_t surface = output.find("\x1bLS2");

    ASSERT_NE(std::string::npos, surface);
    EXPECT_NE(std::string::npos, output.find("\x1bLI100", surface));
}

INSTANTIATE_TEST_SUITE_P(Tek4113, TestTek4113Dialog,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

INSTANTIATE_TEST_SUITE_P(Tek4114, TestNativeTerminalRequests,
    testing::Values(GWSTYPE_TEK4114));

INSTANTIATE_TEST_SUITE_P(Tek4114, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4114));

INSTANTIATE_TEST_SUITE_P(Tek4114, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4114));

class TestTek4114Input : public TestNativeTerminalRequests {};

TEST_P(TestTek4114Input, promptsOnTheRefreshDialogWithoutChangingTheStoredPicture)
{
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GREQUEST, GECHO));
    terminal->output.clear();
    terminal->reads = {"A\r"};
    char text[4]{};
    Gistat outcome = GNONE;

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, text, sizeof(text), &outcome));

    const terminal_test::TerminalBytes expected{
        "\x1bKA1\x1f\x1bLV1\rString: \rString: A\x1bLV0\x1bKA0\x1f"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{terminal->output}));
}

INSTANTIATE_TEST_SUITE_P(Tek4114, TestTek4114Input, testing::Values(GWSTYPE_TEK4114));

class TestTek4112Input : public TestNativeTerminalRequests {};

TEST_P(TestTek4112Input, keepsAPartialGinReportAcrossAnIdlePoll)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    const std::string report = cursorReport('a');
    terminal->reads = {report.substr(0, 3)};
    Gloc sampled{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &sampled));
    terminal->reads = {report.substr(3)};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &sampled));

    EXPECT_FLOAT_EQ(0.5f, sampled.position.x);
}

TEST_P(TestTek4112Input, cancelsAnArmedGinRequestWithTheTerminalCancelCommand)
{
    terminal->output.clear();
    terminal->reads = {"\x1b"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    const terminal_test::TerminalBytes expected{"\x1bNU0\x1b\x1a\x1bKC"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{terminal->output}));
}

class TestTek4112Stream : public TestNativeTerminalRequests
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestNativeTerminalRequests::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    Gint failVectorWrite()
    {
        terminal->failNextWrite = true;
        Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
        return gpolyline(2, points);
    }
};

TEST_P(TestTek4112Stream, reportsAShortWriteThroughGks)
{
    const Gint status = failVectorWrite();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}

TEST_P(TestTek4112Stream, cancelsTheInterruptedCommandBeforeRegenerating)
{
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, failVectorWrite());
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{"\x1bKC\x1bNE0\x1b%!0"};
    EXPECT_EQ(expected,
        (terminal_test::TerminalBytes{terminal->output.substr(0, expected.bytes.size())}));
}

INSTANTIATE_TEST_SUITE_P(Tek4112, TestTek4112Stream,
    testing::Values(GWSTYPE_TEK4112));

INSTANTIATE_TEST_SUITE_P(OriginalRaster4110, TestTek4112Input,
    testing::Values(GWSTYPE_TEK4112, GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

INSTANTIATE_TEST_SUITE_P(Tek4114, TestTek4112Input, testing::Values(GWSTYPE_TEK4114));

class TestTek4114Stream : public TestTek4112Stream {};

TEST_P(TestTek4114Stream, reportsTheInterruptedVectorWriteThroughGks)
{
    const Gint status = failVectorWrite();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}

TEST_P(TestTek4114Stream, restoresTheRetainedPictureAfterAnInterruptedVectorWrite)
{
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, failVectorWrite());
    terminal->output.clear();
    terminal->reads = {"%  7?"};

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::size_t page = terminal->output.find("\x1b\x0c");
    ASSERT_NE(std::string::npos, page);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bLG", page));
}

INSTANTIATE_TEST_SUITE_P(Tek4114, TestTek4114Stream, testing::Values(GWSTYPE_TEK4114));

INSTANTIATE_TEST_SUITE_P(Tek4205, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4205));

INSTANTIATE_TEST_SUITE_P(Tek4205, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4205));

INSTANTIATE_TEST_SUITE_P(Tek4207, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4207));

INSTANTIATE_TEST_SUITE_P(Tek4207, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4207));

INSTANTIATE_TEST_SUITE_P(Tek4208, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4208));

INSTANTIATE_TEST_SUITE_P(Tek4208, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4208));

INSTANTIATE_TEST_SUITE_P(Tek4209, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4209));

INSTANTIATE_TEST_SUITE_P(Tek4209, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4209));

INSTANTIATE_TEST_SUITE_P(Tek4224, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4224));

INSTANTIATE_TEST_SUITE_P(Tek4224, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4224));

INSTANTIATE_TEST_SUITE_P(Tek4225, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4225));

INSTANTIATE_TEST_SUITE_P(Tek4225, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4225));

INSTANTIATE_TEST_SUITE_P(Tek4235, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4235, GWSTYPE_TEK4235_8PLANE));

INSTANTIATE_TEST_SUITE_P(Tek4235, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4235, GWSTYPE_TEK4235_8PLANE));

INSTANTIATE_TEST_SUITE_P(Tek4236, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4236));

INSTANTIATE_TEST_SUITE_P(Tek4236, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4236));

INSTANTIATE_TEST_SUITE_P(Tek4237, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4237, GWSTYPE_TEK4237_8PLANE));

INSTANTIATE_TEST_SUITE_P(Tek4237, TestColorTerminalContinuousInput,
    testing::Values(GWSTYPE_TEK4237, GWSTYPE_TEK4237_8PLANE));

INSTANTIATE_TEST_SUITE_P(VT125, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_VT125));

INSTANTIATE_TEST_SUITE_P(VT240, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_VT240));

INSTANTIATE_TEST_SUITE_P(VT241, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_VT241));

INSTANTIATE_TEST_SUITE_P(VT330, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_VT330));

INSTANTIATE_TEST_SUITE_P(VT340, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_VT340));

INSTANTIATE_TEST_SUITE_P(Gigi, TestNativeTerminalContinuousInput, testing::Values(GWSTYPE_GIGI));

class TestGigiContinuousInput : public TestNativeTerminalContinuousInput {};

TEST_P(TestGigiContinuousInput, usesNonblockingPositionQueriesWithEcho)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {cursorReport('.')};
    terminal->output.clear();
    Gloc measure{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &measure));

    EXPECT_NE(std::string::npos, terminal->output.find("R(P)\x1b\\"));
    EXPECT_EQ(std::string::npos, terminal->output.find("R(P(I))"));
}

TEST_P(TestGigiContinuousInput, samplesCoordinatesAmidFragmentedAnsiCursorTraffic)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {"\r\x1b[12;", "5R[48,", "382]\r"};
    Gloc measure{};

    const Gint status = gsampleloc(wsId, 1, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.5f, measure.position.x);
}

TEST_P(TestGigiContinuousInput, ignoresFragmentedAnsiRepliesBeforeTheTrigger)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {"\x1b[12;", "5R", cursorReport('.')};
    Gloc measure{};

    const Gint status = gsampleloc(wsId, 1, &measure);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.5f, measure.position.x);
}

TEST_P(TestGigiContinuousInput, rearmsAfterKeyboardCancellation)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));
    terminal->reads = {"\x03"};
    ASSERT_EQ(GNCLASS, awaitReport().inputClass);

    terminal->reads = {cursorReport('.')};
    const Gevent event = awaitReport();

    EXPECT_EQ(GLOCATOR, event.inputClass);
}

TEST_P(TestGigiContinuousInput, restoresOneShotLocatorAfterSwitchingToRequest)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {cursorReport('.')};
    Gloc measure{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &measure));
    terminal->output.clear();
    terminal->reads = {"[48,382]\r"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GECHO));
    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, terminal->output.find("R(P(I))\x1b\\"));
}

INSTANTIATE_TEST_SUITE_P(Gigi, TestGigiContinuousInput, testing::Values(GWSTYPE_GIGI));

INSTANTIATE_TEST_SUITE_P(Hp2393a, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_HP2393A));

INSTANTIATE_TEST_SUITE_P(Hp2397a, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_HP2397A));

INSTANTIATE_TEST_SUITE_P(Hp2623a, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_HP2623A));

class TestHp2623aEvents : public TestNativeTerminalContinuousInput {};

TEST_P(TestHp2623aEvents, rearmsTheCursorWaitAfterNativeDrawing)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));
    ASSERT_EQ(GNCLASS, awaitReport().inputClass);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint line[]{{0, 0.5f}, {1, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    terminal->output.clear();

    const Gevent event = awaitReport();

    EXPECT_EQ(GNCLASS, event.inputClass);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1b*s4^\x11"));
}

INSTANTIATE_TEST_SUITE_P(Hp2623a, TestHp2623aEvents, testing::Values(GWSTYPE_HP2623A));

INSTANTIATE_TEST_SUITE_P(Hp2627a, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_HP2627A));

class TestHp2627aEvents : public TestNativeTerminalContinuousInput {};

TEST_P(TestHp2627aEvents, rearmsAnEchoedWaitAfterColoredOutput)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));
    ASSERT_EQ(GNCLASS, awaitReport().inputClass);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
    Gpoint line[]{{0, 0.5f}, {1, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    terminal->output.clear();

    const Gevent event = awaitReport();

    EXPECT_EQ(GNCLASS, event.inputClass);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1b*s4^\x11"));
}

INSTANTIATE_TEST_SUITE_P(Hp2627a, TestHp2627aEvents, testing::Values(GWSTYPE_HP2627A));

class TestHp2397aEventQueue : public TestNativeTerminalContinuousInput {};

TEST_P(TestHp2397aEventQueue, ordersReportsFromTheSubscribedDevices)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {cursorReport('a'), "3\r"};

    const Gevent first = awaitReport();
    const Gevent second = awaitReport();

    EXPECT_EQ(GLOCATOR, first.inputClass);
    EXPECT_EQ(GCHOICE, second.inputClass);
}

INSTANTIATE_TEST_SUITE_P(Hp2397a, TestHp2397aEventQueue, testing::Values(GWSTYPE_HP2397A));

INSTANTIATE_TEST_SUITE_P(Hp2648a, TestNativeTerminalContinuousInput,
    testing::Values(GWSTYPE_HP2648A));

using terminal_test::openPreserving;
using terminal_test::TerminalBytes;
using terminal_test::TestTerminalCapture;

class TestHp2623aCapture : public terminal_test::TestHpVectorCapture
{
protected:
    TestHp2623aCapture() : TestHpVectorCapture(GWSTYPE_HP2623A) {}
};

TEST_F(TestHp2623aCapture, writesGraphicsLifecycleCommandsToAFileConnection)
{
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));

    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*dA\x1b*dD"}), readOutput());
}

class TestHp2393aCapture : public terminal_test::TestHpVectorCapture
{
protected:
    TestHp2393aCapture() : TestHpVectorCapture(GWSTYPE_HP2393A) {}
};

TEST_F(TestHp2393aCapture, replaysMixedPrimitivesInRetainedOrder)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint line[]{{0, 0.5f}, {1, 0.5f}};
    Gpoint polygon[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(line), line));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(polygon), polygon));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    viewport = {0, 50, 0, 50};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("\x1b*dA\x1b*pfa0,25 50,25Z\x1b*pfas13,13 38,13 38,38T",
        readOutput().bytes.substr(offset));
}

TEST_F(TestHp2393aCapture, reportsTheReplacedPatternRepresentation)
{
    Gint initial[4]{1, 0, 0, 1};
    Gptbundl pattern{{2, 2}, initial};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, 4, &pattern));
    Gint output[4]{};
    Gptbundl realized{{}, output};

    const Gint status = ginqpatrep(wsId, 1, GREALIZED, 4, &realized);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(2, realized.dimensions.x_dim);
    EXPECT_EQ(2, realized.dimensions.y_dim);
    EXPECT_EQ((std::vector<Gint>{1, 0, 0, 1}),
        (std::vector<Gint>{std::begin(output), std::end(output)}));
}

class TestTek420xOutput : public TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTek420xOutput() : TestTerminalCapture(GetParam()) {}
};

TEST_P(TestTek420xOutput, opensTheFullFourBitRasterWindow)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find(
        "\x1bRD14\x1bRC1\x1bTM110\x1bRW\x20\x60\x60\x20\x40#ow$_"));
}

TEST_P(TestTek420xOutput, preservesTheConnectionAndWorkstationType)
{
    Gint count = 0;
    Gwsct connection{};

    const Gint status = ginqwsconntype(wsId, 1, &count, &connection);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GetParam(), connection.type);
    EXPECT_STREQ(path.c_str(), connection.conn);
}

INSTANTIATE_TEST_SUITE_P(Shared4200Profiles, TestTek420xOutput,
    testing::Values(GWSTYPE_TEK4208, GWSTYPE_TEK4209),
    [](const testing::TestParamInfo<Gwstype> &info) {
        return info.param == GWSTYPE_TEK4208 ? "Tek4208" : "Tek4209";
    });

class TestTEK4235 : public TestTerminalCapture
{
protected:
    TestTEK4235() : TestTerminalCapture(GWSTYPE_TEK4235) {}
};

TEST_F(TestTEK4235, selectsTheConfiguredSurface)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find("\x1bRD14\x1bRC1\x1bTM110"));
}

TEST_F(TestTEK4235, reportsTheConfiguredPaletteSize)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4235, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(16, facilities.colors);
}

class TestTEK4235_8PLANE : public TestTerminalCapture
{
protected:
    TestTEK4235_8PLANE() : TestTerminalCapture(GWSTYPE_TEK4235_8PLANE) {}
};

TEST_F(TestTEK4235_8PLANE, selectsTheConfiguredSurface)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find("\x1bRD18\x1bRC1\x1bTM110"));
}

TEST_F(TestTEK4235_8PLANE, reportsTheConfiguredPaletteSize)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4235_8PLANE, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(256, facilities.colors);
}

TEST_F(TestTEK4235, realizesNativeLineWidth)
{
    const Glnbundl requested{GLN_SOLID, 12.0f, 1};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(wsId, 1, &requested));
    Glnbundl realized{};

    const Gint status = ginqlinerep(wsId, 1, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(12.0f, realized.width);
}

class TestGigi : public TestTerminalCapture
{
protected:
    TestGigi() : TestTerminalCapture(GWSTYPE_GIGI) {}
};

TEST_F(TestGigi, opensWithVk100RegisFraming)
{
    const TerminalBytes output = readOutput();

    EXPECT_EQ((TerminalBytes{"\x1bPp;S(A[0,0][767,479])S(I0)W(V,A0,S0,N0)\x1b\\"
        "\x1bPp;S(E)\x1b\\"}), output);
}

TEST_F(TestGigi, reportsThePhysicalRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_GIGI, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(768, size.raster.x);
    EXPECT_EQ(240, size.raster.y);
}

TEST_F(TestGigi, preservesTheConnection)
{
    Gint count = 0;
    Gwsct connection{};

    const Gint status = ginqwsconntype(wsId, 1, &count, &connection);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GWSTYPE_GIGI, connection.type);
    EXPECT_STREQ(path.c_str(), connection.conn);
}

TEST_F(TestGigi, closesTheRegisString)
{
    const Gint error = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, error);
    const std::string bytes = readOutput().bytes;
    EXPECT_EQ(bytes.size(), bytes.rfind("\x1b\\\x1b\\") + 4);
}

TEST_F(TestGigi, drawsDotsWithTheSinglePixelVector)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint point{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("P[120,238]V[]"));
}

TEST_F(TestGigi, drawsNominalCirclesWithTheCurveCommand)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    Gpoint point{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("P[120,238]C[+3]"));
}

TEST_F(TestGigi, usesVectorsForNonNominalCircles)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));
    const std::size_t startup = readOutput().bytes.size();
    Gpoint point{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));

    const std::string output = readOutput().bytes.substr(startup);
    EXPECT_EQ(std::string::npos, output.find("C["));
    EXPECT_NE(std::string::npos, output.find("V["));
}

TEST_F(TestGigi, usesVectorsForClippedCircles)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    const std::size_t startup = readOutput().bytes.size();
    Gpoint point{0, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));

    const std::string output = readOutput().bytes.substr(startup);
    EXPECT_EQ(std::string::npos, output.find("C["));
    EXPECT_NE(std::string::npos, output.find("V["));
}

TEST_F(TestGigi, reusesVectorAttributesAcrossDraws)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    Gpoint line[]{{0, 0}, {1, 0}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));

    EXPECT_EQ((TerminalBytes{"\x1bPp;P[0,478]V[239,478]\x1b\\"}),
        (TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestGigiText : public TestGigi
{
protected:
    Gpoint anchor{0.25f, 0.25f};

    void SetUp() override
    {
        TestGigi::SetUp();
        Glimit viewport{0, 100, 0, 100};
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    }
};

TEST_F(TestGigiText, drawsQuotedGraphicsTextInTheBuiltInAlphabet)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A\"B"));

    EXPECT_EQ((TerminalBytes{"\x1bPp;W(I7)W(P11111111)"
        "P[25,410]T(S1,D0,I0,A0)\"A\"\"B\"\x1b\\"}),
        (TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestGigiText, measuresTheNativeCharacterCells)
{
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "AB", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.43f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.35f, extent.corner_3.y);
}

TEST_F(TestGigiText, usesStrokesForClippedGraphicsText)
{
    anchor.x = 0.9f;
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    const std::string rendered = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, rendered.find("T("));
    EXPECT_NE(std::string::npos, rendered.find("V["));
}

TEST_F(TestGigiText, measuresTheStrokeFallbackForUnmappedAttributes)
{
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.5f));
    Gextent actual{};
    Gextent strokes{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &actual));
    Gtxfp font{1, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &strokes));

    EXPECT_FLOAT_EQ(strokes.concat.x, actual.concat.x);
    EXPECT_FLOAT_EQ(strokes.corner_3.y, actual.corner_3.y);
}

class TestGigiRaster : public TestGigi
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGigi::SetUp());
        Glimit viewport{0, 16, 0, 16};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

TEST_F(TestGigiRaster, drawsTheVisiblePixelOfAClippedCell)
{
    Grect rectangle{{-0.25f, 0.3125f}, {0.0625f, 0.25f}};
    Gidim dimensions{1, 1};
    Gint color = 7;
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &color));

    EXPECT_EQ((TerminalBytes{"\x1bPp;W(I6)W(P11111111)P[0,468]V[]\x1b\\"}),
        (TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestGigiRaster, scansGeneralSolidFillsIntoSpans)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint triangle[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.25f, 0.75f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(triangle), triangle));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("V["));
    EXPECT_EQ(std::string::npos, output.find("F("));
}

TEST_F(TestGigiRaster, reportsUncertaintyAfterWritingAnAdjacentColor)
{
    Grect rectangle{{0, 0.5f}, {0.5f, 0}};
    Gidim dimensions{2, 1};
    Gint cells[]{7, 2};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, cells));
    const Gpoint sample{0.125f, 0.25f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &sample, &color);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
}

TEST_F(TestGigiRaster, preservesCellIndicesThroughColorRemapping)
{
    Glimit viewport{0, 48, 0, 48};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Grect rectangle{{0.5f, 0}, {0, 0.5f}};
    Gidim dimensions{2, 2};
    Gint cells[]{7, 2, 3, 0};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, cells));
    Gcobundl replacement{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 7, &replacement));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint sample{0.375f, 0.125f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(7, color);
}

class TestGigiColors : public TestGigi,
    public testing::WithParamInterface<std::pair<Gint, Gint>>
{
};

TEST_P(TestGigiColors, selectsTheFixedHardwareIntensity)
{
    const std::size_t startup = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(GetParam().first));
    Gpoint points[]{{0, 0}, {1, 0}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string command = "W(I" + std::to_string(GetParam().second) + ")";
    EXPECT_NE(std::string::npos, readOutput().bytes.find(command, startup));
}

INSTANTIATE_TEST_SUITE_P(Vk100, TestGigiColors, testing::ValuesIn(
    std::array<std::pair<Gint, Gint>, 8>{{
        {0, 0}, {1, 7}, {2, 2}, {3, 4}, {4, 1}, {5, 5}, {6, 3}, {7, 6}}}));

TEST_F(TestGigi, preservesTheRequestedColor)
{
    Gcobundl requested{0.48f, 0.52f, 0.9f};
    Gcobundl actual{};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 7, &requested));

    const Gint status = ginqcolorrepvalue(wsId, 7, GSET, &actual);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(requested.red, actual.red);
    EXPECT_FLOAT_EQ(requested.green, actual.green);
    EXPECT_FLOAT_EQ(requested.blue, actual.blue);
}

TEST_F(TestGigi, realizesRgbToTheNearestFixedColor)
{
    Gcobundl requested{0.48f, 0.52f, 0.9f};
    Gcobundl realized{};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 7, &requested));

    const Gint status = ginqcolorrepvalue(wsId, 7, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0, realized.red);
    EXPECT_FLOAT_EQ(1, realized.green);
    EXPECT_FLOAT_EQ(1, realized.blue);
}

TEST_F(TestGigi, clearsToTheRemappedBackground)
{
    const std::size_t startup = readOutput().bytes.size();
    Gcobundl red{1, 0, 0};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &red));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1bPp;S(I2)S(E)\x1b\\"}),
        (TerminalBytes{readOutput().bytes.substr(startup)}));
}

TEST_F(TestGigi, replaysRetainedPrimitivesAfterRemapping)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    Gpoint points[]{{0, 0}, {1, 0}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    const std::size_t before = readOutput().bytes.size();
    Gcobundl blue{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("W(I1)", before));
}

TEST_F(TestGigi, suppressesReplayForEquivalentColors)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    Gpoint points[]{{0, 0}, {1, 0}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    const std::size_t before = readOutput().bytes.size();
    Gcobundl equivalentRed{0.9f, 0.1f, 0.1f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &equivalentRed));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(before, readOutput().bytes.size());
}

class TestVT340 : public TestTerminalCapture
{
protected:
    TestVT340() : TestTerminalCapture(GWSTYPE_VT340) {}
};

TEST_F(TestVT340, reportsSixteenColorMapEntries)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_VT340, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(16, facilities.colors);
}

TEST_F(TestVT340, initializesTheFullRasterAndLastMapEntry)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find("S(A[0,0][799,479])"));
    EXPECT_NE(std::string::npos, output.bytes.find("S(M15("));
}

TEST_F(TestVT340, realizesTheLastEntryAtFourBitChannelPrecision)
{
    Gcobundl requested{0.4f, 0.0f, 0.0f};
    Gcobundl realized{};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 15, &requested));

    const Gint status = ginqcolorrepvalue(wsId, 15, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.4f, realized.red);
}

TEST_F(TestVT340, programsTheLastEntryWithDecHls)
{
    const std::size_t startup = readOutput().bytes.size();
    Gcobundl requested{0.4f, 0.0f, 0.0f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 15, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1bP1pS(M15(AH120L20S100))\x1b\\"}),
        (TerminalBytes{readOutput().bytes.substr(startup)}));
}

TEST_F(TestVT340, rejectsColorIndexSixteen)
{
    Gcobundl requested{1, 0, 0};

    const Gint status = gsetcolorrep(wsId, 16, &requested);

    EXPECT_EQ(GERROR_INVALID_COLOR_INDEX, status);
}

TEST_F(TestVT340, suppressesEquivalentMapWrites)
{
    const std::size_t startup = readOutput().bytes.size();
    Gcobundl requested{0.01f, 0.01f, 0.01f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(startup, readOutput().bytes.size());
}

TEST_F(TestVT340, selectsIndexFifteenForAVector)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(15));
    Gpoint points[]{{0, 0}, {1, 0}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("W(I15)"));
}

TEST_F(TestVT340, retainsCellIndexFifteenAcrossAMapChange)
{
    Glimit viewport{0, 16, 0, 16};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Grect rectangle{{0, 0.5f}, {0.5f, 0}};
    Gidim size{1, 1};
    Gint cell = 15;
    Gcobundl replacement{0, 0, 1};
    const Gpoint sample{0.25f, 0.125f};
    Gint color = -1;

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &size, &cell));
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, cell, &replacement));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(cell, color);
}

class TestVT330 : public TestTerminalCapture
{
protected:
    TestVT330() : TestTerminalCapture(GWSTYPE_VT330) {}
};

TEST_F(TestVT330, reportsThePhysicalRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_VT330, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(800, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_F(TestVT330, initializesOneAddressPerScanLine)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find("S(A[0,0][799,479])"));
}

TEST_F(TestVT330, realizesLightnessBelowTheFirstThresholdAsBlack)
{
    Gcobundl requested{0.249f, 0.249f, 0.249f};
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(0.0f, realized.red);
}

TEST_F(TestVT330, drawsTheTwentyScanLineTextCell)
{
    Glimit viewport{0, 100, 0, 100};
    Gpoint anchor{0.25f, 0.25f};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("P[25,435]T(S1,D0,I0)"));
}

class TestPreservingVT330 : public TestTerminalCapture
{
protected:
    TestPreservingVT330() : TestTerminalCapture(GWSTYPE_VT330, true) {}
};

TEST_F(TestPreservingVT330, writesAdjacentCellRowsOneAddressApart)
{
    const std::size_t startup = readOutput().bytes.size();
    Glimit viewport{0, 16, 0, 16};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Grect rectangle{{0, 0.125f}, {0.125f, 0}};
    Gidim size{1, 1};
    Gint cell = 3;

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &size, &cell));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(startup);
    EXPECT_NE(std::string::npos, output.find("P[0,477]V[1,477]"))
        << testing::PrintToString(output);
    EXPECT_NE(std::string::npos, output.find("P[0,478]V[1,478]"))
        << testing::PrintToString(output);
}

class TestVT241 : public TestTerminalCapture
{
protected:
    TestVT241() : TestTerminalCapture(GWSTYPE_VT241) {}
};

TEST_F(TestVT241, opensTheFullLogicalAddressSpace)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find("S(A[0,0][799,479])"));
}

TEST_F(TestVT241, hasFourAddressableMapEntries)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_VT241, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(4, facilities.colors);
}

TEST_F(TestVT241, encodesBlueUsingTheDecHueOrigin)
{
    const std::size_t startup = readOutput().bytes.size();
    Gcobundl requested{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1bP1pS(M2(AH0L50S100))\x1b\\"}),
        (TerminalBytes{readOutput().bytes.substr(startup)}));
}

TEST_F(TestVT241, realizesAnRgbChannelAtDacPrecision)
{
    Gcobundl requested{0.29f, 0.65f, 1.0f};
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &requested));
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 3, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(1.0f / 3, realized.red);
    EXPECT_FLOAT_EQ(2.0f / 3, realized.green);
    EXPECT_FLOAT_EQ(1.0f, realized.blue);
}

TEST_F(TestVT241, selectsTheRequestedWriteIndex)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));
    Gpoint line[]{{0, 0}, {1, 0}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("W(I3)"));
}

class TestVT240 : public TestTerminalCapture
{
protected:
    TestVT240() : TestTerminalCapture(GWSTYPE_VT240) {}
};

TEST_F(TestVT240, initializesTheFullLogicalAddressSpace)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find("S(A[0,0][799,479])"));
}

TEST_F(TestVT240, realizesRedWithTheVt240MonochromeMap)
{
    Gcobundl requested{1, 0, 0};
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(1.0f / 3, realized.red);
}

class TestVT125 : public TestTerminalCapture
{
protected:
    TestVT125() : TestTerminalCapture(GWSTYPE_VT125) {}
};

TEST_F(TestVT125, opensWithSynchronizedRegisFraming)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find("\x1bP1pS(E)\x1b\\"));
}

TEST_F(TestVT125, realizesAProgrammedMonochromeIntensity)
{
    Gcobundl requested{0.60f, 0.60f, 0.60f};
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(2.0f / 3, realized.red);
}

class TestVT125Preserve : public TestTerminalCapture
{
protected:
    TestVT125Preserve() : TestTerminalCapture(GWSTYPE_VT125, true) {}
};

TEST_F(TestVT125Preserve, opensWithoutClearingOrRewritingThePalette)
{
    const TerminalBytes output = readOutput();

    EXPECT_EQ((TerminalBytes{"\x1bP1pS(A[0,0][767,479])W(R)\x1b\\"}), output);
}

TEST_F(TestVT125Preserve, addressesTheFirstLineInThePreservedSurface)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{0, 96, 0, 96};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("P[24,430]V[72,334]"));
}

TEST_F(TestVT125Preserve, treatsAnInheritedPixelAsUnknown)
{
    Gint index = -1;
    const Gpoint point{0.5f, 0.5f};

    const Gint status = ginqpixel(wsId, &point, &index);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
}

TEST_F(TestVT125Preserve, honorsAnExplicitClearAfterPreservingThePicture)
{
    const Gint status = gclearws(wsId, GALWAYS);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, readOutput().bytes.find("S(E)"));
}

TEST_F(TestGKSOpen, rejectsPreservingOpenForAnUnsupportedType)
{
    const Gint status = openPreserving(17, GWSTYPE_WISS, nullptr);

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);
}

class TestTekStoragePreserve : public TestTerminalCapture, public testing::WithParamInterface<Gwstype>
{
protected:
    TestTekStoragePreserve() : TestTerminalCapture(GetParam(), true) {}
};

INSTANTIATE_TEST_SUITE_P(StorageTube, TestTekStoragePreserve,
    testing::Values(GWSTYPE_TEK4010, GWSTYPE_TEK4014, GWSTYPE_TEK4014_ENHANCED));

TEST_P(TestTekStoragePreserve, opensWithoutSendingPage)
{
    const TerminalBytes startup = readOutput();

    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED ? "\x1f\x1b`" : "\x1f"};
    EXPECT_EQ(expected, startup);
}

TEST_P(TestTekStoragePreserve, startsTheFirstVectorWithTheFullAddress)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{0, 96, 0, 96};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gpoint points[]{{0.125f, 0.25f}, {0.5f, 0.75f}};
    const std::string address = GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? "\x1d\x20\x60\x66\x20\x43" : "\x1d\x20\x78\x20\x4c";

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(address));
}

TEST_P(TestTekStoragePreserve, sendsPageForAnExplicitClear)
{
    const Gint status = gclearws(wsId, GCONDITIONALLY);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1b\x0c"));
}

class TestRegisDrawing : public TestTerminalCapture, public testing::WithParamInterface<Gwstype>
{
protected:
    TestRegisDrawing() : TestTerminalCapture(GetParam()) {}
};

INSTANTIATE_TEST_SUITE_P(Regis, TestRegisDrawing, testing::Values(GWSTYPE_VT125, GWSTYPE_VT240, GWSTYPE_VT241,
        GWSTYPE_VT330, GWSTYPE_VT340));

TEST_P(TestRegisDrawing, selectsTheDashedWritePattern)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    Gpoint line[]{{0, 0}, {1, 0}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("W(P11110000)"));
}

TEST_P(TestRegisDrawing, quotesNativeGraphicsText)
{
    Glimit viewport{0, 100, 0, 100};
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetcharheight((GetParam() == GWSTYPE_VT330 || GetParam() == GWSTYPE_VT340) ? 0.2f : 0.1f));
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A\"B"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("T(S1,D0,I0)\"A\"\"B\""));
}

TEST_P(TestRegisDrawing, readsTheIndexWrittenByACellArray)
{
    Glimit viewport{0, 16, 0, 16};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Grect rectangle{{0, 0.5f}, {0.5f, 0}};
    Gidim size{1, 1};
    Gint cell = 3;
    const Gpoint sample{0.25f, 0.125f};
    Gint color = -1;

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &size, &cell));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(cell, color);
}

TEST_P(TestRegisDrawing, readsCellsWithReversedAxes)
{
    Glimit viewport{0, 16, 0, 16};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Grect rectangle{{0.5f, 0}, {0, 0.5f}};
    Gidim size{2, 2};
    Gint cells[]{1, 2, 3, 0};
    const Gpoint sample{0.375f, 0.125f};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &size, cells));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Gint color = -1;
    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1, color);
}

class TestRegisPolygon : public TestTerminalCapture, public testing::WithParamInterface<Gwstype>
{
protected:
    TestRegisPolygon() : TestTerminalCapture(GetParam()) {}
};

INSTANTIATE_TEST_SUITE_P(Regis, TestRegisPolygon, testing::Values(GWSTYPE_VT240, GWSTYPE_VT241, GWSTYPE_VT330, GWSTYPE_VT340));

class TestRegisReferenceShading : public TestRegisPolygon
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestRegisPolygon::SetUp());
        Glimit viewport{0, 64, 0, 64};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    }
};

TEST_P(TestRegisReferenceShading, shadesAnInclusiveRectangleFromItsUpperEdge)
{
    Gpoint points[]{{0.125f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.5f}, {0.125f, 0.5f}};

    const Gint status = gfillarea(4, points);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::string output = readOutput().bytes;
    EXPECT_NE(std::string::npos, output.find("V(W(S1,S[,"));
    EXPECT_NE(std::string::npos, output.find("))[48,"));
}

TEST_P(TestRegisReferenceShading, shadesSteppedColumnsToOneReferenceLine)
{
    Gpoint points[]{{0.125f, 0.125f}, {0.875f, 0.125f}, {0.875f, 0.625f},
        {0.625f, 0.625f}, {0.625f, 0.875f}, {0.375f, 0.875f},
        {0.375f, 0.625f}, {0.125f, 0.625f}};

    const Gint status = gfillarea(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::string output = readOutput().bytes;
    EXPECT_NE(std::string::npos, output.find("V(W(S1,S[,"));
}

TEST_P(TestRegisReferenceShading, retainsTheFallbackForSeparatedColumnCoverage)
{
    Gpoint points[]{{0.125f, 0.125f}, {0.875f, 0.125f}, {0.875f, 0.375f},
        {0.375f, 0.375f}, {0.375f, 0.625f}, {0.875f, 0.625f},
        {0.875f, 0.875f}, {0.125f, 0.875f}};

    const Gint status = gfillarea(numOf(points), points);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    EXPECT_EQ(std::string::npos, readOutput().bytes.find("W(S1,S[,"));
}

INSTANTIATE_TEST_SUITE_P(Shaded, TestRegisReferenceShading, testing::Values(
    GWSTYPE_VT125, GWSTYPE_VT240, GWSTYPE_VT241, GWSTYPE_VT330, GWSTYPE_VT340, GWSTYPE_GIGI));

TEST_P(TestRegisPolygon, encodesASolidPolygonWithTheNativeFillCommand)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint points[]{{0.1f, 0.1f}, {0.4f, 0.1f}, {0.4f, 0.4f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("F(V(B)"));
}

TEST_F(TestVT241, retainsCellIndicesWhenTheColorMapChanges)
{
    Glimit viewport{0, 16, 0, 16};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Grect rectangle{{0, 0.5f}, {0.5f, 0}};
    Gidim size{1, 1};
    Gint cell = 3;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &size, &cell));
    Gcobundl color{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, cell, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint sample{0.25f, 0.125f};
    Gint index = -1;

    const Gint status = ginqpixel(wsId, &sample, &index);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(cell, index);
}

class TestTek4237 : public TestTerminalCapture
{
protected:
    TestTek4237() : TestTerminalCapture(GWSTYPE_TEK4237) {}
};

TEST_F(TestTek4237, opensTheTwelvePlaneRaster)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find(
        "\x1bRD1<\x1bRC1\x1bTM110\x1bRW\x20\x60\x60\x20\x40\x27\x6f\x7f\x29\x5f"));
}

TEST_F(TestTek4237, reportsTheTwelvePlanePalette)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4237, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(4096, facilities.colors);
    EXPECT_EQ(257, facilities.predefined);
}

TEST_F(TestTek4237, programsIndex4095WithoutAliasing)
{
    const std::size_t startup = readOutput().bytes.size();
    Gcobundl color{0.25f, 0.50f, 0.75f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 4095, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1bTG14C\x7f?A9C2D;"}),
        (TerminalBytes{readOutput().bytes.substr(startup)}));
}

TEST_F(TestTek4237, initializesTheLastDocumentedColor)
{
    Gcobundl color{};

    const Gint status = ginqcolorrep(wsId, 256, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.38f, color.red);
}

class TestTek4237EightPlane : public TestTerminalCapture
{
protected:
    TestTek4237EightPlane() : TestTerminalCapture(GWSTYPE_TEK4237_8PLANE) {}
};

TEST_F(TestTek4237EightPlane, selectsTheEightPlaneRaster)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find(
        "\x1bRD18\x1bRC1\x1bTM110\x1bRW\x20\x60\x60\x20\x40\x27\x6f\x7f\x29\x5f"));
}

TEST_F(TestTek4237EightPlane, rejectsIndex256)
{
    Gcobundl color{0.25f, 0.50f, 0.75f};

    const Gint status = gsetcolorrep(wsId, 256, &color);

    EXPECT_EQ(GERROR_INVALID_COLOR_INDEX, status);
}

class TestTek4236 : public TestTerminalCapture
{
protected:
    TestTek4236() : TestTerminalCapture(GWSTYPE_TEK4236) {}
};

TEST_F(TestTek4236, opensTheEightPlaneRaster)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find(
        "\x1bRD18\x1bRC1\x1bTM110\x1bRW\x20\x60\x60\x20\x40\x27\x6f\x7f\x29\x5f"));
}

TEST_F(TestTek4236, acceptsTheLastPaletteIndex)
{
    Gcobundl color{0.25f, 0.5f, 0.75f};

    const Gint status = gsetcolorrep(wsId, 255, &color);

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_F(TestTek4236, rejectsAnIndexBeyondThePalette)
{
    Gcobundl color{0.25f, 0.5f, 0.75f};

    const Gint status = gsetcolorrep(wsId, 256, &color);

    EXPECT_EQ(GERROR_INVALID_COLOR_INDEX, status);
}

class TestTek4225 : public TestTerminalCapture
{
protected:
    TestTek4225() : TestTerminalCapture(GWSTYPE_TEK4225) {}
};

TEST_F(TestTek4225, opensAnEightBitSurfaceWithTheFullRasterWindow)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find(
        "\x1bRD18\x1bRC1\x1bTM110\x1bRW\x20\x60\x60\x20\x40\x27\x6f\x7f\x29\x5f"));
}

TEST_F(TestTek4225, usesTheWdt254DefaultPalette)
{
    Gcobundl color{};

    const Gint status = ginqpredcolorrep(GWSTYPE_TEK4225, 52, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.25f, color.blue);
}

TEST_F(TestTek4225, programsTheLastPaletteIndex)
{
    const std::size_t startup = readOutput().bytes.size();
    Gcobundl color{0.25f, 0.5f, 0.75f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 255, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1bTG14O?A9C2D;"}),
        (TerminalBytes{readOutput().bytes.substr(startup)}));
}

TEST_F(TestTek4225, realizesTheWdt254MaximumLineWidth)
{
    const Glnbundl request{GLN_SOLID, 101.0f, 1};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(wsId, 1, &request));
    Glnbundl actual{};

    const Gint status = ginqlinerep(wsId, 1, GREALIZED, &actual);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(100.0f, actual.width);
}

class TestTek4224 : public TestTerminalCapture
{
protected:
    TestTek4224() : TestTerminalCapture(GWSTYPE_TEK4224) {}
};

TEST_F(TestTek4224, opensAnEightBitSurfaceWithTheFullRasterWindow)
{
    const TerminalBytes output = readOutput();

    EXPECT_NE(std::string::npos, output.bytes.find(
        "\x1bRD18\x1bRC1\x1bTM110\x1bRW\x20\x60\x60\x20\x40%\x6f\x7f'\x5f"));
}

TEST_F(TestTek4224, reportsTheEightBitPalette)
{
    Gint count = 0;
    Gcofac facilities{};

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4224, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(256, facilities.colors);
}

TEST_F(TestTek4224, programsTheLastPaletteIndex)
{
    const std::size_t startup = readOutput().bytes.size();
    Gcobundl color{0.25f, 0.5f, 0.75f};

    const Gint status = gsetcolorrep(wsId, 255, &color);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1bTG14O?A9C2D;"}),
        (TerminalBytes{readOutput().bytes.substr(startup)}));
}

class TestTek422xGraphics : public TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTek422xGraphics() : TestTerminalCapture(GetParam()) {}
};

INSTANTIATE_TEST_SUITE_P(Tek422x, TestTek422xGraphics,
    testing::Values(GWSTYPE_TEK4224, GWSTYPE_TEK4225, GWSTYPE_TEK4235_8PLANE,
        GWSTYPE_TEK4236, GWSTYPE_TEK4237, GWSTYPE_TEK4237_8PLANE));

TEST_P(TestTek422xGraphics, emitsTheNativeLineWidth)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(3.0f));
    Gpoint points[]{{0, 0}, {1, 0}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1bMW3"));
}

TEST_P(TestTek422xGraphics, selectsAnEightBitMarkerColor)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    const Gint color = GetParam() == GWSTYPE_TEK4237 ? 4095 : 255;
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(color));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint point{0.25f, 0.25f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const char *command = color == 4095 ? "\x1bMLC\x7f?\x1bMM0\x1bLH" : "\x1bMLO?\x1bMM0\x1bLH";
    EXPECT_NE(std::string::npos, readOutput().bytes.find(command));
}

TEST_P(TestTek422xGraphics, selectsAnIndependentEightBitGraphicTextColor)
{
    Glimit viewport{0, 100, 0, 100};
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.09f));
    const Gint color = GetParam() == GWSTYPE_TEK4237 ? 4095 : 255;
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(color));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const char *command = color == 4095 ? "\x1bMTC\x7f?" : "\x1bMTO?";
    EXPECT_NE(std::string::npos, readOutput().bytes.find(command));
}

TEST_P(TestTek422xGraphics, selectsAnEightBitSolidPanelColor)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const Gint color = GetParam() == GWSTYPE_TEK4237 ? 4095 : 255;
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(color));
    Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const char *command = color == 4095
        ? "\x1bMLC\x7f?\x1bMPC\x7f/\x1bLP" : "\x1bMLO?\x1bMPO/\x1bLP";
    EXPECT_NE(std::string::npos, readOutput().bytes.find(command));
}

TEST_P(TestTek420xOutput, updatesTheRgbPaletteAtIndexFifteen)
{
    const std::size_t startup = readOutput().bytes.size();
    Gcobundl color{0.25f, 0.5f, 0.75f};

    const Gint status = gsetcolorrep(wsId, 15, &color);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1bTG14?A9C2D;"}),
        (TerminalBytes{readOutput().bytes.substr(startup)}));
}

TEST_P(TestTek420xOutput, clipsADashedVectorToTheRasterCorner)
{
    Glimit bounds{0, 639, 0, 479};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &bounds));
    Glimit window{0, 1, 0, 479.0f / 639.0f};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(15));
    Gpoint points[]{{0, 0}, {2, 2 * window.ymax}};

    const Gint status = gpolyline(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1bMV3\x1bML?\x1bLF\x20\x60\x60\x20\x40\x1bLG#ow$_"));
}

TEST_P(TestTek420xOutput, selectsNativeMarkerAndColor)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(15));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint point{0.25f, 0.25f};

    const Gint status = gpolymarker(1, &point);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1bML?\x1bMM0\x1bLH"));
}

TEST_P(TestTek420xOutput, emitsNativeGraphicText)
{
    Glimit viewport{0, 100, 0, 100};
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.09f));

    const Gint status = gtext(&anchor, "A");
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1bLT1A"));
}

TEST_P(TestTek420xOutput, selectsANativePanelPattern)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(16));
    Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}};

    const Gint status = gfillarea(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1bMPA0\x1bLP"));
}

class TestLevelMaOutputFacilities : public TestGKSOpen,
    public testing::WithParamInterface<Gwstype>
{
};

TEST_P(TestLevelMaOutputFacilities, reportsAStringPrecisionFont)
{
    Gtxfp fonts[64]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    const Gint status = ginqtextfacil(GetParam(), numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_LE(count, numOf(fonts));
    EXPECT_TRUE(std::any_of(fonts, fonts + count,
        [](const Gtxfp &font) { return font.prec == GP_STRING; }));
}

TEST_P(TestLevelMaOutputFacilities, reportsAllFiveStandardMarkers)
{
    Gint types[5]{};
    Gmkfac facilities{};
    facilities.types = {numOf(types), types};
    Gint count = 0;

    const Gint status = ginqmarkerfacil(GetParam(), numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_GE(count, 5);
    EXPECT_EQ((std::vector<Gint>{GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

TEST_P(TestLevelMaOutputFacilities, reportsAllFourStandardLineTypes)
{
    Gint types[4]{};
    Glnfac facilities{};
    facilities.types = {numOf(types), types};
    Gint count = 0;

    const Gint status = ginqlinefacil(GetParam(), numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_GE(count, 4);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

TEST_P(TestLevelMaOutputFacilities, reportsHollowFill)
{
    Gflinter interiors[4]{};
    Gint hatches[1]{};
    Gflfac facilities{0, interiors, hatches, 0};
    Gint count = 0;

    const Gint status = ginqfillfacil(GetParam(), 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_GT(facilities.n_interiors, 0);
    EXPECT_EQ(GHOLLOW, interiors[0]);
}

constexpr Gwstype levelMaWorkstations[]{
    GWSTYPE_TEK4010, GWSTYPE_TEK4014, GWSTYPE_TEK4014_ENHANCED,
    GWSTYPE_TEK4105, GWSTYPE_TEK4205, GWSTYPE_HP2648A,
#ifdef GKS_HAVE_WIN32
    GWSTYPE_WIN32,
#endif
#ifdef GKS_HAVE_X11
    GWSTYPE_X11,
#endif
};

INSTANTIATE_TEST_SUITE_P(Workstations, TestLevelMaOutputFacilities,
    testing::ValuesIn(levelMaWorkstations));

class TestTek4014 : public terminal_test::TestTekStorageCapture
{
public:
    TestTek4014() : TestTekStorageCapture(GWSTYPE_TEK4014) {}
};

class TestTek4105 : public terminal_test::TestTekColorCapture
{
public:
    TestTek4105() : TestTekColorCapture(GWSTYPE_TEK4105) {}
};

TEST_F(TestTek4105, reportsTheEncodedGrayLevelAsRealized)
{
    Gcobundl requested{0.501f, 0.501f, 0.501f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    Gcobundl realized{};

    const Gint result = ginqcolorrepvalue(wsId, 2, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_FLOAT_EQ(0.5f, realized.red);
    EXPECT_FLOAT_EQ(0.5f, realized.green);
    EXPECT_FLOAT_EQ(0.5f, realized.blue);
}

const TerminalBytes tek4105Setup{
    "\x1b%!0\x1bLV0\x1bRW\x20\x60\x60\x20\x40\x22\x6f\x79\x23\x57"
    "\x1bMV0\x1bRA100\x1bTG1B0"
    "0000" "10F40" "2G8C2F4" "3O0C2F4" "40C2F4" "5R<C2F4" "6C<C2F4" "7K4C2F4"
};

class TestTek4205 : public TestTerminalCapture
{
public:
    TestTek4205() : TestTerminalCapture(GWSTYPE_TEK4205) {}
};

TEST_F(TestTek4205, reportsTheEncodedRgbPercentagesAsRealized)
{
    Gcobundl requested{0.123f, 0.456f, 0.789f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    Gcobundl realized{};

    const Gint result = ginqcolorrepvalue(wsId, 2, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_FLOAT_EQ(0.12f, realized.red);
    EXPECT_FLOAT_EQ(0.46f, realized.green);
    EXPECT_FLOAT_EQ(0.79f, realized.blue);
}

TEST_F(TestTek4205, preservesTheRequestedColor)
{
    Gcobundl requested{0.123f, 0.456f, 0.789f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    Gcobundl value{};

    const Gint result = ginqcolorrepvalue(wsId, 2, GSET, &value);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_FLOAT_EQ(requested.red, value.red);
    EXPECT_FLOAT_EQ(requested.green, value.green);
    EXPECT_FLOAT_EQ(requested.blue, value.blue);
}

const TerminalBytes tek4205Setup{
    "\x1b%!0\x1bLV0\x1bRD14\x1bRC1\x1bTM110"
    "\x1bRW\x20\x60\x60\x20\x40\x22\x6f\x79\x23\x57"
    "\x1bMV0\x1bRA100\x1bTG1D0"
    "0000" "1F4F4F4" "2F400" "30F40" "400F4" "50F4F4" "6F40F4" "7F4F40"
    "8F4C20" "9C2F40" ":0F4C2" ";0C2F4" "<C20F4" "=F40C2" ">B1B1B1" "?D2D2D2"
};

struct ColorTerminalCase
{
    Gwstype type;
    TerminalBytes setup;
};

void PrintTo(const ColorTerminalCase &value, std::ostream *output)
{
    *output << (value.type == GWSTYPE_TEK4105 ? "Tektronix 4105" : "Tektronix 4205");
}

class TestTekColorMarker : public TestTerminalCapture,
    public testing::WithParamInterface<ColorTerminalCase>
{
public:
    TestTekColorMarker() : TestTerminalCapture(GetParam().type) {}

protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    }

    void expectVectorMarker() const
    {
        const TerminalBytes output = readOutput();
        EXPECT_EQ(0u, output.bytes.find(GetParam().setup.bytes + "\x1bML1\x1bLF"));
        EXPECT_EQ(std::string::npos, output.bytes.find("\x1bLH"));
    }
};

TEST_P(TestTekColorMarker, drawsNativePlusInTheRequestedColor)
{
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(2));

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{GetParam().setup.bytes +
        "\x1bML2\x1bMM2\x1bLH\x20\x6a\x6c\x20\x4c"}), readOutput());
}

TEST_P(TestTekColorMarker, fallsBackForAScaledMarker)
{
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    expectVectorMarker();
}

TEST_P(TestTekColorMarker, fallsBackForAPartlyClippedMarker)
{
    Gpoint center{0.01f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    expectVectorMarker();
}

TEST_P(TestTekColorMarker, replaysTheNativeMarkerAtTheRemappedPosition)
{
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Glimit newViewport{0.0f, 120.0f, 0.0f, 120.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &newViewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{GetParam().setup.bytes +
        "\x1bML1\x1bMM2\x1bLH\x20\x6a\x6c\x20\x4c"
        "\x1b\x0c\x1bML1\x1bMM2\x1bLH\x20\x60\x6f\x20\x4f"}), readOutput());
}

INSTANTIATE_TEST_SUITE_P(ColorTerminals, TestTekColorMarker, testing::Values(
    ColorTerminalCase{GWSTYPE_TEK4105, tek4105Setup},
    ColorTerminalCase{GWSTYPE_TEK4205, tek4205Setup}));

class TestTek4014Enhanced : public terminal_test::TestTekStorageCapture
{
public:
    TestTek4014Enhanced() : TestTekStorageCapture(GWSTYPE_TEK4014_ENHANCED) {}
};

TEST_F(TestTek4014Enhanced, restoresSolidForPointPlot)
{
    Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
    Gpoint center{0.5f, 0.5f};
    Gpoint points[]{{0, 0}, {1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1b`\x1c\x20\x6a\x6c\x20\x4c\x1f"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestTek4014, reportsStockRasterSize)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4014, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1024, size.raster.x);
    EXPECT_EQ(780, size.raster.y);
}

class TestTek4014IncrementalPlot : public TestTek4014Enhanced
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4014Enhanced::SetUp());
        Glimit viewport{0, 128, 0, 128};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

TEST_F(TestTek4014IncrementalPlot, packsShortExactStepsAfterTheFirstVector)
{
    Gpoint points[]{{32.0f / 128, 0.25f}, {36.0f / 128, 0.25f},
        {37.0f / 128, 0.25f}, {38.0f / 128, 0.25f}, {38.0f / 128, 33.0f / 128}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    EXPECT_EQ((TerminalBytes{"\x1d\x20\x60\x68\x20\x48\x20\x60\x68\x20\x49"
        "\x1ePAAD\x1f"}), (TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4014IncrementalPlot, stopsIncrementingAtTheClippedEndpoint)
{
    Gpoint points[]{{124.0f / 128, 0.25f}, {126.0f / 128, 0.25f},
        {127.0f / 128, 0.25f}, {1.125f, 0.25f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1ePAA\x1f", before));
}

TEST_F(TestTek4014IncrementalPlot, preservesTheNativeDashedVectorMode)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    Gpoint points[]{{32.0f / 128, 0.25f}, {36.0f / 128, 0.25f},
        {37.0f / 128, 0.25f}, {38.0f / 128, 0.25f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1b" "c"));
    EXPECT_EQ(std::string::npos, added.find('\x1e'));
}

TEST_F(TestTek4014IncrementalPlot, usesShortenedAddressesWhenIncrementalPlotCostsMore)
{
    Gpoint points[]{{24.0f / 128, 0.25f}, {28.0f / 128, 0.25f}, {32.0f / 128, 0.25f}};
    const std::size_t before = TestTerminalCapture::readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    EXPECT_EQ((TerminalBytes{"\x1d \x60h FG" "H"}),
        (TerminalBytes{TestTerminalCapture::readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4014Enhanced, reportsEnhancedRasterSize)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4014_ENHANCED, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(4096, size.raster.x);
    EXPECT_EQ(3120, size.raster.y);
}

TEST_F(TestTek4014Enhanced, clipsVectorsAtVisibleTopAndHorizontalEdges)
{
    constexpr Gfloat top = 3119.0f / 4095.0f;
    Glimit window{0, 1, 0, top};
    Gpoint points[]{{-1, top}, {2, top}};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f\x1b`\x1d\x38\x6c\x6b\x20\x40"
        "\x38\x6f\x6b\x3f\x5f"}), readOutput());
}

TEST_F(TestTek4014Enhanced, replaysPointPlotWithLowCoordinateBits)
{
    Glimit viewport{0, 100, 0, 100};
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    viewport = {0, 102, 0, 102};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b\x0c\x1b`\x1c\x20\x6f\x6c\x20\x4c\x1f"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

class TestTek4014LineMode : public TestTek4014Enhanced,
    public testing::WithParamInterface<std::tuple<Gint, char>>
{
};

TEST_P(TestTek4014LineMode, restoresSolidAfterNativeLineStyle)
{
    Glimit viewport{0, 16, 0, 16};
    Gpoint points[]{{0, 0}, {0.3125f, 0.4375f}};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    ASSERT_EQ(GERROR_NONE, gsetlinetype(std::get<0>(GetParam())));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    constexpr char vector[] = "\x1d\x20\x60\x60\x20\x40\x20\x6d\x61\x20\x41";
    EXPECT_EQ((TerminalBytes{std::string{"\x1f\x1b`\x1b"} + std::get<1>(GetParam())
        + vector + "\x1b`" + vector}), readOutput());
}

INSTANTIATE_TEST_SUITE_P(Native, TestTek4014LineMode, testing::Values(
    std::tuple<Gint, char>{GLN_DOTTED, 'a'}, std::tuple<Gint, char>{GLN_DASHDOT, 'b'},
    std::tuple<Gint, char>{GLN_DASHED, 'c'}, std::tuple<Gint, char>{GLN_LONG_DASHED, 'd'}));

TEST_F(TestTek4014Enhanced, reportsNativeLineTypes)
{
    Gint types[5]{};
    Gint count = 0;
    Glnfac facilities{};
    facilities.types = {numOf(types), types};

    const Gint status = ginqlinefacil(GWSTYPE_TEK4014_ENHANCED, numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(5, count);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

TEST_F(TestTek4014, reportsSoftwareLineTypes)
{
    Gint types[4]{};
    Gint count = 0;
    Glnfac facilities{};
    facilities.types = {numOf(types), types};

    const Gint status = ginqlinefacil(GWSTYPE_TEK4014, numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(4, count);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

TEST_F(TestTek4014, drawsSoftwareDashesWithTenBitAddresses)
{
    Glimit viewport{0, 16, 0, 16};
    Gpoint points[]{{0, 0}, {1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x20\x60\x20\x40\x20\x60\x20\x48"
        "\x1d\x20\x60\x20\x4d\x20\x60\x20\x50"}), readOutput());
}

TEST_F(TestTek4014, plotsADotAtTheSameCoordinatesAsTheDarkMove)
{
    Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x21\x72\x21\x52"
        "\x21\x72\x21\x52"}), readOutput());
}

TEST_F(TestTek4205, configuresFourBitGraphicsAndRgbPalette)
{
    const TerminalBytes output = readOutput();

    EXPECT_EQ(tek4205Setup, output);
}

TEST_F(TestTek4205, drawsUsingColorIndexFifteen)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(15));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{tek4205Setup.bytes +
        "\x1bML?\x1bLF\x20\x60\x60\x20\x40\x1bLG\x22\x6f\x79\x22\x59"}),
        readOutput());
}

TEST_F(TestTek4205, encodesRgbPaletteUpdates)
{
    Gcobundl color{0.25f, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 15, &color));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{tek4205Setup.bytes + "\x1bTG14?A9C2D;"}), readOutput());
}

TEST_F(TestTek4205, clearsTheCurrentView)
{
    const Gint status = gclearws(wsId, GALWAYS);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{tek4205Setup.bytes + "\x1b\x0c"}), readOutput());
}

TEST_F(TestTek4205, returnsToAnsiDialogOnClose)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{tek4205Setup.bytes + "\x1f\x1bTM311\x1bLV1\x1b%!1"}),
        readOutput());
}

TEST_F(TestTek4205, reportsSixteenGraphicsColors)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4205, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(16, count);
    EXPECT_EQ(16, facilities.predefined);
    EXPECT_EQ(GCOLOR, facilities.coavail);
}

TEST_F(TestTek4205, reportsVisibleRasterSize)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4205, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(480, size.raster.x);
    EXPECT_EQ(360, size.raster.y);
}

TEST_F(TestTek4105, configuresGraphicsWindowAndPalette)
{
    const TerminalBytes output = readOutput();

    EXPECT_EQ(tek4105Setup, output);
}

TEST_F(TestTek4105, drawsWithExplicitColorIndexAndFullAddresses)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(7));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{tek4105Setup.bytes +
        "\x1bML7\x1bLF\x20\x60\x60\x20\x40\x1bLG\x22\x6f\x79\x22\x59"}),
        readOutput());
}

class TekColorLineCapture : public terminal_test::TestTekColorCapture
{
protected:
    explicit TekColorLineCapture(Gwstype type)
        : TestTekColorCapture(type), setup(type == GWSTYPE_TEK4205 ? tek4205Setup : tek4105Setup),
          colorIndex(type == GWSTYPE_TEK4205 ? 15 : 1) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 16, 0, 16};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetlinecolorind(colorIndex));
    }

    const char *lineColorCommand() const
    {
        return colorIndex == 15 ? "\x1bML?" : "\x1bML1";
    }

    Gpoint points[2]{{0, 0}, {1, 0}};
    const TerminalBytes &setup;
    const Gint colorIndex;
};

constexpr char tekColorLineMove[] = "\x1bLF\x20\x60\x60\x20\x40";
constexpr char tekColorLineDraw[] = "\x1bLG\x20\x60\x60\x20\x44";

struct TekColorLineStyle
{
    const char *name;
    Gint type;
    const char *select;
};

void PrintTo(const TekColorLineStyle &style, std::ostream *output)
{
    *output << style.name;
}

using TekColorLineStyleCase = std::tuple<Gwstype, TekColorLineStyle>;

const char *tekColorTestName(Gwstype type)
{
    return type == GWSTYPE_TEK4205 ? "Tek4205" : "Tek4105";
}

class TestTekColorLineStyle : public TekColorLineCapture,
    public testing::WithParamInterface<TekColorLineStyleCase>
{
public:
    TestTekColorLineStyle() : TekColorLineCapture(std::get<0>(GetParam())) {}
};

TEST_P(TestTekColorLineStyle, usesNativeStyle)
{
    const TekColorLineStyle &style = std::get<1>(GetParam());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(style.type));

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{setup.bytes + style.select + lineColorCommand() + tekColorLineMove
        + tekColorLineDraw}), readOutput());
}

INSTANTIATE_TEST_SUITE_P(Standard, TestTekColorLineStyle, testing::Combine(
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4205),
    testing::Values(TekColorLineStyle{"Solid", GLN_SOLID, ""},
        TekColorLineStyle{"Dashed", GLN_DASHED, "\x1bMV3"},
        TekColorLineStyle{"Dotted", GLN_DOTTED, "\x1bMV1"},
        TekColorLineStyle{"DashDot", GLN_DASHDOT, "\x1bMV2"})),
    [](const testing::TestParamInfo<TekColorLineStyleCase> &info)
    {
        return std::string{tekColorTestName(std::get<0>(info.param))}
            + std::get<1>(info.param).name;
    });

class TestTekColorLine : public TekColorLineCapture, public testing::WithParamInterface<Gwstype>
{
public:
    TestTekColorLine() : TekColorLineCapture(GetParam()) {}
};

TEST_P(TestTekColorLine, sharesLineColorWithNativeMarkers)
{
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(colorIndex));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    Gpoint center{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(0u, readOutput().bytes.substr(offset).find("\x1bMM"));
}

TEST_P(TestTekColorLine, skipsTheSamePaletteEntry)
{
    Gcobundl color{0.2f, 0.4f, 0.6f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, colorIndex, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const TerminalBytes configured = readOutput();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, colorIndex, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(configured, readOutput());
}

TEST_P(TestTekColorLine, reusesTheSelectedMarker)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NE(std::string::npos, readOutput().bytes.find("\x1bMM"));
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::string::npos, readOutput().bytes.find("\x1bMM", offset));
}

TEST_P(TestTekColorLine, reusesCompatibleDashedStyle)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{std::string{tekColorLineMove} + tekColorLineDraw}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_P(TestTekColorLine, reusesLineColorAcrossBatches)
{
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{std::string{tekColorLineMove} + tekColorLineDraw}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_P(TestTekColorLine, replaysRetainedDashStyleAfterRemapping)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(0));
    Glimit viewport{0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{std::string{"\x1b\x0c\x1bMV3"} + lineColorCommand() + tekColorLineMove
        + "\x1bLG\x20\x60\x60\x20\x42"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_P(TestTekColorLine, usesSolidForUnsupportedLineType)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(127));

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{setup.bytes + lineColorCommand() + tekColorLineMove + tekColorLineDraw}),
        readOutput());
}

TEST_P(TestTekColorLine, preservesTheStandardLineTypePrefix)
{
    Gint types[4]{};
    Gint count = 0;
    Glnfac facilities{};
    facilities.types = {numOf(types), types};

    const Gint status = ginqlinefacil(GetParam(), numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_GE(count, 4);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTekColorLine,
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4205),
    [](const testing::TestParamInfo<Gwstype> &info) { return tekColorTestName(info.param); });

class TestTekRasterLinePreset : public TekColorLineCapture, public testing::WithParamInterface<Gwstype>
{
public:
    TestTekRasterLinePreset() : TekColorLineCapture(GetParam()) {}
};

TEST_P(TestTekRasterLinePreset, advertisesEightDistinctPatterns)
{
    Gint types[8]{};
    Gint count = 0;
    Glnfac facilities{};
    facilities.types = {numOf(types), types};

    const Gint status = ginqlinefacil(GetParam(), numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(numOf(types), count);
    EXPECT_NE(std::end(types), std::find(std::begin(types), std::end(types), GLN_TEK_PRESET_5));
}

TEST_P(TestTekRasterLinePreset, selectsTheNewPatternOnceForTwoClippedPaths)
{
    Gpoint clipped[]{{-1, 0}, {1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_TEK_PRESET_5));

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(clipped), clipped));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(clipped), clipped));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    const std::size_t selected = bytes.find("\x1bMV5");
    ASSERT_NE(std::string::npos, selected);
    EXPECT_EQ(std::string::npos, bytes.find("\x1bMV5", selected + 1));
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTekRasterLinePreset,
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4107, GWSTYPE_TEK4111,
        GWSTYPE_TEK4112, GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21, GWSTYPE_TEK4115,
        GWSTYPE_TEK4115_OPTION22, GWSTYPE_TEK4115_OPTION23, GWSTYPE_TEK4205,
        GWSTYPE_TEK4207, GWSTYPE_TEK4208, GWSTYPE_TEK4209));

using TekMarkerPresetCase = std::tuple<Gwstype, Gint>;

class TestTekRasterMarkerPreset : public TekColorLineCapture,
    public testing::WithParamInterface<TekMarkerPresetCase>
{
public:
    TestTekRasterMarkerPreset() : TekColorLineCapture(std::get<0>(GetParam())) {}
};

TEST_P(TestTekRasterMarkerPreset, selectsTheDocumentedSymbol)
{
    const Gint preset = std::get<1>(GetParam());
    constexpr Gint markers[]{GMK_TEK_SMALL_PLUS, GMK_TEK_SQUARE, GMK_TEK_DOTTED_DIAMOND,
        GMK_TEK_SQUARE_DOT, GMK_TEK_HATCHED_DIAMOND, GMK_TEK_INVERSE_PLUS};
    const Gint index = preset == 1 ? 0 : preset - 5;
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(markers[index]));
    Gpoint marker{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string select = std::string{"\x1bMM"} + static_cast<char>('0' + preset);
    EXPECT_NE(std::string::npos, readOutput().bytes.find(select + "\x1bLH"));
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTekRasterMarkerPreset, testing::Combine(
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4107, GWSTYPE_TEK4111,
        GWSTYPE_TEK4112, GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21, GWSTYPE_TEK4115,
        GWSTYPE_TEK4115_OPTION22, GWSTYPE_TEK4115_OPTION23, GWSTYPE_TEK4205,
        GWSTYPE_TEK4207, GWSTYPE_TEK4208, GWSTYPE_TEK4209), testing::Values(1, 6, 7, 8, 9, 10)));

TEST_F(TestTek4205, reportsTheExtraMarkerTypes)
{
    Gint types[11]{};
    Gmkfac facilities{};
    facilities.types = {numOf(types), types};
    Gint count = 0;

    const Gint status = ginqmarkerfacil(GWSTYPE_TEK4205, numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(numOf(types), count);
    EXPECT_EQ(GMK_TEK_SQUARE, types[6]);
}

TEST_P(TestTekColorLine, clipsAnExtraMarkerThroughTheVectorFallback)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_TEK_SQUARE));
    Gpoint marker{0.125f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_EQ(std::string::npos, bytes.find("\x1bLH"));
    EXPECT_NE(std::string::npos, bytes.find("\x1bLG"));
}

TEST_P(TestTekColorLine, scalesAnExtraMarkerThroughTheVectorFallback)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_TEK_SQUARE));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));
    Gpoint marker{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_EQ(std::string::npos, bytes.find("\x1bLH"));
    EXPECT_NE(std::string::npos, bytes.find("\x1bLG"));
}

TEST_P(TestTekColorLine, retainsTheExtraShapeAfterViewportReplay)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_TEK_SQUARE));
    Gpoint marker{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t before = readOutput().bytes.size();
    Glimit viewport{0, 20, 0, 20};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1bMM6\x1bLH", before));
}

TEST_F(TestTek4105, programsPaletteUsingTektronixHls)
{
    Gcobundl red{1.0f, 0.0f, 0.0f};

    const Gint status = gsetcolorrep(wsId, 7, &red);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    EXPECT_EQ((TerminalBytes{tek4105Setup.bytes + "\x1bTG147G8C2F4"}), readOutput());
}

TEST_F(TestTek4105, clearsTheGraphicsPage)
{
    const Gint status = gclearws(wsId, GALWAYS);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{tek4105Setup.bytes + "\x1b\x0c"}), readOutput());
}

TEST_F(TestTek4105, returnsToAnsiDialogOnClose)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{tek4105Setup.bytes + "\x1f\x1bLV1\x1b%!1"}), readOutput());
}

TEST_F(TestTek4105, reportsEightGraphicsColorIndices)
{
    Gint values[8]{};
    Gintlist indices{0, values};
    Gint count = 0;

    const Gint status = ginqcolorindices(wsId, numOf(values), 0, &indices, &count);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(8, count);
    ASSERT_EQ(8, indices.number);
    EXPECT_EQ(7, values[7]);
}

TEST_F(TestTek4105, colorIndexInquiryHonorsSliceLength)
{
    Gint values[]{-1, -1};
    Gintlist indices{0, values};
    Gint count = 0;

    const Gint status = ginqcolorindices(wsId, 1, 7, &indices, &count);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(8, count);
    EXPECT_EQ(1, indices.number);
    EXPECT_EQ(7, values[0]);
    EXPECT_EQ(-1, values[1]);
}

TEST_F(TestTek4105, rejectsOutOfRangePaletteComponents)
{
    Gcobundl invalid{1.5f, 0.0f, 0.0f};

    const Gint status = gsetcolorrep(wsId, 7, &invalid);

    EXPECT_TRUE(expectError(status, GERROR_INVALID_COLOR, GFN_SET_COLOR_REPRESENTATION));
}

const std::string glyphA{
    "\x1d\x21\x66\x21\x40\x20\x79\x20\x59"
    "\x1d\x21\x66\x21\x40\x20\x79\x21\x48"
    "\x1d\x20\x7d\x20\x5c\x20\x7d\x21\x45"
};

const std::string glyphAEnhanced{
    "\x1d\x20\x68\x69\x20\x48\x20\x65\x66\x20\x46"
    "\x1d\x20\x68\x69\x20\x48\x20\x64\x66\x20\x4a"
    "\x1d\x20\x64\x67\x20\x47\x20\x65\x67\x20\x49"
};

class TestTek4014Text : public terminal_test::TestTekStorageCapture, public testing::WithParamInterface<Gwstype>
{
public:
    TestTek4014Text() : TestTekStorageCapture(GetParam()) {}

protected:
    Gpoint anchor{0.25f, 0.25f};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));
    }

    void plotA()
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_P(TestTek4014Text, reportsTheStrokeAndFilledOutlineFonts)
{
    Gtxfp fonts[12]{};
    Gint count = 0;
    Gtxfac facilities{};
    facilities.fp_list = fonts;

    const Gint status = ginqtextfacil(GetParam(), numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_GE(count, 12);
    ASSERT_EQ(numOf(fonts), facilities.fps);
    EXPECT_EQ(1, fonts[0].font);
    EXPECT_EQ(GP_STROKE, fonts[0].prec);
    EXPECT_EQ(-51, fonts[9].font);
    EXPECT_EQ(GP_STROKE, fonts[9].prec);
}

TEST_P(TestTek4014Text, drawsTheGlyphAsSolidStorageVectors)
{
    ASSERT_NO_FATAL_FAILURE(plotA());

    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? "\x1f\x1b`" + glyphAEnhanced : "\x1f" + glyphA};
    EXPECT_EQ(expected, readOutput());
}

TEST_P(TestTek4014Text, fillsTheGliOutlineFontWithScanlineVectors)
{
    Gtxfp font{-51, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.4f));

    ASSERT_NO_FATAL_FAILURE(plotA());

    const TerminalBytes output = readOutput();
    EXPECT_GT(std::count(output.bytes.begin(), output.bytes.end(), '\x1d'), 15);
}

TEST_P(TestTek4014Text, reportsTheExtentOfTheStrokeGlyph)
{
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "A", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(anchor.x + 0.2f * 80 / 110, extent.concat.x);
    EXPECT_FLOAT_EQ(anchor.y, extent.concat.y);
    EXPECT_FLOAT_EQ(anchor.x, extent.corner_1.x);
    EXPECT_FLOAT_EQ(anchor.y + 0.2f * 105 / 160, extent.corner_3.y);
}

TEST_P(TestTek4014Text, usesWriteThroughForBackgroundText)
{
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(0));

    ASSERT_NO_FATAL_FAILURE(plotA());

    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? "\x1f\x1b`\x1bp" + glyphAEnhanced + "\x1b`" : "\x1f\x1bp" + glyphA + "\x1b`"};
    EXPECT_EQ(expected, readOutput());
}

TEST_P(TestTek4014Text, clipsGlyphStrokesAtTheNormalizationViewport)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    anchor.x = 0.96f;

    ASSERT_NO_FATAL_FAILURE(plotA());

    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? "\x1f\x1b`"
          "\x1d\x20\x62\x68\x20\x4c\x20\x64\x66\x20\x4c"
          "\x1d\x20\x65\x67\x20\x4c\x20\x66\x67\x20\x4c"
        : "\x1f"
          "\x1d\x21\x60\x21\x52\x20\x79\x21\x50"
          "\x1d\x20\x7d\x21\x51\x20\x7d\x21\x52"};
    EXPECT_EQ(expected, readOutput());
}

TEST_P(TestTek4014Text, replaysTheRetainedLayoutAfterRemapping)
{
    ASSERT_NO_FATAL_FAILURE(plotA());
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.4f));
    Glimit viewport{0.0f, 120.0f, 0.0f, 120.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? "\x1f\x1b`" + glyphAEnhanced + "\x1b\x0c\x1b`"
          "\x1d\x20\x6b\x6b\x20\x49\x20\x6a\x67\x20\x47"
          "\x1d\x20\x6b\x6b\x20\x49\x20\x6b\x67\x20\x4b"
          "\x1d\x20\x6d\x68\x20\x48\x20\x6c\x68\x20\x4b"
        : "\x1f" + glyphA + "\x1b\x0c"
          "\x1d\x21\x6e\x21\x47\x20\x7e\x20\x5e"
          "\x1d\x21\x6e\x21\x47\x20\x7e\x21\x4f"
          "\x1d\x21\x63\x21\x41\x21\x63\x21\x4c"};
    EXPECT_EQ(expected, readOutput());
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTek4014Text,
    testing::Values(GWSTYPE_TEK4014, GWSTYPE_TEK4014_ENHANCED),
    [](const testing::TestParamInfo<Gwstype> &info)
    {
        return info.param == GWSTYPE_TEK4014 ? "Baseline" : "Enhanced";
    });

TEST_F(TestTek4014Enhanced, drawsTextAfterLeavingPointPlot)
{
    Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
    Gpoint dot{0.5f, 0.5f};
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &dot));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f\x1b`\x1c\x20\x6a\x6c\x20\x4c\x1f" + glyphAEnhanced}),
        readOutput());
}

class TestTekColorText : public terminal_test::TestTekColorCapture,
    public testing::WithParamInterface<ColorTerminalCase>
{
public:
    TestTekColorText() : TestTekColorCapture(GetParam().type) {}
protected:
    Gpoint anchor{0.25f, 0.25f};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));
    }

    Gint colorIndex() const
    {
        return GetParam().type == GWSTYPE_TEK4205 ? 15 : 3;
    }

    std::string withStrokeColor(std::string commands) const
    {
        for (std::size_t index = commands.find("\x1bML3"); index != std::string::npos;
            index = commands.find("\x1bML3", index + 4))
        {
            commands[index + 3] = static_cast<char>(0x30 | colorIndex());
        }
        return commands;
    }

    void drawA()
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

const std::string glyphColorStrokesA{
    "\x1bML3\x1bLF\x20\x68\x69\x20\x48\x1bLG\x20\x65\x66\x20\x46"
    "\x1bLF\x20\x68\x69\x20\x48\x1bLG\x20\x64\x66\x20\x4a"
    "\x1bLF\x20\x64\x67\x20\x47\x1bLG\x20\x65\x67\x20\x49"
};

TEST_P(TestTekColorText, drawsGlyphStrokesInTheRequestedPaletteIndex)
{
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(colorIndex()));

    ASSERT_NO_FATAL_FAILURE(drawA());

    EXPECT_EQ((TerminalBytes{GetParam().setup.bytes + withStrokeColor(glyphColorStrokesA)}),
        readOutput());
}

TEST_P(TestTekColorText, fillsAnOutlineGlyphWithAColorPanel)
{
    Gtxfp font{-51, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(colorIndex()));

    ASSERT_NO_FATAL_FAILURE(drawA());

    const TerminalBytes output = readOutput();
    const std::string pattern = std::string("\x1bMP") + static_cast<char>(0x20 | colorIndex());
    const std::size_t panel = output.bytes.find(pattern
        + "\x1bLP\x20\x67\x6b\x20\x48"
        "0\x1bLG\x20\x67\x66\x20\x46");
    ASSERT_NE(std::string::npos, panel);
    EXPECT_NE(std::string::npos, output.bytes.find("\x1bLE", panel));
}

TEST_P(TestTekColorText, fillsAClippedOutlineWithClippedScanlineVectors)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    Gtxfp font{-51, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(colorIndex()));
    anchor.x = 0.96f;

    ASSERT_NO_FATAL_FAILURE(drawA());

    const TerminalBytes output = readOutput();
    EXPECT_NE(std::string::npos,
        output.bytes.find(withStrokeColor("\x1bML3\x1bLF"), GetParam().setup.bytes.size()));
    EXPECT_EQ(std::string::npos, output.bytes.find("\x1bLP"));
}

TEST_P(TestTekColorText, clipsGlyphStrokesAtTheNormalizationViewport)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(colorIndex()));
    anchor.x = 0.96f;

    ASSERT_NO_FATAL_FAILURE(drawA());

    EXPECT_EQ((TerminalBytes{GetParam().setup.bytes + withStrokeColor(
        "\x1bML3\x1bLF\x20\x62\x68\x20\x4c\x1bLG\x20\x64\x66\x20\x4c"
        "\x1bLF\x20\x65\x67\x20\x4c\x1bLG\x20\x66\x67\x20\x4c")}),
        readOutput());
}

TEST_P(TestTekColorText, replaysRetainedTextWithItsOriginalColor)
{
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(colorIndex()));
    ASSERT_NO_FATAL_FAILURE(drawA());
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(4));
    Glimit viewport{0.0f, 120.0f, 0.0f, 120.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{GetParam().setup.bytes + withStrokeColor(glyphColorStrokesA + "\x1b\x0c"
        "\x1bML3\x1bLF\x20\x6b\x6b\x20\x49\x1bLG\x20\x6a\x67\x20\x47"
        "\x1bLF\x20\x6b\x6b\x20\x49\x1bLG\x20\x6b\x67\x20\x4b"
        "\x1bLF\x20\x6d\x68\x20\x48\x1bLG\x20\x6c\x68\x20\x4b")}),
        readOutput());
}

TEST_P(TestTekColorText, reportsTheExtentOfTheStrokeGlyph)
{
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "A", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(anchor.x + 0.2f * 80 / 110, extent.concat.x);
    EXPECT_FLOAT_EQ(anchor.y + 0.2f * 105 / 160, extent.corner_3.y);
}

TEST_P(TestTekColorText, reportsStrokeAndOutlineFontFacilities)
{
    Gtxfp fonts[12]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    const Gint status = ginqtextfacil(GetParam().type, numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_GE(count, 12);
    ASSERT_EQ(numOf(fonts), facilities.fps);
    EXPECT_EQ(-51, fonts[9].font);
    EXPECT_EQ(GP_STROKE, fonts[9].prec);
}

INSTANTIATE_TEST_SUITE_P(ColorTerminals, TestTekColorText, testing::Values(
    ColorTerminalCase{GWSTYPE_TEK4105, tek4105Setup},
    ColorTerminalCase{GWSTYPE_TEK4205, tek4205Setup}));

class TestTekGraphicTextBase : public TestTerminalCapture
{
protected:
    explicit TestTekGraphicTextBase(Gwstype type) : TestTerminalCapture(type),
        is4205(type == GWSTYPE_TEK4205) {}

    const bool is4205;
    Gpoint anchor{0.25f, 0.25f};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(is4205 ? 0.09f : 0.07f));
        ASSERT_EQ(GERROR_NONE, gsettextcolorind(is4205 ? 15 : 3));
    }

    void draw()
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

class TestTek4200StrokeGraphtext : public TestTekGraphicTextBase
{
public:
    TestTek4200StrokeGraphtext() : TestTekGraphicTextBase(GWSTYPE_TEK4205) {}

protected:
    void useFont(Gint font, Gtxprec precision)
    {
        Gtxfp selected{font, precision};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&selected));
    }
};

TEST_F(TestTek4200StrokeGraphtext, selectsTheUnitedKingdomPoundGlyph)
{
    useFont(GTXF_TEK_UK, GP_STROKE);

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "#"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("\x1bMQ2\x1bMF3"));
    EXPECT_NE(std::string::npos, bytes.find("\x1bLT1#"));
}

TEST_F(TestTek4200StrokeGraphtext, reportsTheSlantedGlyphBox)
{
    useFont(GTXF_TEK_UK_SLANTED, GP_STROKE);
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "A", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NEAR(0.31f + 0.09f / std::sqrt(3.0f), extent.corner_3.x, 0.00001f);
    EXPECT_FLOAT_EQ(0.33f, extent.concat.x);
}

TEST_F(TestTek4200StrokeGraphtext, selectsTheSlantOnlyWhenItChanges)
{
    useFont(GTXF_TEK_UK_SLANTED, GP_STROKE);

    ASSERT_NO_FATAL_FAILURE(draw());
    ASSERT_NO_FATAL_FAILURE(draw());

    const std::string bytes = readOutput().bytes;
    const std::size_t slant = bytes.find("\x1bMAA>0");
    ASSERT_NE(std::string::npos, slant);
    EXPECT_EQ(std::string::npos, bytes.find("\x1bMAA>0", slant + 1));
}

TEST_F(TestTek4200StrokeGraphtext, restoresStringPrecisionAfterSlantedStrokeText)
{
    useFont(GTXF_TEK_UK_SLANTED, GP_STROKE);
    ASSERT_NO_FATAL_FAILURE(draw());
    const std::size_t before = readOutput().bytes.size();
    useFont(1, GP_STRING);

    ASSERT_NO_FATAL_FAILURE(draw());

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("\x1bMQ1\x1bMA00"));
}

TEST_F(TestTek4200StrokeGraphtext, downloadsTheHostStrokeGlyph)
{
    useFont(GTXF_TEK_DOWNLOADED, GP_STROKE);
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.3f));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    const std::size_t begin = bytes.find("\x1bST]S0D1");
    ASSERT_NE(std::string::npos, begin);
    const std::size_t end = bytes.find("\x1bSU", begin);
    ASSERT_NE(std::string::npos, end);
    const std::string glyph = bytes.substr(begin, end - begin);
    EXPECT_EQ((TerminalBytes{"\x1bST]S0D1"
        "\x1bLF\x3b\x63\x70\x20\x42\x1bLG\x3b\x60\x6b\x20\x40"
        "\x1bLF\x3b\x63\x70\x20\x42\x1bLG\x3b\x62\x6b\x20\x45"
        "\x1bLF\x3b\x6c\x6c\x20\x41\x1bLG\x3b\x6e\x6c\x20\x44"}),
        terminal_test::expandTekNativeVectors(glyph));
    EXPECT_NE(std::string::npos, bytes.find("\x1bMF]S0", end));
}

TEST_F(TestTek4200StrokeGraphtext, reusesTheDownloadedGlyph)
{
    useFont(GTXF_TEK_DOWNLOADED, GP_STROKE);
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.3f));
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, bytes.find("\x1bST"));
    EXPECT_NE(std::string::npos, bytes.find("\x1bLT1A"));
}

TEST_F(TestTek4200StrokeGraphtext, retainsTheHostGlyphAdvance)
{
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.3f));
    useFont(1, GP_STROKE);
    Gextent fallback{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "A", &fallback));
    useFont(GTXF_TEK_DOWNLOADED, GP_STROKE);
    Gextent downloaded{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "A", &downloaded));

    EXPECT_FLOAT_EQ(fallback.concat.x, downloaded.concat.x);
}

class TestTekGraphicText : public TestTekGraphicTextBase,
    public testing::WithParamInterface<ColorTerminalCase>
{
public:
    TestTekGraphicText() : TestTekGraphicTextBase(GetParam().type) {}
};

TEST_P(TestTekGraphicText, emitsNativeGlyphsAtPositionedOrigins)
{
    ASSERT_NO_FATAL_FAILURE(draw());

    const std::string states = is4205 ? "\x1bMQ1\x1bMG1\x1bMN0\x1bMR00\x1bMC090\x1bMT?"
        : "\x1bMN0\x1bMR00\x1bMC070\x1bMT3";
    const std::string second = is4205 ? "\x1bLF\x20\x65\x66\x20\x48\x1bLT1B"
        : "\x1bLF\x20\x67\x66\x20\x47\x1bLT1B";
    EXPECT_EQ((TerminalBytes{GetParam().setup.bytes + states +
        "\x1bLF\x20\x65\x66\x20\x46\x1bLT1A" + second}), readOutput());
}

TEST_P(TestTekGraphicText, reusesTheGraphicTextSettings)
{
    ASSERT_NO_FATAL_FAILURE(draw());
    const std::string first = readOutput().bytes.substr(GetParam().setup.bytes.size());
    const std::size_t firstGlyph = first.find("\x1bLF");
    ASSERT_NE(std::string::npos, firstGlyph);
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(draw());

    EXPECT_EQ((TerminalBytes{first.substr(firstGlyph)}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_P(TestTekGraphicText, reportsNativeCellExtents)
{
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "AB", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(is4205 ? 0.41f : 0.37f, extent.concat.x);
    EXPECT_FLOAT_EQ(is4205 ? 0.40f : 0.36f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(is4205 ? 0.34f : 0.32f, extent.corner_3.y);
}

TEST_P(TestTekGraphicText, emitsTheCardinalRotation)
{
    Gpoint up{-1, 0};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));

    ASSERT_NO_FATAL_FAILURE(draw());

    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1bMRE:0"));
}

TEST_P(TestTekGraphicText, replaysUsingTheRealizedSizeAtTheNewViewport)
{
    ASSERT_NO_FATAL_FAILURE(draw());
    Glimit viewport{0, 200, 0, 200};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(
        is4205 ? "\x1b\x0c\x1bMQ1\x1bMG1\x1bMN0\x1bMR00\x1bMC0A20\x1bMT?"
            : "\x1b\x0c\x1bMN0\x1bMR00\x1bMC0>0\x1bMT3"));
}

TEST_P(TestTekGraphicText, usesTheUpdatedSurfacePalette)
{
    Gcobundl rgb{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, is4205 ? 15 : 3, &rgb));

    ASSERT_NO_FATAL_FAILURE(draw());

    EXPECT_NE(std::string::npos, readOutput().bytes.find(
        is4205 ? "\x1bTG14?F400\x1bMQ1" : "\x1bTG143G8C2F4\x1bMN0"));
}

TEST_P(TestTekGraphicText, fallsBackWhenACharacterWouldBeClipped)
{
    anchor.x = 0.95f;

    ASSERT_NO_FATAL_FAILURE(draw());

    const TerminalBytes output = readOutput();
    EXPECT_EQ(std::string::npos, output.bytes.find("\x1bLT"));
    EXPECT_NE(std::string::npos, output.bytes.find(is4205 ? "\x1bML?\x1bLF" : "\x1bML3\x1bLF"));
}

TEST_P(TestTekGraphicText, usesVectorsForTheOtherModelsSmallestHeight)
{
    ASSERT_EQ(GERROR_NONE, gsetcharheight(is4205 ? 0.07f : 0.09f));

    ASSERT_NO_FATAL_FAILURE(draw());

    const TerminalBytes output = readOutput();
    EXPECT_EQ(std::string::npos, output.bytes.find("\x1bLT"));
    EXPECT_NE(std::string::npos,
        output.bytes.find(is4205 ? "\x1bML?\x1bLF" : "\x1bML3\x1bLF"));
}

TEST_P(TestTekGraphicText, reportsNativeStringPrecision)
{
    Gtxfp fonts[12]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    const Gint status = ginqtextfacil(GetParam().type, numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_GE(count, 12);
    ASSERT_EQ(numOf(fonts), facilities.fps);
    EXPECT_EQ(1, fonts[10].font);
    EXPECT_EQ(GP_STRING, fonts[10].prec);
}

INSTANTIATE_TEST_SUITE_P(ColorTerminals, TestTekGraphicText, testing::Values(
    ColorTerminalCase{GWSTYPE_TEK4105, tek4105Setup},
    ColorTerminalCase{GWSTYPE_TEK4205, tek4205Setup}));

enum class GraphicTextFallback
{
    font, precision, size, expansion, spacing, path, angle, glyph
};

void PrintTo(GraphicTextFallback value, std::ostream *output)
{
    constexpr const char *names[]{"font", "precision", "size", "expansion",
        "spacing", "path", "angle", "glyph"};
    *output << names[static_cast<int>(value)];
}

class TestTek4105GraphicTextFallback : public TestTekGraphicTextBase,
    public testing::WithParamInterface<GraphicTextFallback>
{
public:
    TestTek4105GraphicTextFallback() : TestTekGraphicTextBase(GWSTYPE_TEK4105) {}
};

TEST_P(TestTek4105GraphicTextFallback, usesVectorsForAnUnrealizableRequest)
{
    const char *text = "AB";
    Gtxfp font{2, GP_STRING};
    Gpoint up{1, 1};
    switch (GetParam())
    {
    case GraphicTextFallback::font: ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font)); break;
    case GraphicTextFallback::precision:
        font = {1, GP_STROKE};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        break;
    case GraphicTextFallback::size: ASSERT_EQ(GERROR_NONE, gsetcharheight(0.08f)); break;
    case GraphicTextFallback::expansion: ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.2f)); break;
    case GraphicTextFallback::spacing: ASSERT_EQ(GERROR_NONE, gsetcharspace(0.2f)); break;
    case GraphicTextFallback::path: ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_LEFT)); break;
    case GraphicTextFallback::angle: ASSERT_EQ(GERROR_NONE, gsetcharup(&up)); break;
    case GraphicTextFallback::glyph: text = "ab"; break;
    }

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, text));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const TerminalBytes output = readOutput();
    EXPECT_EQ(std::string::npos, output.bytes.find("\x1bLT"));
    EXPECT_NE(std::string::npos, output.bytes.find("\x1bML3\x1bLF"));
}

INSTANTIATE_TEST_SUITE_P(UnsupportedAttributes, TestTek4105GraphicTextFallback, testing::Values(
    GraphicTextFallback::font, GraphicTextFallback::precision, GraphicTextFallback::size,
    GraphicTextFallback::expansion, GraphicTextFallback::spacing, GraphicTextFallback::path,
    GraphicTextFallback::angle, GraphicTextFallback::glyph));

TEST_F(TestTek4014, drawsPlusMarkerAsSeparateVectors)
{
    Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));

    const Gint status = gpolymarker(1, &center);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x21\x72\x21\x4f\x21\x72\x21\x55"
        "\x1d\x21\x6f\x21\x52\x21\x75\x21\x52"}), readOutput());
}

TEST_F(TestTek4014, opensInAlphaMode)
{
    const TerminalBytes output = readOutput();

    EXPECT_EQ((TerminalBytes{"\x1f"}), output);
}

TEST_F(TestTek4014, updateFlushesBaselineVector)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ((TerminalBytes{"\x1f"}), readOutput());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x20\x60\x20\x40\x38\x6b\x38\x4b"}), readOutput());
}

TEST_F(TestTek4014, clipsLineToWorkstationWindowBeforeMapping)
{
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    Gpoint points[]{{0.0f, 0.25f}, {0.5f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x2c\x66\x20\x40\x38\x6b\x2c\x46"}),
        readOutput());
}

TEST_F(TestTek4014, clearsBeforeReplayingRemappedVectors)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 0.0f}};
    Glimit viewport{0.0f, 64.0f, 0.0f, 64.0f};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t originalSize = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b\x0c\x1d\x20\x60\x20\x40\x20\x60\x22\x40"}),
        (TerminalBytes{readOutput().bytes.substr(originalSize)}));
}

TEST_F(TestTek4014, clearsPage)
{
    const Gint status = gclearws(wsId, GALWAYS);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1b\x0c"}), readOutput());
}

TEST_F(TestTek4014, closeRestoresAlphaMode)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1f"}), readOutput());
}

TEST_F(TestTek4014, reportsMonochromeFacilities)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4014, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
    EXPECT_EQ(2, count);
}
class TestTek4014Fill : public terminal_test::TestTekStorageCapture, public testing::WithParamInterface<Gwstype>
{
public:
    TestTek4014Fill() : TestTekStorageCapture(GetParam()) {}

protected:
    void drawFill(Gflinter style, Gint index = 1, Gint color = 1)
    {
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(style));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(index));
        ASSERT_EQ(GERROR_NONE, gsetfillcolorind(color));
        ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    }

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0.0f, 16.0f, 0.0f, 16.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    Gpoint points[4]{{-0.125f, 0.0f}, {0.125f, 0.0f},
        {0.125f, 0.125f}, {-0.125f, 0.125f}};
};

TEST_P(TestTek4014Fill, clipsHollowOutline)
{
    drawFill(GHOLLOW);

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? "\x1f\x1b`\x1d\x20\x60\x60\x20\x40\x20\x62\x60\x20\x40\x20\x6a\x60\x20\x40\x20\x68\x60\x20\x40"
        : "\x1f\x1d\x20\x60\x20\x40\x20\x60\x20\x42"
          "\x20\x62\x20\x42\x20\x62\x20\x40"};
    EXPECT_EQ(expected, readOutput());
}

constexpr char solidFillVectors[] =
    "\x1d\x20\x60\x20\x40\x20\x60\x20\x42"
    "\x1d\x20\x61\x20\x40\x20\x61\x20\x42";

constexpr char solidFillVectorsEnhanced[] =
    "\x1d\x20\x60\x60\x20\x40\x20\x62\x60\x20\x40"
    "\x1d\x20\x64\x60\x20\x40\x20\x66\x60\x20\x40";

TEST_P(TestTek4014Fill, clipsSolidScanlines)
{
    drawFill(GSOLID);

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? std::string{"\x1f\x1b`"} + solidFillVectorsEnhanced
        : std::string{"\x1f"} + solidFillVectors};
    EXPECT_EQ(expected, readOutput());
}

TEST_P(TestTek4014Fill, simulatesHorizontalHatch)
{
    points[2].y = points[3].y = 0.015625f;
    drawFill(GHATCH, -2);

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? "\x1f\x1b`"
          "\x1d\x20\x60\x60\x20\x40\x20\x62\x60\x20\x40"
          "\x1d\x20\x60\x60\x20\x40\x20\x62\x60\x20\x40"
        : "\x1f\x1d\x20\x60\x20\x40\x20\x60\x20\x42"
          "\x1d\x20\x60\x20\x40\x20\x60\x20\x42"};
    EXPECT_EQ(expected, readOutput());
}

TEST_P(TestTek4014Fill, restoresStorageAfterBackgroundFill)
{
    drawFill(GSOLID, 1, 0);

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? std::string{"\x1f\x1b`\x1bp"} + solidFillVectorsEnhanced + "\x1b`"
        : std::string{"\x1f\x1bp"} + solidFillVectors + "\x1b`"};
    EXPECT_EQ(expected, readOutput());
}

TEST_P(TestTek4014Fill, replaysRetainedFillAfterRemapping)
{
    drawFill(GSOLID);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t originalSize = readOutput().bytes.size();
    Glimit viewport{0.0f, 8.0f, 0.0f, 8.0f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes expected{GetParam() == GWSTYPE_TEK4014_ENHANCED
        ? "\x1b\x0c\x1b`\x1d\x20\x60\x60\x20\x40\x20\x61\x60\x20\x40"
        : "\x1b\x0c\x1d\x20\x60\x20\x40\x20\x60\x20\x41"};
    EXPECT_EQ(expected, (TerminalBytes{readOutput().bytes.substr(originalSize)}));
}

TEST_P(TestTek4014Fill, reportsSimulatedFillFacilities)
{
    Gint hatches[12]{};
    Gint count = 0;
    Gflinter styles[4]{};
    Gflfac facilities{0, styles, hatches, 0};

    const Gint status = ginqfillfacil(GetParam(), numOf(hatches), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(3, facilities.n_interiors);
    EXPECT_EQ(GHOLLOW, facilities.interiors[0]);
    EXPECT_EQ(GSOLID, facilities.interiors[1]);
    EXPECT_EQ(GHATCH, facilities.interiors[2]);
    EXPECT_EQ(12, count);
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTek4014Fill,
    testing::Values(GWSTYPE_TEK4014, GWSTYPE_TEK4014_ENHANCED),
    [](const testing::TestParamInfo<Gwstype> &info)
    {
        return info.param == GWSTYPE_TEK4014 ? "Baseline" : "Enhanced";
    });

TEST_F(TestTek4014Enhanced, drawsFillAfterLeavingPointPlot)
{
    Glimit viewport{0.0f, 16.0f, 0.0f, 16.0f};
    Gpoint dot{0.5f, 0.5f};
    Gpoint points[]{{-0.125f, 0.0f}, {0.125f, 0.0f},
        {0.125f, 0.125f}, {-0.125f, 0.125f}};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &dot));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{std::string{"\x1f\x1b`\x1c\x20\x60\x62\x20\x42\x1f"}
        + solidFillVectorsEnhanced}), readOutput());
}

class TekColorFillCapture : public terminal_test::TestTekColorCapture
{
protected:
    explicit TekColorFillCapture(Gwstype type) : TestTekColorCapture(type),
        fillColor(type == GWSTYPE_TEK4205 ? 15 : 5) {}

    const Gint fillColor;

    std::string lineColor() const
    {
        return std::string{"\x1bML"} + static_cast<char>('0' + fillColor);
    }

    std::string solidPanelColor() const
    {
        return lineColor() + "\x1bMP" + static_cast<char>(' ' + fillColor);
    }
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 16, 0, 16};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        startup = readOutput().bytes.size();
    }

    TerminalBytes drawing() const
    {
        return {readOutput().bytes.substr(startup)};
    }

    Gpoint points[4]{{0, 0}, {0.25f, 0}, {0.25f, 0.125f}, {0, 0.125f}};
    std::size_t startup = 0;
};

class TestTekColorCellArray : public TekColorFillCapture, public testing::WithParamInterface<Gwstype>
{
public:
    TestTekColorCellArray() : TekColorFillCapture(GetParam()) {}

protected:
    Grect rectangle{{0, 0.25f}, {0.5f, 0}};
    Gidim dimensions{1, 1};
    const bool is4205 = GetParam() == GWSTYPE_TEK4205;
    const Gint lastColor = is4205 ? 15 : 7;
    Gint colors[4]{lastColor, lastColor - 5, 0, 4};

    void submit()
    {
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    static std::string address(int x, int y)
    {
        return {' ', static_cast<char>(0x60 + 4 * (y % 4) + x % 4),
            static_cast<char>(0x60 + y / 4), ' ', static_cast<char>(0x40 + x / 4)};
    }

    static std::string panel(int color, int left, int bottom, int right, int top)
    {
        return std::string{"\x1bML"} + static_cast<char>('0' + color) + "\x1bMP"
            + static_cast<char>(color == 0 ? '0' : ' ' + color)
            + "\x1bLP" + address(left, bottom) + "0\x1bLG" + address(right, bottom)
            + "\x1bLG" + address(right, top) + "\x1bLG" + address(left, top) + "\x1bLE";
    }
};

class TestTekPixelReadback : public TekColorFillCapture,
    public testing::WithParamInterface<Gwstype>
{
public:
    TestTekPixelReadback() : TekColorFillCapture(GetParam()) {}

protected:
    void draw(Gidim dimensions, Gint *cells)
    {
        Grect rectangle{{0, 0.5f}, {0.5f, 0}};
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, cells));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    const Gint highestColor = GetParam() == GWSTYPE_TEK4237 ? 4095
        : GetParam() == GWSTYPE_TEK4105 ? 7
        : (GetParam() == GWSTYPE_TEK4224 || GetParam() == GWSTYPE_TEK4225
            || GetParam() == GWSTYPE_TEK4235_8PLANE || GetParam() == GWSTYPE_TEK4236
            || GetParam() == GWSTYPE_TEK4237_8PLANE) ? 255 : 15;
    const Gpoint sample{0.25f, 0.125f};
};

TEST_P(TestTekPixelReadback, readsHighestCellColor)
{
    Gint cell = highestColor;
    ASSERT_NO_FATAL_FAILURE(draw({1, 1}, &cell));
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(cell, color);
}

TEST_P(TestTekPixelReadback, readsRowsTopToBottom)
{
    Gint cells[]{highestColor, highestColor - 6};
    ASSERT_NO_FATAL_FAILURE(draw({1, 2}, cells));
    const Gpoint upperLeft{0.25f, 0.3125f};
    const Gipoint dimensions{1, 3};
    Gint colors[3]{};
    Gpxarray array{GABSENT, colors};

    const Gint status = ginqpixelarray(wsId, &upperLeft, &dimensions, 3, &array);

    ASSERT_EQ(GERROR_NONE, status);
    const std::vector<Gint> expected{cells[0], cells[0], cells[1]};
    EXPECT_EQ(expected, (std::vector<Gint>{colors, colors + 3}));
}

TEST_P(TestTekPixelReadback, retainsIndicesWhenPaletteChanges)
{
    Gint cell = highestColor;
    ASSERT_NO_FATAL_FAILURE(draw({1, 1}, &cell));
    Gcobundl replacement{0.25f, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, cell, &replacement));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(cell, color);
}

TEST_P(TestTekPixelReadback, readsBackgroundAfterClear)
{
    Gint cell = highestColor;
    ASSERT_NO_FATAL_FAILURE(draw({1, 1}, &cell));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0, color);
}

TEST_P(TestTekPixelReadback, reportsClippedSamples)
{
    Gint cell = highestColor;
    ASSERT_NO_FATAL_FAILURE(draw({1, 1}, &cell));
    const Gpoint upperLeft{-0.0625f, 0.125f};
    const Gipoint dimensions{2, 1};
    Gint colors[2]{};
    Gpxarray array{GABSENT, colors};

    const Gint status = ginqpixelarray(wsId, &upperLeft, &dimensions, 2, &array);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GPRESENT, array.covalid);
    EXPECT_EQ((std::vector<Gint>{-1, highestColor}), (std::vector<Gint>{colors, colors + 2}));
}

TEST_P(TestTekPixelReadback, tracksReplayedCellsAtTheNewViewport)
{
    Gint cell = highestColor;
    ASSERT_NO_FATAL_FAILURE(draw({1, 1}, &cell));
    Glimit viewport{0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint oldLocation{0.75f, 0.25f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &oldLocation, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0, color);
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTekPixelReadback,
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4205, GWSTYPE_TEK4207,
        GWSTYPE_TEK4208, GWSTYPE_TEK4209, GWSTYPE_TEK4224, GWSTYPE_TEK4225,
        GWSTYPE_TEK4235, GWSTYPE_TEK4235_8PLANE, GWSTYPE_TEK4236,
        GWSTYPE_TEK4237, GWSTYPE_TEK4237_8PLANE),
    [](const testing::TestParamInfo<Gwstype> &info)
    {
        return info.param == GWSTYPE_TEK4237 ? "Tek4237"
            : info.param == GWSTYPE_TEK4237_8PLANE ? "Tek4237EightPlane"
            : info.param == GWSTYPE_TEK4236 ? "Tek4236"
            : info.param == GWSTYPE_TEK4235 ? "Tek4235"
            : info.param == GWSTYPE_TEK4235_8PLANE ? "Tek4235EightPlane"
            : info.param == GWSTYPE_TEK4225 ? "Tek4225"
            : info.param == GWSTYPE_TEK4224 ? "Tek4224"
            : info.param == GWSTYPE_TEK4209 ? "Tek4209"
            : info.param == GWSTYPE_TEK4208 ? "Tek4208"
            : info.param == GWSTYPE_TEK4207 ? "Tek4207" : tekColorTestName(info.param);
    });

TEST_P(TestTekColorCellArray, drawsClippedPanelsInDirectedRowOrder)
{
    rectangle = {{0.75f, 0.25f}, {-0.25f, 0.75f}};
    dimensions = {2, 2};
    Glimit clip{0.125f, 0.625f, 0.375f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ((TerminalBytes{panel(lastColor, 4, 6, 10, 8) + panel(lastColor - 5, 2, 6, 4, 8)
        + panel(0, 4, 8, 10, 10) + panel(4, 2, 8, 4, 10)}), drawing());
}

TEST_P(TestTekColorCellArray, coalescesAdjacentCellsOfTheSameColor)
{
    dimensions = {3, 1};
    colors[1] = colors[0];
    colors[2] = lastColor - 5;

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ((TerminalBytes{panel(lastColor, 0, 0, 5, 4)
        + panel(lastColor - 5, 5, 0, 8, 4)}), drawing());
}

TEST_P(TestTekColorCellArray, usesForegroundForAnUnavailableColor)
{
    colors[0] = lastColor + 1;

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ((TerminalBytes{panel(1, 0, 0, 8, 4)}), drawing());
}

TEST_P(TestTekColorCellArray, usesTheReprogrammedPaletteSlot)
{
    Gcobundl color = is4205 ? Gcobundl{0.25f, 0.5f, 0.75f} : Gcobundl{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, lastColor, &color));

    ASSERT_NO_FATAL_FAILURE(submit());

    const char *palette = is4205 ? "\x1bTG14?A9C2D;" : "\x1bTG147G8C2F4";
    EXPECT_EQ((TerminalBytes{palette + panel(lastColor, 0, 0, 8, 4)}), drawing());
}

TEST_P(TestTekColorCellArray, replaysTheRetainedPanelAtTheNewViewport)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    startup = readOutput().bytes.size();
    colors[0] = 3;
    Glimit viewport{0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b\x0c" + panel(lastColor, 0, 0, 4, 2)}), drawing());
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTekColorCellArray,
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4205),
    [](const testing::TestParamInfo<Gwstype> &info) { return tekColorTestName(info.param); });

class TestTekPanelPatternAlignment : public TekColorFillCapture,
    public testing::WithParamInterface<Gwstype>
{
public:
    TestTekPanelPatternAlignment() : TekColorFillCapture(GetParam()) {}

protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TekColorFillCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(16));
        points[0].x = points[3].x = -0.25f;
    }

    void submit()
    {
        ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    void changePatternGeometry()
    {
        Gpoint origin{0.3f, 0.7f};
        Gpoint size{0.18f, 0.24f};
        ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
        ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    }
};

TEST_P(TestTekPanelPatternAlignment, keepsTheNativePanelPatternAfterGeometryChanges)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    const TerminalBytes original = drawing();
    ASSERT_NE(std::string::npos, original.bytes.find("\x1bMPA0"));
    startup = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(changePatternGeometry());

    ASSERT_NO_FATAL_FAILURE(submit());

    const std::size_t beginPanel = original.bytes.find("\x1bLP");
    ASSERT_NE(std::string::npos, beginPanel);
    EXPECT_EQ((TerminalBytes{original.bytes.substr(beginPanel)}), drawing());
}

TEST_P(TestTekPanelPatternAlignment, keepsTheNativePanelPatternOnRemappedReplay)
{
    ASSERT_NO_FATAL_FAILURE(changePatternGeometry());
    ASSERT_NO_FATAL_FAILURE(submit());
    startup = readOutput().bytes.size();
    Glimit viewport{0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b\x0c\x1bML1\x1bMPA0\x1bLP\x20\x60\x60\x20\x40" "0"
        "\x1bLG\x20\x62\x60\x20\x40\x1bLG\x20\x66\x60\x20\x40"
        "\x1bLG\x20\x64\x60\x20\x40\x1bLE"}), drawing());
}

INSTANTIATE_TEST_SUITE_P(Tek4105, TestTekPanelPatternAlignment, testing::Values(GWSTYPE_TEK4105));

INSTANTIATE_TEST_SUITE_P(Tek4205, TestTekPanelPatternAlignment, testing::Values(GWSTYPE_TEK4205));

class TestTekColorFill : public TekColorFillCapture, public testing::WithParamInterface<Gwstype>
{
public:
    TestTekColorFill() : TekColorFillCapture(GetParam()) {}
};

TEST_P(TestTekColorFill, clipsHollowBoundaryWithoutAddingClipEdge)
{
    points[0].x = points[3].x = -0.25f;
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));

    const Gint status = gfillarea(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1bML1\x1bLF\x20\x60\x60\x20\x40"
        "\x1bLG\x20\x60\x60\x20\x41\x1bLG\x20\x68\x60\x20\x41"
        "\x1bLG\x20\x68\x60\x20\x40"}), drawing());
}

TEST_P(TestTekColorFill, fillsPanelWithRequestedColor)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(fillColor));

    const Gint status = gfillarea(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{solidPanelColor() + "\x1bLP\x20\x60\x60\x20\x40" "0"
        "\x1bLG\x20\x60\x60\x20\x41\x1bLG\x20\x68\x60\x20\x41"
        "\x1bLG\x20\x68\x60\x20\x40\x1bLE"}), drawing());
}

TEST_P(TestTekColorFill, clipsSolidScanlines)
{
    points[0].x = points[3].x = -0.25f;
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    const Gint status = gfillarea(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1bML1\x1bLF\x20\x60\x60\x20\x40"
        "\x1bLG\x20\x60\x60\x20\x41\x1bLF\x20\x64\x60\x20\x40"
        "\x1bLG\x20\x64\x60\x20\x41"}), drawing());
}

class TestTekColorPattern : public TekColorFillCapture,
    public testing::WithParamInterface<std::tuple<Gwstype, int>>
{
public:
    TestTekColorPattern() : TekColorFillCapture(std::get<0>(GetParam())) {}
};

TEST_P(TestTekColorPattern, selectsNativePattern)
{
    const int pattern = std::get<1>(GetParam());
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(pattern));
    std::string expected = "\x1bML1\x1bMP";
    if (pattern >= 16)
    {
        expected.push_back(static_cast<char>('A' + pattern / 16 - 1));
    }
    expected.push_back(static_cast<char>('0' + pattern % 16));
    expected += "\x1bLP\x20\x60\x60\x20\x40" "0"
        "\x1bLG\x20\x60\x60\x20\x41\x1bLG\x20\x68\x60\x20\x41"
        "\x1bLG\x20\x68\x60\x20\x40\x1bLE";

    const Gint status = gfillarea(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{expected}), drawing());
}

INSTANTIATE_TEST_SUITE_P(Standard, TestTekColorPattern,
    testing::Combine(testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4205), testing::Range(1, 17)));
INSTANTIATE_TEST_SUITE_P(Dither, TestTekColorPattern,
    testing::Combine(testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4205), testing::Range(50, 175)));

TEST_P(TestTekColorFill, clipsNativePatternPanel)
{
    points[0].x = points[3].x = -0.25f;
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(16));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(fillColor));

    const Gint status = gfillarea(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{lineColor() + "\x1bMPA0\x1bLP\x20\x60\x60\x20\x40" "0"
        "\x1bLG\x20\x60\x60\x20\x41\x1bLG\x20\x68\x60\x20\x41"
        "\x1bLG\x20\x68\x60\x20\x40\x1bLE"}), drawing());
}

TEST_P(TestTekColorFill, outlinesReservedPattern)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(17));

    const Gint status = gfillarea(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1bML1\x1bLF\x20\x60\x60\x20\x40"
        "\x1bLG\x20\x60\x60\x20\x41\x1bLG\x20\x68\x60\x20\x41"
        "\x1bLG\x20\x68\x60\x20\x40\x1bLG\x20\x60\x60\x20\x40"}), drawing());
}

TEST_P(TestTekColorFill, simulatesHatchInRequestedColor)
{
    points[2].y = points[3].y = 0.0078125f;
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHATCH));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(-2));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(fillColor));

    const Gint status = gfillarea(numOf(points), points);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{lineColor() + "\x1bLF\x20\x60\x60\x20\x40"
        "\x1bLG\x20\x60\x60\x20\x41"}), drawing());
}

TEST_P(TestTekColorFill, reportsFillFacilities)
{
    Gflinter styles[4]{};
    Gint hatches[12]{};
    Gflfac facilities{0, styles, hatches, 0};
    Gint count = 0;

    const Gint status = ginqfillfacil(GetParam(), numOf(hatches), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(4, facilities.n_interiors);
    EXPECT_EQ(GHOLLOW, styles[0]);
    EXPECT_EQ(GSOLID, styles[1]);
    EXPECT_EQ(GPATTERN, styles[2]);
    EXPECT_EQ(GHATCH, styles[3]);
    EXPECT_EQ(12, count);
}

TEST_P(TestTekColorFill, replaysPanelAtNewViewport)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    startup = readOutput().bytes.size();
    Glimit viewport{0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b\x0c\x1bML1\x1bMP!\x1bLP\x20\x60\x60\x20\x40" "0"
        "\x1bLG\x20\x62\x60\x20\x40\x1bLG\x20\x66\x60\x20\x40"
        "\x1bLG\x20\x64\x60\x20\x40\x1bLE"}), drawing());
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTekColorFill,
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4205),
    [](const testing::TestParamInfo<Gwstype> &info)
    {
        return info.param == GWSTYPE_TEK4105 ? "Tek4105" : "Tek4205";
    });

class TestTek4010 : public terminal_test::TestTekStorageCapture
{
public:
    TestTek4010() : TestTekStorageCapture(GWSTYPE_TEK4010) {}
};

TEST_F(TestTek4010, opensAndClosesInAlphaMode)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1f"}), readOutput());
}

TEST_F(TestTek4010, reportsVisibleRasterSize)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_TEK4010, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1024, size.raster.x);
    EXPECT_EQ(781, size.raster.y);
}

TEST_F(TestTek4010, reportsSoftwareLineTypes)
{
    Gint types[4]{};
    Gint count = 0;
    Glnfac facilities{};
    facilities.types = {numOf(types), types};

    const Gint status = ginqlinefacil(GWSTYPE_TEK4010, numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(4, count);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

TEST_F(TestTek4010, clipsVectorsAtVisibleTopAndHorizontalEdges)
{
    constexpr Gfloat top = 780.0f / 1023.0f;
    Glimit window{0, 1, 0, top};
    Gpoint points[]{{-1, top}, {2, top}};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x38\x6c\x20\x40\x38\x6c\x3f\x5f"}), readOutput());
}

class TestTek4010Vectors : public TestTek4010
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4010::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

using DashCapture = std::tuple<Gint, TerminalBytes>;

class TestTek4010Dash : public TestTek4010Vectors, public testing::WithParamInterface<DashCapture>
{
};

TEST_P(TestTek4010Dash, drawsPatternAcrossVertex)
{
    Gpoint points[]{{0, 0}, {0.04f, 0}, {0.16f, 0}};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(std::get<0>(GetParam())));

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::get<1>(GetParam()), readOutput());
}

INSTANTIATE_TEST_SUITE_P(LineTypes, TestTek4010Dash, testing::Values(
    DashCapture{GLN_DASHED, {"\x1f"
        "\x1d\x20\x60\x20\x40\x20\x60\x20\x44\x20\x60\x20\x48"
        "\x1d\x20\x60\x20\x4d\x20\x60\x20\x50"}},
    DashCapture{GLN_DOTTED, {"\x1f"
        "\x1d\x20\x60\x20\x40\x20\x60\x20\x41"
        "\x1d\x20\x60\x20\x43\x20\x60\x20\x44"
        "\x1d\x20\x60\x20\x46\x20\x60\x20\x47"
        "\x1d\x20\x60\x20\x49\x20\x60\x20\x4a"
        "\x1d\x20\x60\x20\x4c\x20\x60\x20\x4d"
        "\x1d\x20\x60\x20\x4f\x20\x60\x20\x50"}},
    DashCapture{GLN_DASHDOT, {"\x1f"
        "\x1d\x20\x60\x20\x40\x20\x60\x20\x44\x20\x60\x20\x48"
        "\x1d\x20\x60\x20\x4c\x20\x60\x20\x4d"}}));

TEST_F(TestTek4010Vectors, drawsDotWithCoincidentGraphAddresses)
{
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x21\x72\x21\x52\x21\x72\x21\x52"}), readOutput());
}

TEST_F(TestTek4010Vectors, keepsShapedMarkerStrokesSolid)
{
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x21\x72\x21\x4f\x21\x72\x21\x55"
        "\x1d\x21\x6f\x21\x52\x21\x75\x21\x52"}), readOutput());
}

TEST_F(TestTek4010Vectors, drawsStrokeText)
{
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f" + glyphA}), readOutput());
}

TEST_F(TestTek4010Vectors, skipsBackgroundTextOnStorageTube)
{
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(0));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f"}), readOutput());
}

TEST_F(TestTek4010Vectors, fillsSolidAreaWithScanlines)
{
    Gpoint rectangle[]{{0, 0}, {0.04f, 0}, {0.04f, 0.015625f}, {0, 0.015625f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(rectangle), rectangle));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x20\x60\x20\x40\x20\x60\x20\x44"
        "\x1d\x20\x61\x20\x40\x20\x61\x20\x44"}), readOutput());
}

TEST_F(TestTek4010Vectors, clearsBeforeReplayingRemappedVectors)
{
    Gpoint points[]{{0, 0}, {1, 0}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t size = readOutput().bytes.size();
    Glimit viewport{0, 16, 0, 16};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b\x0c\x1d\x20\x60\x20\x40\x20\x60\x20\x50"}),
        (TerminalBytes{readOutput().bytes.substr(size)}));
}

class TestTerminalFixedWidth : public TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
public:
    TestTerminalFixedWidth() : TestTerminalCapture(GetParam()) {}

protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 16, 0, 16};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    Gint submit()
    {
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        const Gint status = gpolyline(numOf(points), points);
        EXPECT_EQ(GERROR_NONE, status);
        return gupdatews(wsId, GPERFORM);
    }
};

TEST_P(TestTerminalFixedWidth, keepsNominalVectorBytesForWideRequests)
{
    const std::size_t startup = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, submit());
    const TerminalBytes nominal{readOutput().bytes.substr(startup)};
    ASSERT_FALSE(nominal.bytes.empty());
    const std::size_t offset = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(6));

    const Gint status = submit();

    ASSERT_EQ(GERROR_NONE, status);
    const bool colorTerminal = GetParam() == GWSTYPE_TEK4105 || GetParam() == GWSTYPE_TEK4205;
    EXPECT_EQ((TerminalBytes{nominal.bytes.substr(colorTerminal ? 4 : GetParam() == GWSTYPE_HP2648A ? 7 : 0)}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_P(TestTerminalFixedWidth, replaysUsingNominalVectorBytes)
{
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(6));
    ASSERT_EQ(GERROR_NONE, submit());
    Glimit viewport{0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const std::size_t replayOffset = readOutput().bytes.size();

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes replay{readOutput().bytes.substr(replayOffset)};
    const std::size_t nominalOffset = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(1));
    ASSERT_EQ(GERROR_NONE, submit());
    const TerminalBytes nominal{readOutput().bytes.substr(nominalOffset)};
    ASSERT_FALSE(nominal.bytes.empty());
    ASSERT_GE(replay.bytes.size(), nominal.bytes.size());
    EXPECT_EQ(nominal, (TerminalBytes{replay.bytes.substr(replay.bytes.size() - nominal.bytes.size())}));
}

TEST_P(TestTerminalFixedWidth, reportsOneNominalLineWidth)
{
    Glnfac facilities{};
    Gint count = 0;

    const Gint status = ginqlinefacil(GetParam(), 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1, facilities.widths);
    EXPECT_FLOAT_EQ(1, facilities.nom_width);
    EXPECT_FLOAT_EQ(1, facilities.min_width);
    EXPECT_FLOAT_EQ(1, facilities.max_width);
}

INSTANTIATE_TEST_SUITE_P(Tek4010, TestTerminalFixedWidth, testing::Values(GWSTYPE_TEK4010));

INSTANTIATE_TEST_SUITE_P(Tek4014, TestTerminalFixedWidth,
    testing::Values(GWSTYPE_TEK4014));

INSTANTIATE_TEST_SUITE_P(Enhanced4014, TestTerminalFixedWidth,
    testing::Values(GWSTYPE_TEK4014_ENHANCED));

INSTANTIATE_TEST_SUITE_P(Tek4105, TestTerminalFixedWidth,
    testing::Values(GWSTYPE_TEK4105));

INSTANTIATE_TEST_SUITE_P(Tek4205, TestTerminalFixedWidth,
    testing::Values(GWSTYPE_TEK4205));

INSTANTIATE_TEST_SUITE_P(Hp2648a, TestTerminalFixedWidth,
    testing::Values(GWSTYPE_HP2648A));

class TestTerminalMarkerScale : public TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
public:
    TestTerminalMarkerScale() : TestTerminalCapture(GetParam()) {}

protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 32, 0, 32};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void submit()
    {
        Gpoint center{0.5f, 0.5f};
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_P(TestTerminalMarkerScale, keepsTheDotAtItsMinimumSize)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    const std::size_t startup = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(submit());
    const TerminalBytes nominal{readOutput().bytes.substr(startup)};
    ASSERT_FALSE(nominal.bytes.empty());
    const std::size_t offset = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(12));

    ASSERT_NO_FATAL_FAILURE(submit());

    const bool colorTerminal = GetParam() == GWSTYPE_TEK4105 || GetParam() == GWSTYPE_TEK4205;
    EXPECT_EQ((TerminalBytes{nominal.bytes.substr(colorTerminal ? 8 : GetParam() == GWSTYPE_HP2648A ? 7 : 0)}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_P(TestTerminalMarkerScale, replaysTheRetainedMarkerScale)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));
    ASSERT_NO_FATAL_FAILURE(submit());
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(1));
    Glimit viewport{0, 24, 0, 24};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const std::size_t offset = readOutput().bytes.size();

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes replay{readOutput().bytes.substr(offset)};
    const std::size_t nominalOffset = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(submit());
    const TerminalBytes nominal{readOutput().bytes.substr(nominalOffset)};
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));
    const std::size_t scaledOffset = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(submit());
    const TerminalBytes scaled{readOutput().bytes.substr(scaledOffset)};
    EXPECT_FALSE(scaled.bytes.empty());
    EXPECT_NE(scaled.bytes, nominal.bytes);
    ASSERT_GE(replay.bytes.size(), scaled.bytes.size());
    EXPECT_EQ(scaled, (TerminalBytes{replay.bytes.substr(replay.bytes.size() - scaled.bytes.size())}));
}

TEST_P(TestTerminalMarkerScale, reportsTheImplementedMarkerSizeRange)
{
    Gmkfac facilities{};
    Gint count = 0;

    const Gint status = ginqmarkerfacil(GetParam(), 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(6, facilities.nom_size);
    EXPECT_FLOAT_EQ(2, facilities.min_size);
    EXPECT_FLOAT_EQ(384, facilities.max_size);
}

INSTANTIATE_TEST_SUITE_P(Tek4010, TestTerminalMarkerScale, testing::Values(GWSTYPE_TEK4010));

INSTANTIATE_TEST_SUITE_P(Tek4014, TestTerminalMarkerScale,
    testing::Values(GWSTYPE_TEK4014));

INSTANTIATE_TEST_SUITE_P(Enhanced4014, TestTerminalMarkerScale,
    testing::Values(GWSTYPE_TEK4014_ENHANCED));

INSTANTIATE_TEST_SUITE_P(Tek4105, TestTerminalMarkerScale,
    testing::Values(GWSTYPE_TEK4105));

INSTANTIATE_TEST_SUITE_P(Tek4205, TestTerminalMarkerScale,
    testing::Values(GWSTYPE_TEK4205));

INSTANTIATE_TEST_SUITE_P(Hp2648a, TestTerminalMarkerScale, testing::Values(GWSTYPE_HP2648A));

class TestTerminalCharacterPrecision : public TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
public:
    TestTerminalCharacterPrecision() : TestTerminalCapture(GetParam()) {}

protected:
    Gpoint anchor{0.25f, 0.25f};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 64, 0, 64};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Gtxfp precision{1, GP_CHAR};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&precision));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.25f));
        ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.5f));
        ASSERT_EQ(GERROR_NONE, gsetcharspace(0.2f));
    }

    void submit()
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_P(TestTerminalCharacterPrecision, reportsFontOneAtCharacterPrecision)
{
    Gtxfp fonts[20]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    const Gint status = ginqtextfacil(GetParam(), numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(std::any_of(fonts, fonts + facilities.fps,
        [](const Gtxfp &font) { return font.font == 1 && font.prec == GP_CHAR; }));
}

TEST_P(TestTerminalCharacterPrecision, matchesStrokeExtentsWithIndividualAttributes)
{
    Gextent character{};

    const Gint status = ginqtextextent(wsId, &anchor, "AB", &character);

    ASSERT_EQ(GERROR_NONE, status);
    Gtxfp strokePrecision{1, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&strokePrecision));
    Gextent strokes{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &strokes));
    EXPECT_GT(character.concat.x, anchor.x);
    EXPECT_FLOAT_EQ(strokes.concat.x, character.concat.x);
    EXPECT_FLOAT_EQ(strokes.corner_3.y, character.corner_3.y);
}

TEST_P(TestTerminalCharacterPrecision, replaysCharacterGeometryAfterAttributesChange)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1));
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0));
    Glimit viewport{0, 48, 0, 48};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const std::size_t offset = readOutput().bytes.size();

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes replay{readOutput().bytes.substr(offset)};
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.5f));
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.2f));
    const std::size_t expectedOffset = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(submit());
    const TerminalBytes expected{readOutput().bytes.substr(expectedOffset)};
    ASSERT_FALSE(expected.bytes.empty());
    ASSERT_GE(replay.bytes.size(), expected.bytes.size());
    EXPECT_EQ(expected,
        (TerminalBytes{replay.bytes.substr(replay.bytes.size() - expected.bytes.size())}));
}

INSTANTIATE_TEST_SUITE_P(Tek4010, TestTerminalCharacterPrecision, testing::Values(GWSTYPE_TEK4010));

INSTANTIATE_TEST_SUITE_P(Tek4014, TestTerminalCharacterPrecision,
    testing::Values(GWSTYPE_TEK4014));

INSTANTIATE_TEST_SUITE_P(Enhanced4014, TestTerminalCharacterPrecision,
    testing::Values(GWSTYPE_TEK4014_ENHANCED));

INSTANTIATE_TEST_SUITE_P(Tek4105, TestTerminalCharacterPrecision,
    testing::Values(GWSTYPE_TEK4105));

INSTANTIATE_TEST_SUITE_P(Tek4205, TestTerminalCharacterPrecision,
    testing::Values(GWSTYPE_TEK4205));

INSTANTIATE_TEST_SUITE_P(Hp2648a, TestTerminalCharacterPrecision,
    testing::Values(GWSTYPE_HP2648A));

class TestTekStorageCellArray : public TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
public:
    TestTekStorageCellArray() : TestTerminalCapture(GetParam()) {}

protected:
    Grect rectangle{{0, 0.5f}, {0.5f, 0}};
    Gidim dimensions{1, 1};
    Gint colors[4]{1, 0, 0, 1};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 8, 0, 8};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void submit()
    {
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    std::string span(int left, int right, int y) const
    {
        const auto address = [this, y](int x) -> std::string
        {
            if (GetParam() == GWSTYPE_TEK4014_ENHANCED)
            {
                return {'\x20', static_cast<char>(0x60 + (y % 4) * 4 + x % 4),
                    static_cast<char>(0x60 + y / 4), '\x20', static_cast<char>(0x40 + x / 4)};
            }
            return {'\x20', static_cast<char>(0x60 + y), '\x20', static_cast<char>(0x40 + x)};
        };
        return '\x1d' + address(left) + address(right);
    }

    std::string background(const std::string &spans) const
    {
        return GetParam() == GWSTYPE_TEK4010 ? "" : "\x1bp" + spans + "\x1b\x60";
    }

    const char *resetMode() const
    {
        return GetParam() == GWSTYPE_TEK4014_ENHANCED ? "\x1b\x60" : "";
    }
};

TEST_P(TestTekStorageCellArray, clipsReversedCellsWithoutMovingTheirEdges)
{
    rectangle = {{0.75f, 0.25f}, {-0.25f, 0.75f}};
    dimensions = {2, 2};
    Glimit clip{0.125f, 0.625f, 0.25f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ((TerminalBytes{std::string{"\x1f"} + resetMode() + span(2, 5, 4) + span(2, 5, 3)
        + background(span(1, 1, 4) + span(1, 1, 3)) + background(span(2, 5, 5))
        + span(1, 1, 5)}), readOutput());
}

TEST_P(TestTekStorageCellArray, usesTheModelBeamModeForBackgroundCells)
{
    Gpoint line[]{{0, 0.25f}, {0.5f, 0.25f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(line), line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const TerminalBytes prior = readOutput();
    dimensions = {2, 1};
    rectangle = {{0, 0.25f}, {1, 0}};
    colors[0] = 0;
    colors[1] = 1;

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ((TerminalBytes{prior.bytes + background(span(0, 3, 2) + span(0, 3, 1))
        + span(4, 7, 2) + span(4, 7, 1)}), readOutput());
}

TEST_P(TestTekStorageCellArray, replaysSpansAtTheRemappedViewport)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    const std::size_t offset = readOutput().bytes.size();
    colors[0] = 0;
    Glimit viewport{0, 4, 0, 4};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{std::string{"\x1b\x0c"} + resetMode() + span(0, 1, 2) + span(0, 1, 1)}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

INSTANTIATE_TEST_SUITE_P(StorageTerminals, TestTekStorageCellArray,
    testing::Values(GWSTYPE_TEK4010, GWSTYPE_TEK4014, GWSTYPE_TEK4014_ENHANCED),
    [](const testing::TestParamInfo<Gwstype> &info)
    {
        if (info.param == GWSTYPE_TEK4014_ENHANCED)
        {
            return "Enhanced";
        }
        return info.param == GWSTYPE_TEK4010 ? "Tek4010" : "Tek4014";
    });

TEST_F(TestTek4014Enhanced, drawsCellSpansInSolidModeAfterADashedLine)
{
    Glimit viewport{0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    Gpoint line[]{{0, 0}, {1, 0}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(line), line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    Grect rectangle{{0.125f, 0.125f}, {0.375f, 0}};
    Gidim dimensions{1, 1};
    Gint colors[]{1};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1b\x60\x1d\x20\x65\x60\x20\x40\x20\x66\x60\x20\x40"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST(TestTerminalAttribute, queuedSelectionIsIsolated)
{
    gks::TerminalAttribute<Gint> first;
    gks::TerminalAttribute<Gint> second;
    ASSERT_TRUE(first.select(2));

    const bool needsCommand = second.select(2);

    EXPECT_TRUE(needsCommand);
}

TEST(TestTerminalAttribute, reusesSelectionAcrossSuccessfulWrites)
{
    gks::TerminalAttribute<Gint> attribute;
    ASSERT_TRUE(attribute.select(2));
    ASSERT_FALSE(attribute.select(2));

    attribute.outputCompleted(true);

    EXPECT_FALSE(attribute.select(2));
}

TEST(TestTerminalAttribute, forgetsSelectionAfterFailedWrites)
{
    gks::TerminalAttribute<Gint> attribute;
    ASSERT_TRUE(attribute.select(2));
    attribute.outputCompleted(true);
    ASSERT_TRUE(attribute.select(3));

    attribute.outputCompleted(false);

    EXPECT_TRUE(attribute.select(2));
}

class ScriptedByteSink : public gks::TerminalByteSink
{
public:
    TerminalBytes output;
    std::deque<gks::TerminalWriteResult> writes;

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (writes.empty())
        {
            output.bytes.append(bytes);
            return {bytes.size(), false};
        }

        const gks::TerminalWriteResult result = writes.front();
        writes.pop_front();
        output.bytes.append(bytes.substr(0, result.count));
        return result;
    }
};

TEST(TestTekDownloadedGraphtext, rebuildsTheOwnedSlotAfterAnInterruptedDefinition)
{
    std::unique_ptr<ScriptedByteSink> sink = std::make_unique<ScriptedByteSink>();
    ScriptedByteSink *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation = gks::openTek4205WithSink(std::move(sink));
    ASSERT_NE(nullptr, workstation);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::Text label{{0.25f, 0.25f}, {0.3f, 0}, {0, 0.3f}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {GTXF_TEK_DOWNLOADED, GP_STROKE}, 1, 1, 0};
    workstation->drawText(label, transform);
    terminal->writes = {{40, true}};
    ASSERT_FALSE(workstation->update());
    terminal->output.bytes.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal->output.bytes.find("\x1bSU\x1bSZ]S0!"));
    EXPECT_NE(std::string::npos, terminal->output.bytes.find("\x1bST]S0D1"));
}

TEST(TestTekDownloadedGraphtext, preservesAnExistingTerminalFontOnAttach)
{
    std::unique_ptr<ScriptedByteSink> sink = std::make_unique<ScriptedByteSink>();
    ScriptedByteSink *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation =
        gks::openTekColorPreservingWithSink(std::move(sink), GWSTYPE_TEK4205);
    ASSERT_NE(nullptr, workstation);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::Text label{{0.25f, 0.25f}, {0.3f, 0}, {0, 0.3f}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {GTXF_TEK_DOWNLOADED, GP_STROKE}, 1, 1, 0};
    terminal->output.bytes.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, terminal->output.bytes.find("\x1bSZ"));
    EXPECT_NE(std::string::npos, terminal->output.bytes.find("\x1bLG"));
}

TEST(TestTekDownloadedGraphtext, releasesItsFontOnClose)
{
    std::unique_ptr<ScriptedByteSink> sink = std::make_unique<ScriptedByteSink>();
    ScriptedByteSink *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation = gks::openTek4205WithSink(std::move(sink));
    ASSERT_NE(nullptr, workstation);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::Text label{{0.25f, 0.25f}, {0.3f, 0}, {0, 0.3f}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {GTXF_TEK_DOWNLOADED, GP_STROKE}, 1, 1, 0};
    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());
    terminal->output.bytes.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_NE(std::string::npos, terminal->output.bytes.find("\x1bSZ]S0!"));
}

class TestTek4200CellRuns : public testing::TestWithParam<Gwstype>
{
protected:
    class Capture : public ScriptedByteSink
    {
    public:
        bool supportsRead() const override { return true; }
    };

    void open()
    {
        std::unique_ptr<Capture> sink = std::make_unique<Capture>();
        terminal = sink.get();
        workstation = gks::openTekColorWithGinDevice(std::move(sink), GetParam(),
            gks::TekGinDevice::Keyboard);
        ASSERT_NE(nullptr, workstation);
        terminal->output.bytes.clear();
    }

    const Gtran transform{{0, 100, 0, 100}, {0, 100, 0, 100}};
    gks::CellArray array{{{14, 22}, {10, 20}}, {2, 2}, 2, {15, 2, 0, 9},
        Glimit{11, 20, 19, 23}};
    ScriptedByteSink *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_P(TestTek4200CellRuns, writesAsymmetricIndexedRowsFromTopLeft)
{
    ASSERT_NO_FATAL_FAILURE(open());

    workstation->cellArray(array, transform);
    ASSERT_TRUE(workstation->update());

    const std::string &bytes = terminal->output.bytes;
    EXPECT_EQ(0u, bytes.find("\x1bRU1;4"));
    const std::size_t upperRow = bytes.find("\x1bRH\x20\x67\x65\x20\x42\x1bRL2A2B?");
    ASSERT_NE(std::string::npos, upperRow);
    EXPECT_NE(std::string::npos, bytes.find("\x1bRH\x20\x63\x65\x20\x42\x1bRL2A9B0", upperRow));
    EXPECT_EQ(std::string::npos, bytes.find("\x1bLP"));
}

TEST_P(TestTek4200CellRuns, matchesTheClippedPanelShadow)
{
    ASSERT_NO_FATAL_FAILURE(open());
    std::unique_ptr<gks::Workstation> panel =
        gks::openTekColorPreservingWithSink(std::make_unique<ScriptedByteSink>(), GetParam());
    ASSERT_NE(nullptr, panel);
    panel->cellArray(array, transform);
    ASSERT_TRUE(panel->update());
    std::array<Gint, 6> panelPixels{};
    ASSERT_TRUE(panel->readPixels({11, 21}, {3, 2}, panelPixels.data(), 3));
    std::array<Gint, 6> runPixels{};

    workstation->cellArray(array, transform);
    ASSERT_TRUE(workstation->update());
    ASSERT_TRUE(workstation->readPixels({11, 21}, {3, 2}, runPixels.data(), 3));

    EXPECT_EQ((std::array<Gint, 6>{2, 15, 15, 9, 0, 0}), panelPixels);
    EXPECT_EQ(panelPixels, runPixels);
}

TEST_P(TestTek4200CellRuns, retainsPanelsInsideAResidentSegment)
{
    ASSERT_NO_FATAL_FAILURE(open());
    Gsegattr attributes{};
    attributes.seg = 11;
    attributes.det = GDETECTABLE;
    attributes.vis = GVISIBLE;
    ASSERT_TRUE(workstation->beginResidentSegment(attributes));

    workstation->cellArray(array, transform);
    ASSERT_TRUE(workstation->endResidentSegment());
    ASSERT_TRUE(workstation->update());

    const std::string &bytes = terminal->output.bytes;
    EXPECT_EQ(std::string::npos, bytes.find("\x1bRL"));
    EXPECT_NE(std::string::npos, bytes.find("\x1bLP"));
}

INSTANTIATE_TEST_SUITE_P(Terminals, TestTek4200CellRuns,
    testing::Values(GWSTYPE_TEK4205, GWSTYPE_TEK4207, GWSTYPE_TEK4208, GWSTYPE_TEK4209));

TEST(TestTekColorState, reselectsColorAfterAnIncompleteWrite)
{
    std::unique_ptr<ScriptedByteSink> sink = std::make_unique<ScriptedByteSink>();
    ScriptedByteSink *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation = gks::openTek4105WithSink(std::move(sink));
    const std::vector<Gpoint> line{{0, 0}, {1, 1}};
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    workstation->polyline(line, transform, GLN_SOLID, 3, 1, nullptr);
    terminal->writes = {{2, true}};
    ASSERT_FALSE(workstation->update());
    terminal->output.bytes.clear();

    workstation->polyline(line, transform, GLN_SOLID, 3, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal->output.bytes.find("\x1bML3"));
}

TEST(TestTekColorState, selectsColorIndependentlyOnTwoOpenTerminals)
{
    std::unique_ptr<ScriptedByteSink> firstSink = std::make_unique<ScriptedByteSink>();
    std::unique_ptr<ScriptedByteSink> secondSink = std::make_unique<ScriptedByteSink>();
    ScriptedByteSink *secondTerminal = secondSink.get();
    std::unique_ptr<gks::Workstation> first = gks::openTek4105WithSink(std::move(firstSink));
    std::unique_ptr<gks::Workstation> second = gks::openTek4105WithSink(std::move(secondSink));
    const std::vector<Gpoint> line{{0, 0}, {1, 1}};
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    first->polyline(line, transform, GLN_SOLID, 3, 1, nullptr);
    ASSERT_TRUE(first->update());
    secondTerminal->output.bytes.clear();

    second->polyline(line, transform, GLN_SOLID, 3, 1, nullptr);
    ASSERT_TRUE(second->update());

    EXPECT_EQ(0u, secondTerminal->output.bytes.find("\x1bML3"));
}

TEST(TestTek4014IncrementalRecovery, leavesIncrementalModeBeforeRestartingAfterAShortWrite)
{
    std::unique_ptr<ScriptedByteSink> sink = std::make_unique<ScriptedByteSink>();
    ScriptedByteSink *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation =
        gks::openTek4014WithSink(std::move(sink), GWSTYPE_TEK4014_ENHANCED);
    ASSERT_NE(nullptr, workstation);
    const Gtran transform{{0, 1, 0, 1}, {0, 128, 0, 128}};
    const std::vector<Gpoint> shortPath{{32.0f / 128, 0.25f}, {36.0f / 128, 0.25f},
        {37.0f / 128, 33.0f / 128}, {38.0f / 128, 34.0f / 128}};
    workstation->polyline(shortPath, transform, GLN_SOLID, 1, 1, nullptr);
    terminal->output.bytes.clear();
    terminal->writes = {{9, true}};
    ASSERT_FALSE(workstation->update());
    ASSERT_NE(std::string::npos, terminal->output.bytes.find("\x1eP"));
    terminal->output.bytes.clear();
    const std::vector<Gpoint> next{{0, 0}, {1, 1}};

    workstation->polyline(next, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0u, terminal->output.bytes.find("\x1f\x1f\x1b\x60\x1d"));
}

class TestTek4014WriteRecovery : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    ScriptedByteSink *sink = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<ScriptedByteSink> stream = std::make_unique<ScriptedByteSink>();
            sink = stream.get();
            return gks::openTek4014WithSink(std::move(stream));
        });
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, "scripted", GWSTYPE_TEK4014));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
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

    Gint drawDiagonal()
    {
        Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
        return gpolyline(numOf(points), points);
    }

    void failMidAddress()
    {
        ASSERT_EQ(GERROR_NONE, drawDiagonal());
        sink->writes = {{3, false}, {0, true}};
    }
};

TEST_F(TestTek4014WriteRecovery, sendsOnlyTheUnwrittenBytesAfterShortWrites)
{
    ASSERT_EQ(GERROR_NONE, drawDiagonal());
    sink->writes = {{2, false}, {1, false}};

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x20\x60\x20\x40\x38\x6b\x38\x4b"}),
        sink->output);
}

TEST_F(TestTek4014WriteRecovery, reportsFailureAfterAnIncompleteAddress)
{
    ASSERT_NO_FATAL_FAILURE(failMidAddress());

    const Gint status = gupdatews(wsId, GPERFORM);

    EXPECT_TRUE(expectError(status, GERROR_IO_ERROR_WHILE_WRITING_WS,
        GFN_UPDATE_WORKSTATION));
}

TEST_F(TestTek4014WriteRecovery, restartsInAlphaModeBeforeDrawingAgain)
{
    ASSERT_NO_FATAL_FAILURE(failMidAddress());
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gupdatews(wsId, GPERFORM));
    sink->output.bytes.clear();
    Gpoint next[]{{1.0f, 1.0f}, {0.0f, 0.0f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(next), next));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1f\x1d\x38\x6b\x38\x4b\x20\x60\x20\x40"}),
        sink->output);
}
} // namespace

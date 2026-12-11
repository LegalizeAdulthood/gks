#include <gks/aed512.h>
#include <gks/character_terminal.h>
#include <gks/regis.h>
#include <gks/tek4115.h>
#include <gks/whizzard.h>
#include <gks/tek4105.h>
#include <gks/tek4107.h>
#include <gks/tek4205.h>
#include <gks/tek4207.h>
#include <gks/tek_color_open.h>
#include <gks/tek_coordinates.h>
#include <gks/tek_parameters.h>

#include <hp_vector_capture.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>
#include <tek_graph_capture.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <string_view>
#include <vector>

namespace
{
struct TerminalPixelReadCase
{
    Gwstype type;
    std::unique_ptr<gks::Workstation> (*open)(std::unique_ptr<gks::TerminalByteSink> sink);
    Gpixelread request;
    std::string_view reply;
    std::vector<Gint> pixels;
};

void PrintTo(const TerminalPixelReadCase &scenario, std::ostream *out)
{
    *out << "workstation " << scenario.type;
}

class TestTerminalPixelRead : public TestGKSOpen,
    public testing::WithParamInterface<TerminalPixelReadCase>
{
protected:
    static constexpr Gint wsId = 19;
    RequestByteStream *terminal = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            return GetParam().open(std::move(sink));
        });
        const Gint status = gopenws(wsId, nullptr, GetParam().type);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        terminal->output.clear();
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    Gint read(Gint *pixels, Gint bytes)
    {
        const Gpixelread &request = GetParam().request;
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        Gescout output{};
        output.extension = pixels;
        return gescape(GESC_DISPLAY_READ_PIXELS, &input, bytes, &output, nullptr);
    }
};

TEST_P(TestTerminalPixelRead, returnsIndicesFromTheDevice)
{
    const TerminalPixelReadCase &scenario = GetParam();
    terminal->reads.emplace_back(scenario.reply);
    std::vector<Gint> pixels(scenario.pixels.size(), -1);

    const Gint status = read(pixels.data(), static_cast<Gint>(pixels.size() * sizeof(Gint)));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(scenario.pixels, pixels);
    EXPECT_TRUE(terminal->reads.empty());
}

TEST_P(TestTerminalPixelRead, reportsUnavailableForWriteOnlyConnections)
{
    terminal->duplex = false;
    Gint pixel = -1;

    const Gint status = read(&pixel, sizeof(pixel));

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, status);
    EXPECT_TRUE(terminal->output.empty());
}

INSTANTIATE_TEST_SUITE_P(NativeTerminals, TestTerminalPixelRead, testing::Values(
    TerminalPixelReadCase{GWSTYPE_AED512,
        [](std::unique_ptr<gks::TerminalByteSink> sink) { return gks::openAed512WithSink(std::move(sink)); },
        {{511, 482}, {1, 1}, GPIXEL_INDEX}, "\xff", {255}},
    TerminalPixelReadCase{GWSTYPE_WHIZZARD1645,
        [](std::unique_ptr<gks::TerminalByteSink> sink) { return gks::openWhizzardWithSink(std::move(sink)); },
        {{1, 2}, {2, 2}, GPIXEL_INDEX}, "BI\r", {0, 1, 1, 0}},
    TerminalPixelReadCase{GWSTYPE_TEK4115_OPTION23,
        [](std::unique_ptr<gks::TerminalByteSink> sink) {
            return gks::openTek4115WithSink(std::move(sink), GWSTYPE_TEK4115_OPTION23, false);
        }, {{10, 21}, {2, 2}, GPIXEL_INDEX}, "\x1bRL1l9\x1bRL2P2P0\x1e", {201, 201, 2, 0}}),
    [](const testing::TestParamInfo<TerminalPixelReadCase> &info)
    {
        switch (info.param.type)
        {
        case GWSTYPE_AED512: return "Aed512";
        case GWSTYPE_WHIZZARD1645: return "Whizzard";
        default: return "Tek4115";
        }
    });

struct RegisCaptureCase
{
    Gwstype type;
    std::unique_ptr<gks::Workstation> (*open)(std::unique_ptr<gks::TerminalByteSink> sink);
    Gint height;
    Gpixelformat format;
    std::string_view reply;
    std::vector<Gint> expected;
};

void PrintTo(const RegisCaptureCase &scenario, std::ostream *out)
{
    *out << "workstation " << scenario.type;
}

class TestRegisCapture : public TestGKSOpen,
    public testing::WithParamInterface<RegisCaptureCase>
{
protected:
    static constexpr Gint wsId = 19;
    RequestByteStream *terminal = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            return GetParam().open(std::move(sink));
        });
        const Gint status = gopenws(wsId, nullptr, GetParam().type);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        terminal->output.clear();
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    Gint read(const Gpixelread &request, Gint *pixels)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        Gescout output{};
        output.extension = pixels;
        return gescape(GESC_DISPLAY_READ_PIXELS, &input,
            request.dimensions.x * request.dimensions.y * sizeof(Gint), &output, nullptr);
    }

    Gpixelread region() const
    {
        return {{4, GetParam().height - 2}, {2, 2}, GetParam().format};
    }
};

TEST_P(TestRegisCapture, returnsTheRequestedPixelsInRasterOrder)
{
    const RegisCaptureCase &scenario = GetParam();
    terminal->reads.emplace_back(scenario.reply);
    std::vector<Gint> pixels(4, -1);

    const Gint status = read(region(), pixels.data());

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(scenario.expected, pixels);
}

TEST_P(TestRegisCapture, restoresTheHardcopyRouteAfterATruncatedFrame)
{
    terminal->reads = {"\x1bP1q@"};
    std::vector<Gint> pixels(4, -1);

    const Gint status = read(region(), pixels.data());

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b[?0i"}), (terminal_test::TerminalBytes{
        terminal->output.substr(terminal->output.size() >= 5 ? terminal->output.size() - 5 : 0)}));
}

TEST_P(TestRegisCapture, acceptsAFrameSplitAcrossTransportReads)
{
    const RegisCaptureCase &scenario = GetParam();
    for (const char byte : scenario.reply)
    {
        terminal->reads.emplace_back(1, byte);
    }
    std::vector<Gint> pixels(4, -1);

    const Gint status = read(region(), pixels.data());

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(scenario.expected, pixels);
}

TEST_P(TestRegisCapture, acceptsTheNextCaptureAfterCancellation)
{
    terminal->reads = {"\x1bP1q@\x18", std::string(GetParam().reply)};
    std::vector<Gint> pixels(4, -1);
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, read(region(), pixels.data()));

    const Gint status = read(region(), pixels.data());

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GetParam().expected, pixels);
}

TEST_P(TestRegisCapture, leavesTheDestinationUnchangedOnAMalformedPayload)
{
    terminal->reads = {"\x1bP1q!2147483647~\x1b\\"};
    std::vector<Gint> pixels(4, -1);

    const Gint status = read(region(), pixels.data());

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
    EXPECT_EQ(std::vector<Gint>(4, -1), pixels);
}

TEST_P(TestRegisCapture, preservesAKeyReceivedBeforeTheHardcopyFrame)
{
    terminal->reads = {"K" + std::string(GetParam().reply), "\r"};
    std::vector<Gint> pixels(4, -1);
    ASSERT_EQ(GERROR_NONE, read(region(), pixels.data()));
    Gistat response = GNONE;
    char value[8]{};

    const Gint status = greqstring(wsId, 1, value, sizeof(value), &response);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, response);
    EXPECT_STREQ("K", value);
}

TEST_P(TestRegisCapture, addressesTheExactRegionInTheTerminalCoordinateSystem)
{
    terminal->reads = {std::string(GetParam().reply)};
    std::vector<Gint> pixels(4, -1);

    const Gint status = read(region(), pixels.data());

    ASSERT_EQ(GERROR_NONE, status);
    const std::string_view request = GetParam().height == 240
        ? "S(H[4,2][5,5])" : "S(H[4,1][5,2])";
    const std::size_t hostRoute = terminal->output.find("\x1b[?2i");
    const std::size_t command = terminal->output.find(request);
    const std::size_t printerRoute = terminal->output.rfind("\x1b[?0i");
    ASSERT_NE(std::string::npos, printerRoute);
    EXPECT_LT(hostRoute, command);
    EXPECT_LT(command, printerRoute);
}

TEST_P(TestRegisCapture, readsTheEntireDeviceRaster)
{
    Gdspsize display{};
    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GetParam().type, &display));
    const Gipoint size = display.raster;
    const Gpixelformat format = GetParam().format;
    const Gpixelread request{{0, size.y - 1}, size, format};
    const bool decwriter = GetParam().type == GWSTYPE_VT125;
    std::string reply = "\x1bP1q";
    if (size.y == 480)
    {
        reply = "\x1bP0;1;6q\"1;1;" + std::to_string(size.x) + ";480";
    }
    if (format == GPIXEL_RGB)
    {
        reply += "#1;2;100;0;0";
    }
    for (Gint row = 0; row < size.y; row += 6)
    {
        if (row > 0)
        {
            reply += decwriter ? "\x1b\\\x1bK\x1bP1q" : "-";
        }
        reply += "!" + std::to_string(size.x) + "~";
    }
    reply += "\x1b\\";
    terminal->reads = {std::move(reply)};
    std::vector<Gint> pixels(static_cast<std::size_t>(size.x) * size.y, -1);

    const Gint status = read(request, pixels.data());

    ASSERT_EQ(GERROR_NONE, status);
    const Gint expected = format == GPIXEL_RGB ? 0xff0000 : 1;
    EXPECT_TRUE(std::all_of(pixels.begin(), pixels.end(),
        [expected](Gint pixel) { return pixel == expected; }));
}

TEST_P(TestRegisCapture, removesThePrinterLeftMarginFromTheSamples)
{
    const Gpixelformat format = GetParam().format;
    const bool level2 = GetParam().height == 480;
    std::string reply = level2 ? "\x1bP0;1;6q\"1;1;52;2" : "\x1bP1q";
    if (format == GPIXEL_RGB)
    {
        reply += "#1;2;100;0;0";
    }
    reply += "!50?@A\x1b\\";
    terminal->reads = {std::move(reply)};
    std::vector<Gint> pixels(4, -1);

    const Gint status = read(region(), pixels.data());

    ASSERT_EQ(GERROR_NONE, status);
    const Gint ink = format == GPIXEL_RGB ? 0xff0000 : 1;
    EXPECT_EQ((std::vector<Gint>{ink, 0, 0, ink}), pixels);
}

INSTANTIATE_TEST_SUITE_P(DecRegis, TestRegisCapture, testing::Values(
    RegisCaptureCase{GWSTYPE_VT125, gks::openVT125WithSink,
        gks::vt125Height, GPIXEL_MASK, "\x1bP1q@A\x1b\\", {1, 0, 0, 1}},
    RegisCaptureCase{GWSTYPE_VT240, gks::openVT240WithSink,
        gks::vt240Height, GPIXEL_MASK, "\x1bP1q@A\x1b\\", {1, 0, 0, 1}},
    RegisCaptureCase{GWSTYPE_VT241, gks::openVT241WithSink,
        gks::vt240Height, GPIXEL_RGB, "\x1bP1q#1;2;100;0;0@?#2;2;0;100;0$?A\x1b\\",
        {0xff0000, 0, 0, 0x00ff00}},
    RegisCaptureCase{GWSTYPE_VT330, gks::openVT330WithSink,
        gks::vt330Height, GPIXEL_MASK, "\x1b\\\n\x1b[2 I\x90" "0;1;6q\"1;1;2;2@A\x9c", {1, 0, 0, 1}},
    RegisCaptureCase{GWSTYPE_VT340, gks::openVT340WithSink,
        gks::vt330Height, GPIXEL_RGB, "\x90" "0;1;6q\"1;1;2;2#1;2;100;0;0@?#2;2;0;100;0$?A\x9c",
        {0xff0000, 0, 0, 0x00ff00}}),
    [](const testing::TestParamInfo<RegisCaptureCase> &info)
    {
        switch (info.param.type)
        {
        case GWSTYPE_VT125: return "Vt125";
        case GWSTYPE_VT240: return "Vt240";
        case GWSTYPE_VT241: return "Vt241";
        case GWSTYPE_VT330: return "Vt330";
        default: return "Vt340";
        }
    });

class TestVt125IndexedCapture : public TestRegisCapture {};

TEST_P(TestVt125IndexedCapture, combinesTwoThresholdCapturesInRasterOrder)
{
    terminal->reads = {"\x1bP1q@A\x1b\\", "\x1bP1qB?\x1b\\"};
    std::vector<Gint> pixels(4, -1);

    ASSERT_EQ(GERROR_NONE, read(region(), pixels.data()));

    EXPECT_EQ((std::vector<Gint>{3, 0, 2, 1}), pixels);
}

TEST_P(TestVt125IndexedCapture, programsEachThresholdWithoutChangingStoredIndices)
{
    terminal->reads = {"\x1bP1q@A\x1b\\", "\x1bP1qB?\x1b\\"};
    std::vector<Gint> pixels(4, -1);

    ASSERT_EQ(GERROR_NONE, read(region(), pixels.data()));

    const std::size_t low = terminal->output.find("S(M0(L0)1(L100)2(L0)3(L100))S(H");
    const std::size_t high = terminal->output.find("S(M0(L0)1(L0)2(L100)3(L100))S(H");
    ASSERT_NE(std::string::npos, high);
    EXPECT_LT(low, high);
}

TEST_P(TestVt125IndexedCapture, restoresThePaletteAfterASecondCaptureFails)
{
    terminal->reads = {"\x1bP1q@A\x1b\\", "\x1bP1q"};
    std::vector<Gint> pixels(4, -1);

    const Gint status = read(region(), pixels.data());

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
    EXPECT_NE(std::string::npos, terminal->output.find(
        "\x1bP1pS(M0(L0))S(M1(L75))S(M2(L25))S(M3(L50))\x1b\\\x1b[?0i"));
}

TEST_P(TestVt125IndexedCapture, leavesTheCallerBufferAloneOnAnIncompleteCapture)
{
    terminal->reads = {"\x1bP1q@A\x1b\\", "\x1bP1q"};
    std::vector<Gint> pixels(4, -1);

    const Gint status = read(region(), pixels.data());

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
    EXPECT_EQ(std::vector<Gint>(4, -1), pixels);
}

INSTANTIATE_TEST_SUITE_P(Vt125, TestVt125IndexedCapture, testing::Values(
    RegisCaptureCase{GWSTYPE_VT125, gks::openVT125WithSink, gks::vt125Height,
        GPIXEL_INDEX, "", {}}));

TEST(Tek4110Encoding, writesTheSameFullAddressAsTheOriginalTekProtocol)
{
    std::string output;

    gks::appendTekCoordinate(53, 1000, true, false, output);

    EXPECT_EQ((terminal_test::TerminalBytes{"'az M"}), (terminal_test::TerminalBytes{output}));
}

TEST(Tek4110Encoding, packsTheSignAfterTheMagnitudeGroups)
{
    std::string output;

    gks::appendTekInteger(-1025, output);

    EXPECT_EQ((terminal_test::TerminalBytes{"A@!"}), (terminal_test::TerminalBytes{output}));
}

TEST(Tek4110Encoding, prefixesStringsWithThePackedByteCount)
{
    std::string output;

    gks::appendTekString("abcdefghijklmnop", output);

    EXPECT_EQ((terminal_test::TerminalBytes{"A0abcdefghijklmnop"}),
        (terminal_test::TerminalBytes{output}));
}

TEST(Tek4110Encoding, keepsPackedCommandBytesTogetherAcrossShortWrites)
{
    class ShortWriter : public gks::TerminalByteSink
    {
    public:
        std::string received;

        gks::TerminalWriteResult writeSome(std::string_view bytes) override
        {
            const std::size_t count = std::min<std::size_t>(bytes.size(), 2);
            received.append(bytes.substr(0, count));
            return {count, false};
        }
    } sink;
    std::string command = "\x1bLT";
    gks::appendTekString("ABC", command);

    ASSERT_TRUE(gks::writeTerminalBytes(sink, command));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bLT3ABC"}),
        (terminal_test::TerminalBytes{sink.received}));
}

class TestTek4115 : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTek4115() : TestTerminalCapture(GetParam()) {}
};

TEST_P(TestTek4115, reportsItsPhysicalRaster)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GetParam(), &size));

    EXPECT_EQ(1280, size.raster.x);
    EXPECT_EQ(1024, size.raster.y);
}

TEST_P(TestTek4115, reportsTheGraphicsSurfaceColorCapacity)
{
    Gcofac facilities{};
    Gint predefined = 0;

    ASSERT_EQ(GERROR_NONE, ginqcolorfacil(GetParam(), 0, &predefined, &facilities));

    const Gint expected = GetParam() == GWSTYPE_TEK4115 ? 16
        : GetParam() == GWSTYPE_TEK4115_OPTION22 ? 64 : 256;
    EXPECT_EQ(expected, facilities.colors);
}

TEST_P(TestTek4115, keepsAllInstalledPlanesOnTheGraphicsSurface)
{
    const std::string output = readOutput().bytes;
    const std::string_view expected = GetParam() == GWSTYPE_TEK4115 ? "\x1bRD14\x1bLS1"
        : GetParam() == GWSTYPE_TEK4115_OPTION22 ? "\x1bRD16\x1bLS1" : "\x1bRD18\x1bLS1";

    const std::size_t at = output.find("\x1bRD");

    ASSERT_NE(std::string::npos, at);
    EXPECT_EQ((terminal_test::TerminalBytes{std::string{expected}}),
        (terminal_test::TerminalBytes{output.substr(at, expected.size())}));
}

TEST_P(TestTek4115, configuresTheIndependentDialogOverlay)
{
    const std::string output = readOutput().bytes;

    EXPECT_NE(std::string::npos, output.find("\x1bLS1\x1bLI100\x1bLM0"));
}

TEST_P(TestTek4115, usesSetWritingModeOnTheActiveView)
{
    const std::string output = readOutput().bytes;

    EXPECT_NE(std::string::npos, output.find("\x1bTM411\x1bRC1\x1bSM\"1"));
}

TEST_P(TestTek4115, reportsThePredefinedColorForItsHighestIndex)
{
    const Gint index = GetParam() == GWSTYPE_TEK4115 ? 15
        : GetParam() == GWSTYPE_TEK4115_OPTION22 ? 63 : 255;
    Gcobundl color{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, index, GREALIZED, &color));

    const Gcobundl expected = index == 15 ? Gcobundl{171.f, 171.f, 171.f}
        : index == 63 ? Gcobundl{255.f, 128.f, 102.f} : Gcobundl{33.f, 23.f, 0.f};
    EXPECT_FLOAT_EQ(expected.red / 255, color.red);
    EXPECT_FLOAT_EQ(expected.green / 255, color.green);
    EXPECT_FLOAT_EQ(expected.blue / 255, color.blue);
}

TEST_P(TestTek4115, reportsRealizedMachineRgb)
{
    Gcobundl requested{0.5f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    Gcobundl color{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &color));

    EXPECT_FLOAT_EQ(128.f / 255, color.red);
    EXPECT_FLOAT_EQ(64.f / 255, color.green);
    EXPECT_FLOAT_EQ(191.f / 255, color.blue);
}

TEST_P(TestTek4115, writesMachineRgbToTheActiveColorMap)
{
    Gcobundl requested{0.5f, 0.25f, 0.75f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bTG142H0D0K?"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestTek4115,
    testing::Values(GWSTYPE_TEK4115, GWSTYPE_TEK4115_OPTION22, GWSTYPE_TEK4115_OPTION23));

TEST(Tek4115Coordinates, encodesSigned32BitCoordinateLimits)
{
    std::string output;

    gks::appendTek4115Coordinate({-2147483647 - 1, 2147483647}, output);

    const terminal_test::TerminalBytes expected{"H@@@@ G\x1b?\x1b?\x1b?\x1b??"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{output}));
}

class TestTek4115Coordinates : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<bool>
{
protected:
    TestTek4115Coordinates() : TestTerminalCapture(GWSTYPE_TEK4115, false,
        GetParam() ? "tek32:" : "") {}
};

TEST_P(TestTek4115Coordinates, selectsTheParserModeForEachOpen)
{
    const std::string output = readOutput().bytes;
    const std::string_view expected = GetParam() ? "\x1bUX16" : "\x1bUX03";

    EXPECT_NE(std::string::npos, output.find(expected));
}

TEST_P(TestTek4115Coordinates, mapsTheNormalizedScreenToTheRasterWindow)
{
    const std::string output = readOutput().bytes;
    const std::string_view expected = GetParam()
        ? "\x1bRV00C\x1b??CL<\x1bRW00AO?\x1b??"
        : "\x1bRV\x20\x60\x60\x20\x40\x39\x63\x73\x3f\x5f"
          "\x1bRW\x20\x60\x60\x20\x40\x27\x6f\x1b?\x29\x5f";

    const std::size_t viewport = output.find("\x1bRV");

    ASSERT_NE(std::string::npos, viewport);
    EXPECT_EQ((terminal_test::TerminalBytes{std::string{expected}}),
        (terminal_test::TerminalBytes{output.substr(viewport, expected.size())}));
}

TEST_P(TestTek4115Coordinates, clipsTheVectorBeforePackingItsCoordinates)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit clip{0.25f, 0.75f, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    Gpoint points[]{{0, 0.5f}, {1, 0.5f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(before);
    const std::size_t move = output.find(GetParam() ? "\x1d" : "\x1bLF");
    const terminal_test::TerminalBytes expected{GetParam()
        ? "\x1d" "P0`0_?0\x1f"
        : "\x1bLF\x24\x60\x60\x22\x40\x1bLG\x24\x63\x60\x25\x5f"};
    ASSERT_NE(std::string::npos, move);
    EXPECT_EQ(expected, terminal_test::expandTekNativeVectors(output.substr(move)));
}

TEST_P(TestTek4115Coordinates, clearsTheActiveViewWithoutChangingCoordinateMode)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b\x0c"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4115Coordinates, reusesTheCurrentLineAttributes)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));
    Gpoint points[]{{0, 0.5f}, {1, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, output.find(GetParam() ? "\x1d" : "\x1bLF"));
    EXPECT_EQ(std::string::npos, output.find("\x1bML"));
    EXPECT_EQ(std::string::npos, output.find("\x1bMV"));
    EXPECT_EQ(std::string::npos, output.find("\x1bMW"));
}

INSTANTIATE_TEST_SUITE_P(Modes, TestTek4115Coordinates, testing::Bool());

class TestTek4115PreservedPalette : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4115PreservedPalette() : TestTerminalCapture(GWSTYPE_TEK4115, true) {}
};

TEST_F(TestTek4115PreservedPalette, changesOnlyTheColorCoordinateSystemBeforeUpdatingTheMap)
{
    Gcobundl blue{0, 0, 1};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &blue));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bTM400\x1bTB00O?"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestTek4116 : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4116() : TestTerminalCapture(GWSTYPE_TEK4116) {}
};

TEST_F(TestTek4116, reportsItsVisibleAddressRange)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4116, &size));

    EXPECT_EQ(4096, size.raster.x);
    EXPECT_EQ(3120, size.raster.y);
}

TEST_F(TestTek4116, reportsAVectorDisplay)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4116, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestTek4116Drawing : public TestTek4116
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4116::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

TEST_F(TestTek4116Drawing, hidesTheRefreshedDialogWhenDrawingInStorageMode)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b%!0\x1bLV0\x1bKA0\x1bSM\"1\x1bMW0\x1bMV0"}),
        startup);
}

TEST_F(TestTek4116Drawing, mapsTheUpperEdgeToTheVisibleTwelveBitCoordinates)
{
    constexpr Gfloat top = 3119.0f / 4095;
    Glimit window{0, 1, 0, top};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Gpoint points[]{{0, top}, {1, top}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{
        "\x1bLF\x38\x6c\x6b\x20\x40\x1bLG\x38\x6f\x6b\x3f\x5f"};
    EXPECT_EQ(expected, terminal_test::expandTekNativeVectors(readOutput().bytes.substr(before)));
}

TEST_F(TestTek4116Drawing, drawsNativeGraphtextInStorageMode)
{
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(60.0f / 3119));
    Gpoint origin{100.0f / 3119, 120.0f / 3119};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&origin, "a"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{
        "\x1bMQ2\x1bMF0\x1bMR00\x1bMCB8C<A0\x1bLF\x20\x60\x7e\x20\x59\x1bLT1a"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4116Drawing, fillsWithStoredVectors)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint points[]{{0, 0}, {0.01f, 0}, {0.01f, 0.01f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("\x1bLG"));
    EXPECT_EQ(std::string::npos, output.find("\x1bLP"));
}

TEST_F(TestTek4116Drawing, reportsTheExtentOfTheNativeGraphtext)
{
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(60.0f / 3119));
    Gpoint origin{100.0f / 3119, 120.0f / 3119};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &origin, "a", &extent));

    EXPECT_FLOAT_EQ(140.0f / 3119, extent.corner_3.x);
    EXPECT_FLOAT_EQ(180.0f / 3119, extent.corner_3.y);
}

TEST_F(TestTek4116Drawing, reportsThatStorageVectorsHaveNoPixelReadback)
{
    const Gpoint point{0.5f, 0.5f};
    Gint index = -1;

    const Gint status = ginqpixel(wsId, &point, &index);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, status);
}

class TestTek4116LargeSegment : public TestTek4116Drawing
{
protected:
    static constexpr Gint segment = 410;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4116Drawing::SetUp());
        ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
        std::vector<Gpoint> path(1600, {0.25f, 0.25f});
        for (std::size_t i = 1; i < path.size(); i += 2)
        {
            path[i] = {0.75f, 0.75f};
        }
        ASSERT_EQ(GERROR_NONE, gpolyline(static_cast<Gint>(path.size()), path.data()));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_F(TestTek4116LargeSegment, drawsInStorageWhenTheRefreshBudgetIsUnavailable)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("\x1bLG"));
    EXPECT_EQ(std::string::npos, output.find("\x1bSO"));
    EXPECT_EQ(std::string::npos, output.find("\x1bSM\"2"));
}

TEST_F(TestTek4116LargeSegment, erasesAndReplaysStoredGraphicsWhenTheSegmentMoves)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Gfloat translate[2][3]{{1, 0, 0.0625f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, translate));

    const std::string output = readOutput().bytes.substr(before);
    const std::size_t page = output.find("\x1b\x0c");
    ASSERT_NE(std::string::npos, page);
    EXPECT_NE(std::string::npos, output.find("\x1bLG", page));
}

class TestTek4116Preserve : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4116Preserve() : TestTerminalCapture(GWSTYPE_TEK4116, true) {}
};

TEST_F(TestTek4116Preserve, opensWithoutErasingOrChangingTheInheritedPicture)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b%!0"}), startup);
}

class TestTek4114 : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4114() : TestTerminalCapture(GWSTYPE_TEK4114) {}
};

TEST_F(TestTek4114, reportsTheGuaranteedVisibleAddressRange)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4114, &size));

    EXPECT_EQ(4096, size.raster.x);
    EXPECT_EQ(3128, size.raster.y);
}

TEST_F(TestTek4114, reportsAVectorDisplay)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4114, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestTek4114, doesNotAdvertisePixelReadback)
{
    const Gpoint point{0.5f, 0.5f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &point, &color);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, status);
}

TEST_F(TestTek4114, describesBothBeamWidths)
{
    Glnfac facilities{};
    Gint types = 0;

    ASSERT_EQ(GERROR_NONE, ginqlinefacil(GWSTYPE_TEK4114, 0, &types, &facilities));

    EXPECT_EQ(2, facilities.widths);
}

TEST_F(TestTek4114, reportsTheFixedForegroundForARequestedColorMix)
{
    Gcobundl requested{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &requested));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 1, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(1.0f, realized.red);
    EXPECT_FLOAT_EQ(1.0f, realized.green);
    EXPECT_FLOAT_EQ(1.0f, realized.blue);
}

class TestTek4114Drawing : public TestTek4114
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4114::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void drawLine()
    {
        Gpoint point[]{{0, 0}, {1, 1}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, point));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    void drawLabel(const char *text)
    {
        ASSERT_EQ(GERROR_NONE, gsetcharheight(60.0f / 3127));
        Gtxfp font{1, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        Gpoint origin{100.0f / 3127, 120.0f / 3127};
        ASSERT_EQ(GERROR_NONE, gtext(&origin, text));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_F(TestTek4114, selectsTheStoredBeamForOrdinaryDrawing)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_NE(std::string::npos, startup.bytes.find("\x1bSM\"1"));
}

TEST_F(TestTek4114Drawing, drawsTheDocumentedWideDashedVector)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawLine());

    const terminal_test::TerminalBytes expected{
        "\x1bMW1\x1bMV4\x1bLF\x20\x60\x60\x20\x40\x1bLG\x38\x6f\x6d\x38\x4d"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4114Drawing, keepsTheActiveBeamWidthAndLineStyle)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawLine());

    const terminal_test::TerminalBytes expected{
        "\x1bLF\x20\x60\x60\x20\x40\x1bLG\x38\x6f\x6d\x38\x4d"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4114Drawing, skipsLinesInTheBackgroundColor)
{
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(0));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawLine());

    EXPECT_EQ(before, readOutput().bytes.size());
}

TEST_F(TestTek4114Drawing, selectsAndDrawsANativeMarker)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    Gpoint point{100.0f / 3127, 120.0f / 3127};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{"\x1bMM2\x1bLH\x20\x60\x7e\x20\x59"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4114Drawing, drawsNativeAsciiGraphtextAtTheRequestedSize)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawLabel("a"));

    const terminal_test::TerminalBytes expected{
        "\x1bMQ2\x1bMF0\x1bMR00\x1bMCB8C<A0"
        "\x1bLF\x20\x60\x7e\x20\x59\x1bLT1a"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4114Drawing, rotatesNativeGraphtextAtANonCardinalAngle)
{
    Gpoint up{-1, 1};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawLabel("A"));

    const terminal_test::TerminalBytes expected{
        "\x1bMQ2\x1bMF0\x1bMRB=0\x1bMCB8C<A0"
        "\x1bLF\x20\x60\x7e\x20\x59\x1bLT1A"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4114Drawing, usesTheSharedStrokeRendererForCustomTextSpacing)
{
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.1f));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawLabel("Ab"));

    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
    EXPECT_EQ(std::string::npos, added.find("\x1bLT"));
}

TEST_F(TestTek4114Drawing, fillsAnAreaWithForegroundVectors)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint points[]{{0, 0}, {0.01f, 0}, {0.01f, 0.01f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
    EXPECT_EQ(std::string::npos, added.find("\x1bLP"));
}

TEST_F(TestTek4114Drawing, drawsIndexedCellsAsStoredScanlines)
{
    Grect rectangle{{1.25f / 3127, 3.25f / 3127}, {4.25f / 3127, 2.25f / 3127}};
    Gidim dimensions{1, 1};
    Gint index = 1;
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &index));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{
        "\x1bLF\x20\x6e\x60\x20\x40\x1bLG\x20\x6c\x60\x20\x41"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4114Drawing, replaysOnTheHostWhenTheCombinedRefreshPictureExceedsTheBudget)
{
    std::vector<Gpoint> points(640, {0.25f, 0.25f});
    for (std::size_t vertex = 1; vertex < points.size(); vertex += 2)
    {
        points[vertex] = {0.5f, 0.5f};
    }
    for (const Gint id : {1, 2})
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(id));
        ASSERT_EQ(GERROR_NONE, gpolyline(static_cast<Gint>(points.size()), points.data()));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string output = readOutput().bytes.substr(before);
    const std::size_t page = output.rfind("\x1b\x0c");
    ASSERT_NE(std::string::npos, page);
    EXPECT_EQ(std::string::npos, output.find("\x1bSO", page));
    EXPECT_NE(std::string::npos, output.find("\x1bLG", page));
}

class TestTek4114Preserve : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4114Preserve() : TestTerminalCapture(GWSTYPE_TEK4114, true) {}
};

TEST_F(TestTek4114Preserve, entersTekModeWithoutErasingStoredGraphics)
{
    const terminal_test::TerminalBytes output = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b%!0"}), output);
}

TEST_F(TestTek4114Drawing, resendsWideBeamSelectionAfterPage)
{
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    ASSERT_NO_FATAL_FAILURE(drawLine());

    const terminal_test::TerminalBytes expected{
        "\x1b\x0c\x1bMW1\x1bLF\x20\x60\x60\x20\x40\x1bLG\x38\x6f\x6d\x38\x4d"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestTek4113 : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTek4113() : TestTerminalCapture(GetParam()) {}
};

TEST_P(TestTek4113, mapsTheNormalizedViewportToItsPhysicalRasterWindow)
{
    const std::string output = readOutput().bytes;

    const std::size_t viewport = output.find("\x1bRV");

    const terminal_test::TerminalBytes expected{
        "\x1bRV\x20\x60\x60\x20\x40\x37\x6f\x1b?\x3f\x5f"
        "\x1bRW\x20\x60\x60\x20\x40\x23\x6f\x77\x24\x5f"};
    ASSERT_NE(std::string::npos, viewport);
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{output.substr(viewport, expected.bytes.size())}));
}

TEST_P(TestTek4113, reservesADialogPlaneWithinTheInstalledPlaneCount)
{
    const std::string startup = readOutput().bytes;
    const std::string_view expected = GetParam() == GWSTYPE_TEK4113
        ? "\x1bRD221\x1bLS2\x1bRN42112" : "\x1bRD231\x1bLS2\x1bRN42112";

    const std::size_t at = startup.find("\x1bRD");

    ASSERT_NE(std::string::npos, at);
    EXPECT_EQ((terminal_test::TerminalBytes{std::string{expected}}),
        (terminal_test::TerminalBytes{startup.substr(at, expected.size())}));
}

TEST_P(TestTek4113, reportsTheColorIndicesOnTheGraphicsSurface)
{
    Gcofac facilities{};
    Gint predefined = 0;

    ASSERT_EQ(GERROR_NONE, ginqcolorfacil(GetParam(), 0, &predefined, &facilities));

    EXPECT_EQ(GetParam() == GWSTYPE_TEK4113 ? 4 : 8, facilities.colors);
}

TEST_P(TestTek4113, reportsThePhysicalRasterSize)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GetParam(), &size));

    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_P(TestTek4113, advertisesInputAndOutput)
{
    Gwscat category = GOUTPUT;

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GetParam(), &category));

    EXPECT_EQ(GOUTIN, category);
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestTek4113,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

class TestTek4113Drawing : public TestTek4113
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4113::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void drawDashedLine()
    {
        Gpoint points[]{{0, 0}, {1, 1}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    void drawString(const char *text)
    {
        ASSERT_EQ(GERROR_NONE, gsetcharheight(9.0f / 479));
        Gtxfp font{1, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        Gpoint origin{120.0f / 479, 120.0f / 479};
        ASSERT_EQ(GERROR_NONE, gtext(&origin, text));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_P(TestTek4113Drawing, writesTheQuantizedRgbMixOnTheGraphicsSurface)
{
    Gcobundl color{0.5f, 0.25f, 0.75f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bTG142C5A;D9"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4113Drawing, changesTheBackgroundForColorIndexZero)
{
    Gcobundl color{0, 0, 1};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bTB00F4"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4113Drawing, reportsUnquantizedRequestedColor)
{
    Gcobundl color{0.5f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &color));
    Gcobundl requested{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GSET, &requested));

    EXPECT_FLOAT_EQ(color.red, requested.red);
    EXPECT_FLOAT_EQ(color.green, requested.green);
    EXPECT_FLOAT_EQ(color.blue, requested.blue);
}

TEST_P(TestTek4113Drawing, reportsRealizedColorInSixteenPrimaryLevels)
{
    Gcobundl color{0.5f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &color));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(8.0f / 15, realized.red);
    EXPECT_FLOAT_EQ(4.0f / 15, realized.green);
    EXPECT_FLOAT_EQ(11.0f / 15, realized.blue);
}

TEST_P(TestTek4113Drawing, reusesTheCurrentHardwareColorMix)
{
    Gcobundl first{0.5f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &first));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t before = readOutput().bytes.size();
    Gcobundl second{0.51f, 0.27f, 0.74f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &second));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(before, readOutput().bytes.size());
}

TEST_P(TestTek4113Drawing, reusesTheLineAttributesAcrossUpdates)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(drawDashedLine());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawDashedLine());

    const terminal_test::TerminalBytes expected{
        "\x1bLF\x20\x60\x60\x20\x40\x1bLG\x23\x6f\x77\x23\x57"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4113Drawing, drawsAColoredDashUsingNativeVectors)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawDashedLine());

    const terminal_test::TerminalBytes expected{
        "\x1bMV4\x1bML2\x1bLF\x20\x60\x60\x20\x40\x1bLG\x23\x6f\x77\x23\x57"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4113Drawing, drawsTheColoredNativeMarkerInOverstrikeMode)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(2));
    Gpoint point{0.25f, 0.25f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{"\x1bMG1\x1bML2\x1bMM2\x1bLH\x20\x60\x7e\x20\x5e"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4113Drawing, drawsSizedColoredGraphtext)
{
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(2));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawString("A"));

    const terminal_test::TerminalBytes expected{
        "\x1bMQ2\x1bMF0\x1bMN0\x1bMR00\x1bMC791\x1bMT2"
        "\x1bLF\x20\x60\x7e\x20\x5e\x1bLT1A"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4113Drawing, drawsLowercaseInTheBuiltinAsciiFont)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawString("a"));

    const terminal_test::TerminalBytes expected{
        "\x1bMQ2\x1bMF0\x1bMN0\x1bMR00\x1bMC791\x1bMT1"
        "\x1bLF\x20\x60\x7e\x20\x5e\x1bLT1a"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4113Drawing, usesVectorsForUnsupportedCharacterSpacing)
{
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.05f));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawString("A"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("\x1bLT"));
    EXPECT_NE(std::string::npos, output.find("\x1bLG"));
}

TEST_P(TestTek4113Drawing, fillsWithTheRequestedIndexUsingANativePanel)
{
    const Gint color = GetParam() == GWSTYPE_TEK4113 ? 3 : 7;
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(color));
    Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string_view expected = color == 3
        ? "\x1bMS013\x1bML3\x1bMP#\x1bLP" : "\x1bMS013\x1bML7\x1bMP'\x1bLP";
    EXPECT_EQ(0u, readOutput().bytes.substr(before).find(expected));
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestTek4113Drawing,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

class TestTek4113ColorPreserve : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTek4113ColorPreserve() : TestTerminalCapture(GetParam(), true) {}
};

TEST_P(TestTek4113ColorPreserve, selectsRgbWithoutChangingTheInheritedOverlayOrDisplayMode)
{
    Gcobundl red{1, 0, 0};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &red));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bTM100\x1bTG142F400"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestTek4113ColorPreserve,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

class TestTek4113Cells : public TestTek4113Drawing
{
protected:
    const Gint highestColor = GetParam() == GWSTYPE_TEK4113 ? 3 : 7;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4113Drawing::SetUp());
        Glimit clip{11.5f / 479, 13.5f / 479, 19.5f / 479, 21.5f / 479};
        ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
        ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
        ASSERT_EQ(GERROR_NONE, gselntran(1));
        ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    }

    void drawCells()
    {
        Grect rectangle{{10.25f / 479, 22.25f / 479}, {14.25f / 479, 18.25f / 479}};
        Gidim dimensions{2, 2};
        Gint colors[]{highestColor, 1, 2, 0};
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_P(TestTek4113Cells, writesClippedRasterCellsInRowOrder)
{
    const std::size_t before = readOutput().bytes.size();
    const std::string operations = highestColor == 3 ? "\x1bRU1;2" : "\x1bRU1;3";
    const char firstColor = static_cast<char>('0' + highestColor);

    ASSERT_NO_FATAL_FAILURE(drawCells());

    const terminal_test::TerminalBytes expected{operations
        + "\x1bRR\x20\x64\x65\x20\x43\x20\x64\x65\x20\x43" + firstColor
        + "\x1bRR\x20\x65\x65\x20\x43\x20\x65\x65\x20\x43" "1"
        "\x1bRR\x20\x60\x65\x20\x43\x20\x60\x65\x20\x43" "2"
        "\x1bRR\x20\x61\x65\x20\x43\x20\x61\x65\x20\x43" "0"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4113Cells, readsTheKnownColorIndicesFromTheRasterShadow)
{
    ASSERT_NO_FATAL_FAILURE(drawCells());
    const Gpoint upperLeft{12.0f / 479, 21.0f / 479};
    const Gipoint dimensions{2, 2};
    std::array<Gint, 4> colors{-1, -1, -1, -1};
    Gpxarray pixels{GABSENT, colors.data()};

    ASSERT_EQ(GERROR_NONE, ginqpixelarray(wsId, &upperLeft, &dimensions, colors.size(), &pixels));

    EXPECT_EQ((std::array<Gint, 4>{highestColor, 1, 2, 0}), colors);
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestTek4113Cells,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

class TestTek4112 : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4112() : TestTerminalCapture(GWSTYPE_TEK4112) {}
};

TEST_F(TestTek4112, setsThePhysicalRasterWindowInsideTheNormalizedViewport)
{
    const terminal_test::TerminalBytes expected{
        "\x1bRV\x20\x60\x60\x20\x40\x37\x6f\x1b?\x3f\x5f"
        "\x1bRW\x20\x60\x60\x20\x40\x23\x6f\x77\x24\x5f"};
    const std::string output = readOutput().bytes;

    const std::size_t viewport = output.find("\x1bRV");

    ASSERT_NE(std::string::npos, viewport);
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{output.substr(viewport, expected.bytes.size())}));
}

TEST_F(TestTek4112, assignsTheThirdPlaneToTheDialogOverlay)
{
    const std::string startup = readOutput().bytes;

    const std::size_t surfaces = startup.find("\x1bRD221");

    ASSERT_NE(std::string::npos, surfaces);
    EXPECT_NE(std::string::npos, startup.find("\x1bLS2", surfaces));
}

TEST_F(TestTek4112, clearsTheViewWithPage)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b\x0c"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4112, usesTheOriginalNativeDashPattern)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    Gpoint points[]{{0, 0}, {1, 1}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{
        "\x1bMV4\x1bML1\x1bLF\x20\x60\x60\x20\x40\x1bLG\x23\x6f\x77\x23\x57"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestTek4112Markers : public TestTek4112
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4112::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    }

    void drawMarker()
    {
        Gpoint point{0.25f, 0.25f};
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_F(TestTek4112Markers, selectsOverstrikeBeforeDrawingANativeMarker)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawMarker());

    const terminal_test::TerminalBytes expected{"\x1bMG1\x1bML1\x1bMM2\x1bLH\x20\x60\x7e\x20\x5e"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4112Markers, reusesTheMarkerAttributesAcrossUpdates)
{
    ASSERT_NO_FATAL_FAILURE(drawMarker());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawMarker());

    const terminal_test::TerminalBytes expected{"\x1bLH\x20\x60\x7e\x20\x5e"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4112Markers, drawsScaledMarkersWithVectors)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawMarker());

    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
    EXPECT_EQ(std::string::npos, added.find("\x1bLH"));
}

class TestTek4112GraphicText : public TestTek4112
{
protected:
    Gpoint origin{120.0f / 479, 120.0f / 479};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4112::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(9.0f / 479));
        Gtxfp font{1, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    }

    void draw(const char *text)
    {
        ASSERT_EQ(GERROR_NONE, gtext(&origin, text));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_F(TestTek4112GraphicText, sendsSizedNativeGraphtext)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(draw("A"));

    const terminal_test::TerminalBytes expected{
        "\x1bMQ2\x1bMF0\x1bMN0\x1bMR00\x1bMC791\x1bMT1"
        "\x1bLF\x20\x60\x7e\x20\x5e\x1bLT1A"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4112GraphicText, reportsTheNativeTextExtent)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &origin, "A", &extent));

    EXPECT_FLOAT_EQ(127.0f / 479, extent.corner_3.x);
    EXPECT_FLOAT_EQ(129.0f / 479, extent.corner_3.y);
}

TEST_F(TestTek4112GraphicText, fallsBackToVectorsForUnmappedGlyphs)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(draw("a"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("\x1bLT"));
    EXPECT_NE(std::string::npos, output.find("\x1bLG"));
}

class TestTek4112Panels : public TestTek4112
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4112::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
        ASSERT_EQ(GERROR_NONE, gsetfillcolorind(3));
    }
};

TEST_F(TestTek4112Panels, drawsTheFillIndexWithANativePanel)
{
    Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, output.find("\x1bMS013\x1bML3\x1bMP#\x1bLP"));
}

TEST_F(TestTek4112Panels, fillsClippedSolidPanelsWithTheSharedFallback)
{
    Glimit window{0.25f, 0.75f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    Gpoint points[]{{0.0f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("\x1bLP"));
    EXPECT_NE(std::string::npos, output.find("\x1bLG"));
}

class TestTek4112Cells : public TestTek4112
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4112::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void drawCell()
    {
        Grect rectangle{{10.25f / 479, 21.25f / 479}, {12.25f / 479, 19.25f / 479}};
        Gidim dimensions{1, 1};
        Gint index = 3;
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &index));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_F(TestTek4112Cells, fillsBothInclusiveRasterCornersOnTheGraphicsSurface)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawCell());

    const terminal_test::TerminalBytes expected{
        "\x1bRU1;2\x1bRR\x20\x63\x65\x20\x42\x20\x64\x65\x20\x43"
        "3"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4112Cells, readsKnownCellsFromAWriteOnlyCapture)
{
    ASSERT_NO_FATAL_FAILURE(drawCell());
    const Gpoint position{11.0f / 479, 20.0f / 479};
    Gint pixel = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &position, &pixel));

    EXPECT_EQ(3, pixel);
}

TEST_F(TestTek4112, replaysVectorDefinitionsBeyondTheResidentWireBudget)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(2));
    std::vector<Gpoint> points(2048, {0.25f, 0.25f});
    for (std::size_t index = 1; index < points.size(); index += 2)
    {
        points[index] = {0.5f, 0.5f};
    }
    ASSERT_EQ(GERROR_NONE, gpolyline(static_cast<Gint>(points.size()), points.data()));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string added = readOutput().bytes.substr(offset);
    EXPECT_GT(added.size(), 8192u);
    EXPECT_EQ(std::string::npos, added.find("\x1bSO"));
}

TEST_F(TestTek4112, realizesRgbUsingTheOriginalGrayInkBands)
{
    Gcobundl green{0, 1, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &green));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(0.57f, realized.red);
    EXPECT_FLOAT_EQ(0.57f, realized.green);
    EXPECT_FLOAT_EQ(0.57f, realized.blue);
}

TEST_F(TestTek4112, mapsTheGksViewportWithThePhysicalRasterWindow)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{100, 300, 20, 220};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const std::size_t before = readOutput().bytes.size();
    Gpoint points[]{{0, 0}, {1, 1}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{
        "\x1bML1\x1bLF\x20\x60\x65\x20\x59\x1bLG\x21\x60\x77\x22\x4b"};
    EXPECT_EQ(expected, terminal_test::expandTekNativeVectors(readOutput().bytes.substr(before)));
}

class TestTek4111Vectors : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4111Vectors() : TestTerminalCapture(GWSTYPE_TEK4111) {}
};

TEST_F(TestTek4111Vectors, configuresOneRasterSizedView)
{
    const terminal_test::TerminalBytes startup = readOutput();
    const terminal_test::TerminalBytes expected{
        "\x1b%!0\x1bLV0\x1bRD14\x1bTM411\x1bRC1"
        "\x1bRV\x20\x60\x60\x20\x40\x33\x6e\x65\x39\x52"
        "\x1bRW\x20\x60\x60\x20\x40\x25\x6f\x1b?\x27\x5f"
        "\x1bMV0\x1bRA100"};

    EXPECT_EQ(expected, (terminal_test::TerminalBytes{startup.bytes.substr(0, expected.bytes.size())}));
}

TEST_F(TestTek4111Vectors, clipsInWorkstationCoordinatesBeforeDrawing)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit window{0.25f, 0.75f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 0.0f}};
    const std::size_t startupLength = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    std::string expected = "\x1bML1\x1bLF";
    gks::appendTekCoordinate(0, 0, true, false, expected);
    expected += "\x1bLG";
    gks::appendTekCoordinate(384, 0, true, false, expected);
    EXPECT_EQ((terminal_test::TerminalBytes{expected}),
        terminal_test::expandTekNativeVectors(readOutput().bytes.substr(startupLength)));
}

TEST_F(TestTek4111Vectors, suppressesARepeatedLineColor)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    const std::string commands = readOutput().bytes;
    const std::size_t color = commands.find("\x1bML1");
    ASSERT_NE(std::string::npos, color);
    EXPECT_EQ(std::string::npos, commands.find("\x1bML", color + 1));
}

TEST_F(TestTek4111Vectors, clearsTheActiveViewWithPage)
{
    const std::size_t startupLength = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b\x0c"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(startupLength)}));
}

TEST_F(TestTek4111Vectors, reportsTheRealizedFourBitColorChannels)
{
    Gcobundl requested{0.5f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 15, &requested));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 15, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(8.0f / 15, realized.red);
    EXPECT_FLOAT_EQ(4.0f / 15, realized.green);
    EXPECT_FLOAT_EQ(11.0f / 15, realized.blue);
}

TEST_F(TestTek4111Vectors, sendsFourBitColorsAsMachineRgb)
{
    const std::size_t offset = readOutput().bytes.size();
    Gcobundl requested{0.5f, 0.25f, 0.75f};
    const terminal_test::TerminalBytes expected{"\x1bTG14?H8D4K;"};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 15, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestTek4111Vectors, drawsAnUnscaledMarkerWithDrawMarker)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_STAR));
    Gpoint location{0.25f, 0.25f};
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &location));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{"\x1bML1\x1bMM3\x1bLH\x21\x60\x70\x21\x50"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(offset)}));
}

class TestTek4111GraphicText : public TestTek4111Vectors
{
protected:
    Gpoint start{192.0f / 767, 192.0f / 767};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4111Vectors::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Gtxfp font{1, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(9.0f / 767));
    }
};

TEST_F(TestTek4111GraphicText, sizesNativeGraphicTextInTerminalSpace)
{
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&start, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{
        "\x1bMQ2\x1bMF0\x1bMN0\x1bMR00\x1bMC791\x1bMT1"
        "\x1bLF\x21\x60\x70\x21\x50\x1bLT1A"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestTek4111GraphicText, reportsTheNativeGraphicTextCellExtent)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &start, "A", &extent));

    EXPECT_FLOAT_EQ(199.0f / 767, extent.corner_3.x);
    EXPECT_FLOAT_EQ(201.0f / 767, extent.corner_3.y);
}

TEST_F(TestTek4111Vectors, drawsASolidTriangleAsAPanel)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint triangle[]{{0.25f, 0.25f}, {0.5f, 0.25f}, {0.25f, 0.5f}};
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(3, triangle));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string commands = readOutput().bytes.substr(offset);
    EXPECT_EQ(0u, commands.find("\x1bML1\x1bMP!\x1bLP"));
    ASSERT_GE(commands.size(), 3u);
    EXPECT_EQ("\x1bLE", commands.substr(commands.size() - 3));
}

class TestTek4111Cells : public TestTek4111Vectors
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4111Vectors::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void drawCell()
    {
        Grect rectangle{{10.25f / 767, 21.25f / 767}, {12.25f / 767, 19.25f / 767}};
        Gidim dimensions{1, 1};
        Gint index = 15;
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &index));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_F(TestTek4111Cells, fillsIndexedCellsWithTheRasterRectangleCommand)
{
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawCell());

    const terminal_test::TerminalBytes expected{
        "\x1bRU1;4\x1bRR\x20\x63\x65\x20\x42\x20\x64\x65\x20\x43?"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestTek4111Cells, readsBackATransmittedIndexedCell)
{
    ASSERT_NO_FATAL_FAILURE(drawCell());
    const Gpoint point{11.0f / 767, 20.0f / 767};
    Gint color = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &point, &color));

    EXPECT_EQ(15, color);
}

TEST_F(TestTek4111Vectors, replaysRasterCellsFromTheHostInsteadOfAResidentSegment)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Grect rectangle{{0.25f, 0.5f}, {0.5f, 0.25f}};
    Gidim dimensions{1, 1};
    Gint color = 15;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &color));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = readOutput().bytes.substr(offset);
    EXPECT_NE(std::string::npos, commands.find("\x1bRR"));
    EXPECT_EQ(std::string::npos, commands.find("\x1bSO"));
}

TEST_F(TestTek4111Vectors, replaysAVectorSegmentThatExceedsTheResidentBudget)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(2));
    std::vector<Gpoint> points(40000, {0.25f, 0.25f});
    for (std::size_t point = 1; point < points.size(); point += 2)
    {
        points[point] = {0.5f, 0.5f};
    }
    ASSERT_EQ(GERROR_NONE, gpolyline(static_cast<Gint>(points.size()), points.data()));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = readOutput().bytes.substr(offset);
    EXPECT_GT(commands.size(), 256u * 1024);
    EXPECT_EQ(std::string::npos, commands.find("\x1bSO"));
}

class TestTekRasterReplayBase : public terminal_test::TestTerminalCapture
{
protected:
    explicit TestTekRasterReplayBase(Gwstype type, std::string_view prefix = {})
        : TestTerminalCapture(type, false, prefix) {}
    static constexpr Gint recorder = 2;
    std::string metafile;
    bool metafileOpen = false;
    bool metafileActive = false;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        metafile = path + ".gksm";
    }

    void beginRecording()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_OUTPUT));
        metafileOpen = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(recorder));
        metafileActive = true;
    }

    void finishRecording()
    {
        ASSERT_EQ(GERROR_NONE, gdeactivatews(recorder));
        metafileActive = false;
        ASSERT_EQ(GERROR_NONE, gclosews(recorder));
        metafileOpen = false;
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    void replay()
    {
        ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_INPUT));
        metafileOpen = true;
        Ggksmit item{};
        ASSERT_EQ(GERROR_NONE, ggetgksm(recorder, &item));
        while (item.type != 0)
        {
            std::vector<Gchar> record(item.length);
            ASSERT_EQ(GERROR_NONE, greadgksm(recorder, item.length, record.data()));
            ASSERT_EQ(GERROR_NONE, ginterpret(&item, record.data()));
            ASSERT_EQ(GERROR_NONE, ggetgksm(recorder, &item));
        }
        ASSERT_EQ(GERROR_NONE, gclosews(recorder));
        metafileOpen = false;
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    void TearDown() override
    {
        if (metafileActive)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(recorder));
        }
        if (metafileOpen)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(recorder));
        }
        std::filesystem::remove(metafile);
        TestTerminalCapture::TearDown();
    }
};

class TestTekRasterReplay : public TestTekRasterReplayBase,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTekRasterReplay() : TestTekRasterReplayBase(GetParam()) {}
};

TEST_P(TestTekRasterReplay, replaysTheSameVectorsFromGksm)
{
    const std::size_t directStart = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(beginRecording());
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    Gpoint points[]{{0.125f, 0.25f}, {0.75f, 0.625f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_NO_FATAL_FAILURE(finishRecording());
    const terminal_test::TerminalBytes direct{readOutput().bytes.substr(directStart)};
    ASSERT_FALSE(direct.bytes.empty());
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t replayStart = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(1));

    ASSERT_NO_FATAL_FAILURE(replay());

    EXPECT_EQ(direct, (terminal_test::TerminalBytes{readOutput().bytes.substr(replayStart)}));
}

INSTANTIATE_TEST_SUITE_P(Tek4111, TestTekRasterReplay, testing::Values(GWSTYPE_TEK4111));
INSTANTIATE_TEST_SUITE_P(Tek4112, TestTekRasterReplay, testing::Values(GWSTYPE_TEK4112));

INSTANTIATE_TEST_SUITE_P(Tek4113, TestTekRasterReplay,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

class TestTek4115Replay : public TestTekRasterReplayBase,
    public testing::WithParamInterface<bool>
{
protected:
    TestTek4115Replay() : TestTekRasterReplayBase(GWSTYPE_TEK4115, GetParam() ? "tek32:" : "") {}
};

TEST_P(TestTek4115Replay, replaysClippedVectorsAndNativeTextInTheSameOrder)
{
    const std::size_t directStart = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(beginRecording());
    Glimit clip{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    Gpoint points[]{{0.0f, 0.5f}, {1.0f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(9.0f / 1023));
    Gpoint label{0.5f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gtext(&label, "GKS"));
    ASSERT_NO_FATAL_FAILURE(finishRecording());
    const terminal_test::TerminalBytes direct{readOutput().bytes.substr(directStart)};
    ASSERT_NE(std::string::npos, direct.bytes.find(GetParam() ? "\x1d" : "\x1bLG"));
    ASSERT_NE(std::string::npos, direct.bytes.find("\x1bLT"));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    const std::size_t replayStart = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(replay());

    EXPECT_EQ(direct, (terminal_test::TerminalBytes{readOutput().bytes.substr(replayStart)}));
}

INSTANTIATE_TEST_SUITE_P(Modes, TestTek4115Replay, testing::Bool());

class TestTek4110StorageReplay : public TestTekRasterReplay {};

TEST_P(TestTek4110StorageReplay, replaysClippedVectorsAndNativeGraphtextInTheSameOrder)
{
    const std::size_t directStart = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(beginRecording());
    Glimit clip{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    Gpoint points[]{{0.0f, 0.5f}, {1.0f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    Gdspsize size{};
    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GetParam(), &size));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(60.0f / (size.raster.y - 1)));
    Gpoint up{-1, 1};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    Gpoint label{0.5f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gtext(&label, "GKS"));
    ASSERT_NO_FATAL_FAILURE(finishRecording());
    const terminal_test::TerminalBytes direct{readOutput().bytes.substr(directStart)};
    ASSERT_NE(std::string::npos, direct.bytes.find("\x1bLG"));
    ASSERT_NE(std::string::npos, direct.bytes.find("\x1bLT"));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    const std::size_t replayStart = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(replay());

    EXPECT_EQ(direct, (terminal_test::TerminalBytes{readOutput().bytes.substr(replayStart)}));
}

INSTANTIATE_TEST_SUITE_P(StorageModels, TestTek4110StorageReplay,
    testing::Values(GWSTYPE_TEK4114, GWSTYPE_TEK4116));

TEST_P(TestTek4113Drawing, replaysRasterCellsOnTheHostWhenASegmentContainsPixelOperations)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Grect rectangle{{0.25f, 0.5f}, {0.5f, 0.25f}};
    Gidim dimensions{1, 1};
    Gint color = GetParam() == GWSTYPE_TEK4113 ? 3 : 7;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &color));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bRR"));
    EXPECT_EQ(std::string::npos, added.find("\x1bSO"));
}

struct ColorProfile
{
    Gwstype type;
    Gipoint raster;
};

void PrintTo(const ColorProfile &profile, std::ostream *output)
{
    *output << "workstation " << profile.type << " (" << profile.raster.x
        << " by " << profile.raster.y << ')';
}

class TestTekColorPreserve : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<ColorProfile>
{
protected:
    TestTekColorPreserve() : TestTerminalCapture(GetParam().type, true) {}
};

INSTANTIATE_TEST_SUITE_P(Tek410x, TestTekColorPreserve, testing::Values(
    ColorProfile{GWSTYPE_TEK4105, {gks::tek4105Width, gks::tek4105Height}},
    ColorProfile{GWSTYPE_TEK4107, {gks::tek4107Width, gks::tek4107Height}}));

INSTANTIATE_TEST_SUITE_P(Tek4111, TestTekColorPreserve, testing::Values(
    ColorProfile{GWSTYPE_TEK4111, {1024, 768}}));

INSTANTIATE_TEST_SUITE_P(Tek4112, TestTekColorPreserve, testing::Values(
    ColorProfile{GWSTYPE_TEK4112, {640, 480}}));

INSTANTIATE_TEST_SUITE_P(Tek4113, TestTekColorPreserve, testing::Values(
    ColorProfile{GWSTYPE_TEK4113, {640, 480}},
    ColorProfile{GWSTYPE_TEK4113_OPTION21, {640, 480}}));

INSTANTIATE_TEST_SUITE_P(Tek420x, TestTekColorPreserve, testing::Values(
    ColorProfile{GWSTYPE_TEK4205, {gks::tek4205Width, gks::tek4205Height}},
    ColorProfile{GWSTYPE_TEK4207, {gks::tek4207Width, gks::tek4207Height}},
    ColorProfile{GWSTYPE_TEK4208, {gks::tek4207Width, gks::tek4207Height}},
    ColorProfile{GWSTYPE_TEK4209, {gks::tek4207Width, gks::tek4207Height}}));

struct PreservedSurfaceProfile
{
    Gwstype type;
    char planes;
};

void PrintTo(const PreservedSurfaceProfile &profile, std::ostream *output)
{
    *output << "workstation " << profile.type << ", "
        << static_cast<int>(profile.planes - '0') << " planes";
}

class TestTekPreservedSurface : public testing::TestWithParam<PreservedSurfaceProfile>
{
protected:
    std::unique_ptr<gks::Workstation> open(std::deque<std::string> settings)
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        sink->reads = std::move(settings);
        return gks::openTekColorPreservingWithSink(std::move(sink), GetParam().type);
    }

    RequestByteStream *terminal = nullptr;
};

INSTANTIATE_TEST_SUITE_P(Tek422x, TestTekPreservedSurface, testing::Values(
    PreservedSurfaceProfile{GWSTYPE_TEK4224, '8'},
    PreservedSurfaceProfile{GWSTYPE_TEK4225, '8'}));

INSTANTIATE_TEST_SUITE_P(Tek423x, TestTekPreservedSurface, testing::Values(
    PreservedSurfaceProfile{GWSTYPE_TEK4235, '4'},
    PreservedSurfaceProfile{GWSTYPE_TEK4235_8PLANE, '8'},
    PreservedSurfaceProfile{GWSTYPE_TEK4236, '8'},
    PreservedSurfaceProfile{GWSTYPE_TEK4237, '<'},
    PreservedSurfaceProfile{GWSTYPE_TEK4237_8PLANE, '8'}));

TEST_P(TestTekPreservedSurface, checksTheCurrentSurfaceWithoutChangingIt)
{
    const std::string surfaceDefinition = std::string{"RD  1  "} + GetParam().planes + "\r";

    const std::unique_ptr<gks::Workstation> workstation =
        open({"AR", "A  1  0  1\r", surfaceDefinition});

    ASSERT_TRUE(workstation);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b%!0\x1bIQRA\x1bIQRD"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestTekPreservedSurface, rejectsAViewOnAnotherSurface)
{
    std::deque<std::string> settings{"RA  2  0  1\r"};

    const std::unique_ptr<gks::Workstation> workstation = open(std::move(settings));

    EXPECT_FALSE(workstation);
}

TEST_P(TestTekPreservedSurface, rejectsASurfaceWithTheWrongPlaneCount)
{
    std::deque<std::string> settings{"RA  1  0  1\r", "RD  2  2  6\r"};

    const std::unique_ptr<gks::Workstation> workstation = open(std::move(settings));

    EXPECT_FALSE(workstation);
}

TEST_P(TestTekPreservedSurface, rejectsAnIncompleteSurfaceReport)
{
    std::deque<std::string> settings{"RA  1  0  1\r", "RD  1  "};

    const std::unique_ptr<gks::Workstation> workstation = open(std::move(settings));

    EXPECT_FALSE(workstation);
}

TEST_P(TestTekPreservedSurface, selectsRgbOnlyWhenChangingAnEntryOfTheInheritedMap)
{
    const std::string surfaceDefinition = std::string{"RD  1  "} + GetParam().planes + "\r";
    std::unique_ptr<gks::Workstation> workstation = open({"RA  1  0  1\r", surfaceDefinition});
    ASSERT_TRUE(workstation);
    terminal->output.clear();
    const Gcobundl red{1.0f, 0.0f, 0.0f};

    workstation->setColor(2, red);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bTM100\x1bTG142F400"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

INSTANTIATE_TEST_SUITE_P(Tek422x, TestTekColorPreserve, testing::Values(
    ColorProfile{GWSTYPE_TEK4224, {gks::tek4224Width, gks::tek4224Height}},
    ColorProfile{GWSTYPE_TEK4225, {gks::tek4225Width, gks::tek4225Height}}));

INSTANTIATE_TEST_SUITE_P(Tek423x, TestTekColorPreserve, testing::Values(
    ColorProfile{GWSTYPE_TEK4235, {gks::tek4225Width, gks::tek4225Height}},
    ColorProfile{GWSTYPE_TEK4235_8PLANE, {gks::tek4225Width, gks::tek4225Height}},
    ColorProfile{GWSTYPE_TEK4236, {gks::tek4225Width, gks::tek4225Height}},
    ColorProfile{GWSTYPE_TEK4237, {gks::tek4225Width, gks::tek4225Height}},
    ColorProfile{GWSTYPE_TEK4237_8PLANE, {gks::tek4225Width, gks::tek4225Height}}));

TEST_P(TestTekColorPreserve, entersTekModeWithoutResettingThePicture)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b%!0"}), startup);
}

TEST_P(TestTekColorPreserve, addressesTheFirstVectorAtTheProfileScale)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    const Gipoint raster = GetParam().raster;
    const Gint coordinate = static_cast<Gint>(std::lround(0.25 * (std::min(raster.x, raster.y) - 1)));
    std::string move = "\x1bLF";
    gks::appendTekCoordinate(coordinate, coordinate, true, false, move);
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(move));
}

TEST_P(TestTekColorPreserve, drawsTheFirstVectorWithoutChangingTheSurfaceOrPalette)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    const std::size_t startupSize = readOutput().bytes.size();
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    const std::string drawing = readOutput().bytes.substr(startupSize);
    EXPECT_EQ(std::string::npos, drawing.find("\x1bRD"));
    EXPECT_EQ(std::string::npos, drawing.find("\x1bRN"));
    EXPECT_EQ(std::string::npos, drawing.find("\x1bTG"));
}

TEST_P(TestTekColorPreserve, reportsAnInheritedPixelAsUnknownWithoutNativeReadback)
{
    const Gpoint point{0.5f, 0.5f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &point, &color);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
}

struct RegisPreserveProfile
{
    Gwstype type;
    const char *startup;
    const char *firstVector;
};

void PrintTo(const RegisPreserveProfile &profile, std::ostream *output)
{
    *output << "workstation " << profile.type;
}

class TestRegisPreserve : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<RegisPreserveProfile>
{
protected:
    TestRegisPreserve() : TestTerminalCapture(GetParam().type, true) {}
};

INSTANTIATE_TEST_SUITE_P(Vt24x, TestRegisPreserve, testing::Values(
    RegisPreserveProfile{GWSTYPE_VT240, "\x1bP1pS(A[0,0][799,479])W(R)\x1b\\",
        "P[24,430]V[72,334]"},
    RegisPreserveProfile{GWSTYPE_VT241, "\x1bP1pS(A[0,0][799,479])W(R)\x1b\\",
        "P[24,430]V[72,334]"}));

INSTANTIATE_TEST_SUITE_P(Vt33x34x, TestRegisPreserve, testing::Values(
    RegisPreserveProfile{GWSTYPE_VT330, "\x1bP1pS(A[0,0][799,479])W(R)\x1b\\",
        "P[24,455]V[72,407]"},
    RegisPreserveProfile{GWSTYPE_VT340, "\x1bP1pS(A[0,0][799,479])W(R)\x1b\\",
        "P[24,455]V[72,407]"}));

INSTANTIATE_TEST_SUITE_P(Gigi, TestRegisPreserve, testing::Values(
    RegisPreserveProfile{GWSTYPE_GIGI, "\x1bPp;S(A[0,0][767,479])W(V,A0,S0,N0)\x1b\\",
        "P[24,430]V[72,334]"}));

TEST_P(TestRegisPreserve, opensWithoutChangingTheVisiblePictureOrItsMap)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{GetParam().startup}), startup);
}

void drawFirstVector(Gint wsId)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{0, 96, 0, 96};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
}

TEST_P(TestRegisPreserve, addressesTheFirstVectorAtTheProfileScale)
{
    ASSERT_NO_FATAL_FAILURE(drawFirstVector(wsId));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(GetParam().firstVector));
}

class TestGigiPreserve : public terminal_test::TestTerminalCapture
{
protected:
    TestGigiPreserve() : TestTerminalCapture(GWSTYPE_GIGI, true) {}
};

TEST_F(TestGigiPreserve, usesTheNativeFixedWhiteIndexForTheFirstVector)
{
    ASSERT_NO_FATAL_FAILURE(drawFirstVector(wsId));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("W(I7)"));
}

class TestWhizzardPreserve : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestWhizzardPreserve() : TestTerminalCapture(GetParam(), true) {}
};

INSTANTIATE_TEST_SUITE_P(Native, TestWhizzardPreserve,
    testing::Values(GWSTYPE_WHIZZARD1645, GWSTYPE_WHIZZARD1645_1280));

TEST_P(TestWhizzardPreserve, setsUpNativeDrawingWithoutDeletingTheDisplayList)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1f\x1d" "D~_B~AA~]@\x1f"}), startup);
}

TEST_P(TestWhizzardPreserve, usesTheNativeAddressingForTheSelectedResolution)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gpoint points[]{{0, 0.5f}, {1, 0.5f}};
    const std::string_view vector = GetParam() == GWSTYPE_WHIZZARD1645
        ? "P`@eHQfPeH" : "Pl@rdQoHrd";

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(vector));
}

class TestWhizzardTekPreserve : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestWhizzardTekPreserve() : TestTerminalCapture(GetParam(), true) {}
};

INSTANTIATE_TEST_SUITE_P(Compatibility, TestWhizzardTekPreserve,
    testing::Values(GWSTYPE_WHIZZARD1645_TEK4014, GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED));

TEST_P(TestWhizzardTekPreserve, selectsAlphaWithoutResettingTheLocallySelectedTekMode)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1f"}), startup);
}

class TestHpPreserve : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestHpPreserve() : TestTerminalCapture(GetParam(), true) {}
};

INSTANTIATE_TEST_SUITE_P(Monochrome, TestHpPreserve,
    testing::Values(GWSTYPE_HP2648A, GWSTYPE_HP2393A, GWSTYPE_HP2623A));

INSTANTIATE_TEST_SUITE_P(Color, TestHpPreserve,
    testing::Values(GWSTYPE_HP2397A, GWSTYPE_HP2627A));

class TestHpColorPreserve : public TestHpPreserve
{};

INSTANTIATE_TEST_SUITE_P(Color, TestHpColorPreserve,
    testing::Values(GWSTYPE_HP2397A, GWSTYPE_HP2627A));

TEST_P(TestHpColorPreserve, selectsTheFirstRequestedPen)
{
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));

    ASSERT_NO_FATAL_FAILURE(drawFirstVector(wsId));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("2a3x1B"));
}

TEST_P(TestHpColorPreserve, sendsAnEraseForAnExplicitClear)
{
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    const char *erase = GetParam() == GWSTYPE_HP2627A ? "\x1b*e0B" : "\x1b*dA";
    const terminal_test::TerminalBytes cleared = readOutput();

    EXPECT_NE(std::string::npos, cleared.bytes.find(erase));
}

TEST_P(TestHpPreserve, enablesGraphicsWithoutClearingItsMemory)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b*dC"}), startup);
}

TEST_P(TestHpPreserve, addressesTheFirstVectorInTheEnabledGraphicsPlane)
{
    ASSERT_NO_FATAL_FAILURE(drawFirstVector(wsId));

    const terminal_test::TerminalBytes expanded = terminal_test::expandHpVectors(readOutput().bytes);
    EXPECT_NE(std::string::npos, expanded.bytes.find("\x1b*pfa24,24 72,72Z"));
}

class TestAedPreserve : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestAedPreserve() : TestTerminalCapture(GetParam(), true) {}

    std::string startup() const
    {
        std::string commands = "\x1bG1888NL\xff";
        if (GetParam() != GWSTYPE_AED512)
        {
            commands.append("\x82\0\"\0", 4);
        }
        return commands + "1\xff\xff";
    }
};

INSTANTIATE_TEST_SUITE_P(Profiles, TestAedPreserve,
    testing::Values(GWSTYPE_AED512, GWSTYPE_AED767, GWSTYPE_AED1024));

TEST_P(TestAedPreserve, configuresCommandsWithoutReprogrammingVisibleState)
{
    const terminal_test::TerminalBytes commands = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{startup()}), commands);
}

TEST_P(TestAedPreserve, drawsUsingTheInheritedPalette)
{
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(42));

    ASSERT_NO_FATAL_FAILURE(drawFirstVector(wsId));

    EXPECT_EQ((terminal_test::TerminalBytes{startup() + std::string("C*Q\0\x18\x18l\x30\x30", 9)}),
        readOutput());
}

TEST_P(TestAedPreserve, writesAnExplicitlyUpdatedPaletteEntry)
{
    Gcobundl color{0.25f, 0.5f, 0.75f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 42, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((terminal_test::TerminalBytes{startup() + "K*\x01\x40\x80\xbf"}), readOutput());
}

class TestWy370Preserve : public terminal_test::TestTerminalCapture
{
protected:
    TestWy370Preserve() : TestTerminalCapture(GWSTYPE_WY370, true) {}
};

TEST_F(TestWy370Preserve, selectsAlphaAndSolidVectorsInTheAlreadySelectedTekPersonality)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1f\x1b`"}), startup);
}

TEST_F(TestWy370Preserve, addressesTheFirstColorVectorInTekMode)
{
    ASSERT_NO_FATAL_FAILURE(drawFirstVector(wsId));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1f\x1b`"
        "\x1b[64;1x\x1d\x21\x67\x21\x46\x23\x75\x23\x53"}), readOutput());
}

class TestWy370PreserveTransition : public TestGKSOpen,
    public testing::WithParamInterface<const char *>
{};

INSTANTIATE_TEST_SUITE_P(NonTek, TestWy370PreserveTransition,
    testing::Values("ansi:", "ascii:"));

TEST_P(TestWy370PreserveTransition, rejectsEnteringTekModeBeforeWritingToTheConnection)
{
    std::string prefix = GetParam();
    const std::string path = "wy370-preserve-transition-" + prefix.substr(0, prefix.size() - 1) + ".bin";
    const std::string connection = prefix + path;

    const Gint result = terminal_test::openPreserving(17, GWSTYPE_WY370, connection.c_str());
    const bool written = std::filesystem::exists(path);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
    EXPECT_FALSE(written);

    if (result == GERROR_NONE)
    {
        EXPECT_EQ(GERROR_NONE, gclosews(17));
    }
    std::filesystem::remove(path);
}
}

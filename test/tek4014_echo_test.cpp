#include <TestGKSOpen.h>
#include <error.h>
#include <request_byte_stream.h>
#include <tek_graph_capture.h>

#include <gks/tek4014.h>

#include <ostream>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
constexpr std::string_view arm = "\x1b\x1a";
constexpr std::string_view enquiry = "\x1b\x05";
constexpr std::string_view writeThrough = "\x1b" "p";
constexpr std::string_view stored = "\x1b" "\x60";

using WirePoint = std::pair<int, int>;
using WirePath = std::vector<WirePoint>;

std::vector<WirePath> captureVectors(std::string_view captured, bool enhanced = false)
{
    const terminal_test::TerminalBytes expanded = terminal_test::expandTekGraphAddresses(captured, enhanced);
    const std::string_view bytes = expanded.bytes;
    const std::size_t addressBytes = enhanced ? 5 : 4;
    std::vector<WirePath> vectors;
    for (std::size_t start = bytes.find('\x1d'); start != std::string_view::npos;
        start = bytes.find('\x1d', start + 1))
    {
        const std::size_t end = bytes.find_first_of("\x1b\x1d\x1f\r", start + 1);
        const std::string_view coordinates = bytes.substr(start + 1,
            end == std::string_view::npos ? end : end - start - 1);
        EXPECT_EQ(0u, coordinates.size() % addressBytes);
        WirePath &path = vectors.emplace_back();
        for (std::size_t offset = 0; offset + addressBytes <= coordinates.size();
            offset += addressBytes)
        {
            const std::string_view address = coordinates.substr(offset, addressBytes);
            const int x = ((address[addressBytes - 2] & 31) << 5) | (address.back() & 31);
            const int y = ((address.front() & 31) << 5) | (address[addressBytes - 3] & 31);
            const int extra = address[1] & 15;
            path.emplace_back(enhanced ? 4 * x + (extra & 3) : x,
                enhanced ? 4 * y + (extra >> 2) : y);
        }
    }
    return vectors;
}


std::string ginCoordinates(int x, int y)
{
    return {static_cast<char>(0x20 | (x >> 5)), static_cast<char>(0x20 | (x & 31)),
        static_cast<char>(0x20 | (y >> 5)), static_cast<char>(0x20 | (y & 31))};
}

class EchoByteStream : public RequestByteStream
{
public:
    bool failPreview = false;

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        const std::size_t preview = bytes.find(writeThrough);
        if (preview != std::string_view::npos && std::exchange(failPreview, false))
        {
            const std::size_t prefix = preview + 1;
            output.append(bytes.substr(0, prefix));
            return {prefix, true};
        }
        return RequestByteStream::writeSome(bytes);
    }
};

class TestTek4014Echo : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    EchoByteStream *terminal = nullptr;
    Gwstype profile = GWSTYPE_TEK4014;

    void open(Gwstype type = GWSTYPE_TEK4014,
        gks::TekGinTerminator terminator = gks::TekGinTerminator::Optional)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<EchoByteStream> sink = std::make_unique<EchoByteStream>();
            terminal = sink.get();
            return gks::openTek4014WithSink(std::move(sink), type, terminator);
        });
        const Gint status = gopenws(wsId, nullptr, type);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        profile = type;
    }

    void initialize(Gint pet, const Gpoint &anchor, const Glimit &area,
        Gint lineType = GLN_SOLID, Gfloat extent = 96)
    {
        Glimit viewport{0, extent, 0, extent};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        const Gloc locator{0, anchor};
        Gdefloc setup{};
        ASSERT_EQ(GERROR_NONE, ginqdefloc(profile, 1, &setup));
        setup.promptEchoType = pet;
        setup.echoArea = area;
        setup.lineEcho = {GECHO_SPECIFIED, {lineType, 1, 1}, 1,
            GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL};
        ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &locator, &setup));
        terminal->output.clear();
    }

    void drawStoredDottedLine()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DOTTED));
        Gpoint line[]{{0, 0}, {1, 1}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
        ASSERT_NE(std::string::npos, terminal->output.find("\x1b" "a"));
        terminal->output.clear();
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (terminal)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }
};

struct ShortEcho
{
    Gwstype profile;
    Gint pet;
    std::size_t bytes;
};

void PrintTo(const ShortEcho &test, std::ostream *output)
{
    *output << (test.profile == GWSTYPE_TEK4014_ENHANCED ? "4014 Enhanced" : "4014")
        << " PET " << test.pet;
}

class TestTek4014ShortEcho : public TestTek4014Echo,
    public testing::WithParamInterface<ShortEcho> {};

TEST_P(TestTek4014ShortEcho, sendsShortCoordinatesForThePreview)
{
    const ShortEcho &test = GetParam();
    ASSERT_NO_FATAL_FAILURE(open(test.profile));
    ASSERT_NO_FATAL_FAILURE(initialize(test.pet, {8.0f / 96, 8.0f / 96}, {0, 95, 0, 95}));
    const int target = test.profile == GWSTYPE_TEK4014_ENHANCED ? 4 : 16;
    terminal->reads = {"", ginCoordinates(target, target) + '\r', "\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    const std::size_t start = terminal->output.find('\x1d');
    ASSERT_NE(std::string::npos, start);
    const std::size_t end = terminal->output.find_first_of("\x1b\x1d\x1f\r", start + 1);
    ASSERT_NE(std::string::npos, end);
    EXPECT_EQ(test.bytes, end - start - 1);
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestTek4014ShortEcho, testing::Values(
    ShortEcho{GWSTYPE_TEK4014, 4, 6}, ShortEcho{GWSTYPE_TEK4014, 5, 10},
    ShortEcho{GWSTYPE_TEK4014_ENHANCED, 4, 7}, ShortEcho{GWSTYPE_TEK4014_ENHANCED, 5, 11}));


TEST_F(TestTek4014Echo, refreshesTheSameClippedLineWhileTheCursorIsStationary)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {32, 95, 0, 95}));
    terminal->reads = {"", "\"(", "\"(\r", "\x04", "", "\"(\"(\r\x04", "\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    constexpr std::string_view line = "\x1d!\x60!@\"h\"H";
    const std::size_t first = terminal->output.find(line);
    ASSERT_NE(std::string::npos, first);
    EXPECT_NE(std::string::npos, terminal->output.find(line, first + line.size()));
    EXPECT_EQ(0u, terminal->output.find(arm));
    EXPECT_LT(terminal->output.find(enquiry), terminal->output.find(writeThrough));
}

TEST_F(TestTek4014Echo, completesOnTheOperatorReportAfterAnInquiry)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}));
    terminal->reads = {"", "\"(\"(\r", "", ".!0!", "0\r"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.y);
}

TEST_F(TestTek4014Echo, restoresStoredWritingAfterCancellation)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}));
    terminal->reads = {"", "\"(\"(\r", "\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GNONE, result.status);
    ASSERT_NE(std::string::npos, terminal->output.find(writeThrough));
    EXPECT_NE(std::string::npos, terminal->output.find(stored));
}

TEST_F(TestTek4014Echo, restoresStoredWritingWhenTheInputCloses)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}));
    terminal->reads = {"", "\"(\"(\r"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GNONE, result.status);
    ASSERT_NE(std::string::npos, terminal->output.find(writeThrough));
    EXPECT_NE(std::string::npos, terminal->output.find(stored));
}

TEST_F(TestTek4014Echo, waitsForTheConfiguredTwoByteTerminator)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014, gks::TekGinTerminator::CrEot));
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}));
    terminal->reads = {"", "\"(\"(\r", "\x04", ".!0!0\r", "\x04"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_TRUE(terminal->reads.empty());
}

TEST_F(TestTek4014Echo, distinguishesAnUnterminatedSampleFromAFragmentedPrintableKey)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014, gks::TekGinTerminator::None));
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}));
    terminal->reads = {"", "\"(\"(", "", "", "", " !0!", "0"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.y);
}

TEST_F(TestTek4014Echo, restoresStoredWritingAfterAPartialPreviewWrite)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}));
    terminal->failPreview = true;
    terminal->reads = {"", "\"(\"(\r"};
    Gqloc result{};

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, terminal->output.find(stored));
}

TEST_F(TestTek4014Echo, clipsTheOutlineBetweenReversedRectangleCorners)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(5, {0.75f, 0.25f}, {32, 95, 0, 95}));
    terminal->reads = {"", " 8\"(\r", "\x03"};
    Gqloc result{};
    const std::vector<WirePath> expected{{{72, 24}, {32, 24}},
        {{32, 72}, {72, 72}, {72, 24}}};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(expected, captureVectors(terminal->output));
}

TEST_F(TestTek4014Echo, drawsOnlyOneEdgeWhenTheRectangleCollapsesToALine)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(5, {0.75f, 0.25f}, {0, 95, 0, 95}));
    terminal->reads = {"", "\"(\"(\r", "\x03"};
    Gqloc result{};
    const std::vector<WirePath> expected{{{72, 24}, {72, 72}}};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(expected, captureVectors(terminal->output));
}

TEST_F(TestTek4014Echo, leavesTheStoredPictureIntactAfterRectangleEcho)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(5, {0.25f, 0.25f}, {0, 95, 0, 95}));
    terminal->reads = {"", "\"(\"(\r", "\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(std::string::npos, terminal->output.find("\x1b\x0c"));
    const std::size_t first = terminal->output.find('\x1d');
    ASSERT_NE(std::string::npos, first);
    EXPECT_LT(terminal->output.find(writeThrough), first);
    const std::size_t normal = terminal->output.find(stored);
    ASSERT_NE(std::string::npos, normal);
    EXPECT_EQ(std::string::npos, terminal->output.find('\x1d', normal));
}

TEST_F(TestTek4014Echo, preservesEnhancedAnchorBitsAndScalesTheGinSample)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014_ENHANCED));
    ASSERT_NO_FATAL_FAILURE(initialize(4, {1027.0f / 2048, 513.0f / 2048},
        {0, 2047, 0, 2047}, GLN_SOLID, 2048));
    terminal->reads = {"", ginCoordinates(384, 300) + '\r', "\x03"};
    Gqloc result{};
    const std::vector<WirePath> expected{{{1027, 513}, {1536, 1200}}};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(expected, captureVectors(terminal->output, true));
}

TEST_F(TestTek4014Echo, selectsTheEnhancedWriteThroughDashStyle)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014_ENHANCED));
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}, GLN_DASHED));
    terminal->reads = {"", ginCoordinates(18, 18) + '\r', "\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, terminal->output.find("\x1b" "s" "\x1d"));
}

TEST_F(TestTek4014Echo, restoresThePreviousEnhancedVectorStyleOnTrigger)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014_ENHANCED));
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}, GLN_DASHED));
    ASSERT_NO_FATAL_FAILURE(drawStoredDottedLine());
    terminal->reads = {"", ginCoordinates(18, 18) + '\r',
        "a" + ginCoordinates(12, 12) + '\r'};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1f\x1b" "a"));
}

TEST_F(TestTek4014Echo, restoresTheEnhancedVectorStyleAfterCancellingBeforeAPreview)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014_ENHANCED));
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}, GLN_DASHED));
    ASSERT_NO_FATAL_FAILURE(drawStoredDottedLine());
    terminal->reads = {"\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GNONE, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\r\x1f\x1b" "a"));
}

TEST_F(TestTek4014Echo, clipsTheEnhancedRectangleAtItsFullAddressPrecision)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014_ENHANCED));
    ASSERT_NO_FATAL_FAILURE(initialize(5, {1651.0f / 2048, 1301.0f / 2048},
        {1281, 2000, 1325, 1800}, GLN_SOLID, 2048));
    terminal->reads = {"", ginCoordinates(304, 354) + '\r', "\x03"};
    Gqloc result{};
    const std::vector<WirePath> expected{{{1281, 1416}, {1651, 1416}, {1651, 1325}}};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(expected, captureVectors(terminal->output, true));
}

TEST_F(TestTek4014Echo, stopsRefreshingAnEnhancedRectangleOnCancellation)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014_ENHANCED));
    ASSERT_NO_FATAL_FAILURE(initialize(5, {0.25f, 0.25f}, {0, 2047, 0, 2047}, GLN_SOLID, 2048));
    terminal->reads = {"", ginCoordinates(304, 354) + '\r', "", "\x03",
        ginCoordinates(384, 300) + '\r'};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(GNONE, result.status);
    EXPECT_EQ(1u, terminal->reads.size());
    EXPECT_EQ(1u, captureVectors(terminal->output, true).size());
}

TEST_F(TestTek4014Echo, storesTheFirstPolylineAfterAnEnhancedRectangle)
{
    ASSERT_NO_FATAL_FAILURE(open(GWSTYPE_TEK4014_ENHANCED));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_NO_FATAL_FAILURE(initialize(5, {0.25f, 0.25f}, {0, 2047, 0, 2047}, GLN_SOLID, 2048));
    terminal->reads = {"", ginCoordinates(304, 354) + '\r', "\x03"};
    Gqloc result{};
    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));
    Gpoint line[]{{0.625f, 0.625f}, {0.75f, 0.625f}};
    const std::vector<WirePath> expected{{{1280, 1280}, {1536, 1280}}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::size_t restored = terminal->output.find(stored);
    ASSERT_NE(std::string::npos, restored);
    EXPECT_LT(terminal->output.find(writeThrough), restored);
    EXPECT_EQ(expected, captureVectors(terminal->output.substr(restored), true));
}

TEST_F(TestTek4014Echo, usesTheExistingGinPathWhenEchoIsDisabled)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(initialize(4, {0.25f, 0.25f}, {0, 95, 0, 95}));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));
    terminal->reads = {"", ".!0!0"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(std::string(arm) + '\x1f', terminal->output);
}
}

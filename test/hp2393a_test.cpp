#include <gks/character_terminal.h>
#include <gks/hp2393a.h>
#include <gks/hp239x.h>
#include <gks/hp2397a.h>
#include <gks/hp2623a.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <terminal_capture.h>
#include <hp_test_stream.h>
#include <hp_vector_capture.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <utility>

namespace
{
struct Hp2623aStatusCase
{
    gks::hp2623a::Report report;
    const char *name;
    const char *command;
    const char *payload;
};

void PrintTo(const Hp2623aStatusCase &report, std::ostream *output)
{
    *output << report.name;
}

class TestHp2623aStatus : public testing::TestWithParam<Hp2623aStatusCase> {};

TEST_P(TestHp2623aStatus, checksDocumentedReplies)
{
    Hp2393aStream stream;
    stream.duplex = true;
    const Hp2623aStatusCase report = GetParam();
    stream.replies = {report.payload, "\r", "\n"};

    const bool valid = gks::hp2623a::checkStatus(stream, report.report, {"\r\n", true});

    EXPECT_TRUE(valid);
    EXPECT_EQ(std::string(report.command) + "\x11\r", stream.output);
}

TEST_P(TestHp2623aStatus, rejectsExtraFields)
{
    Hp2393aStream stream;
    stream.duplex = true;
    const Hp2623aStatusCase report = GetParam();
    stream.replies = {std::string(report.payload) + ",1\x1e"};

    const bool valid = gks::hp2623a::checkStatus(stream, report.report, {"\x1e", false});

    EXPECT_FALSE(valid);
    EXPECT_EQ(std::string(report.command) + "\r", stream.output);
}

INSTANTIATE_TEST_SUITE_P(Reports, TestHp2623aStatus, testing::Values(
    Hp2623aStatusCase{gks::hp2623a::Report::Identity, "ID", "\x1b*s1^", "2623A"},
    Hp2623aStatusCase{gks::hp2623a::Report::Display, "Bounds", "\x1b*s5^",
        "+00000,+00000,+00511,+00389,00002.,00002."},
    Hp2623aStatusCase{gks::hp2623a::Report::Shading, "Shading", "\x1b*s11^", "1,8,8"}));

TEST(TestHp2623aStatusRecovery, releasesStatusEchoAfterAReadTimeout)
{
    class TimedStatusStream : public Hp2393aStream
    {
        gks::TerminalReadResult readSome(char *bytes, std::size_t capacity) override
        {
            return replies.empty()
                ? gks::TerminalReadResult{gks::TerminalReadStatus::Timeout, 0}
                : Hp2393aStream::readSome(bytes, capacity);
        }
    };
    TimedStatusStream stream;
    stream.duplex = true;
    stream.replies = {"262"};

    const bool valid = gks::hp2623a::checkStatus(stream, gks::hp2623a::Report::Identity);

    EXPECT_FALSE(valid);
    EXPECT_EQ("\x1b*s1^\x11\r", stream.output);
}

class TestHp2623aType : public TestGKSOpen {};

TEST_F(TestHp2623aType, registersAnOutputInputWorkstation)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_HP2623A, &category);

    ASSERT_EQ(0, status);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestHp2623aType, advertisesTheFixedRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_HP2623A, &size);

    ASSERT_EQ(0, status);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(390, size.raster.y);
}

TEST_F(TestHp2623aType, advertisesMonochrome)
{
    Gint length = 0;
    Gcofac facilities{};

    const Gint status = ginqcolorfacil(GWSTYPE_HP2623A, 0, &length, &facilities);

    ASSERT_EQ(0, status);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
}

class TestHp2623a : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openHp2623aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestHp2623a, enablesGraphicsOnOpen)
{
    EXPECT_EQ("\x1b*dC", stream->output);
}

TEST_F(TestHp2623a, clearsOnlyGraphicsMemory)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("\x1b*dA", stream->output);
}

TEST_F(TestHp2623a, hidesGraphicsOnClose)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x1b*dD", stream->output);
}

class TestHp2623aVectors : public TestHp2623a
{
protected:
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    void drawLine(Gint style = GLN_DASHED, Gint color = 1)
    {
        workstation->polyline({{-0.5f, 0.501f}, {0.254f, 0.501f}, {1.5f, 0.501f}},
            transform, style, color, 1, nullptr);
    }
};

TEST_F(TestHp2623aVectors, encodesAConnectedClippedDashedLine)
{
    stream->output.clear();

    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a4B\x1b*pfa0,50 25,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2623aVectors, selectsTheBackgroundDrawingMode)
{
    stream->output.clear();

    drawLine(GLN_SOLID, 0);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m1a1B\x1b*pfa0,50 25,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2623aVectors, suppressesUnchangedDrawingSettings)
{
    drawLine();
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*pfa0,50 25,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2623aVectors, recoversTheDrawingSettingsAfterAFailedWrite)
{
    drawLine();
    ASSERT_TRUE(workstation->update());
    stream->failNextWrite = true;
    drawLine(GLN_SOLID, 0);
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*dC\x1b*m2a4B\x1b*pfa0,50 25,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2623aVectors, keepsDrawingSettingsAcrossGraphicsClear)
{
    drawLine();
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));
    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*dA\x1b*pfa0,50 25,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2623aVectors, plotsANativeDot)
{
    stream->output.clear();

    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform, nullptr, GMK_DOT, 1, 1, 0);
    ASSERT_TRUE(workstation->update());

    ASSERT_TRUE(drawn);
    EXPECT_EQ("\x1b*m2a1B\x1b*pfa50,50D", stream->output);
}

TEST_F(TestHp2623aVectors, plotsConsecutiveDotsWithPointPlot)
{
    ASSERT_TRUE(workstation->drawMarker({0, 0}, transform, nullptr, GMK_DOT, 1, 0, 0));

    ASSERT_TRUE(workstation->drawMarker({1, 1}, transform, nullptr, GMK_DOT, 1, 0, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*dC\x1b*m1a1B\x1b*m11B\x1b*pfb0,0 100,100Z", stream->output);
}

TEST_F(TestHp2623aVectors, leavesCrossesForTheSharedMarkerRenderer)
{
    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform,
        nullptr, GMK_DIAGONAL_CROSS, 1, 1, 4);

    EXPECT_FALSE(drawn);
}

class TestHp2623aText : public TestHp2623a
{
protected:
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    gks::Text label{{0.5f, 0.5f}, {0.07f, 0}, {0, 0.07f}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
};

TEST_F(TestHp2623aText, rendersQuarterTurnGraphicsLabels)
{
    label.base = {0, 0.07f};
    label.up = {-0.07f, 0};
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a1b1m2np1Q\x1b*pfa50,50Z\x1b*lAB\r", stream->output);
}

TEST_F(TestHp2623aText, reportsTheNativeTextExtent)
{
    Gextent extent{};

    const bool measured = workstation->textExtent(label, transform, extent);

    ASSERT_TRUE(measured);
    EXPECT_FLOAT_EQ(0.64f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.6f, extent.corner_3.y);
}

TEST_F(TestHp2623aText, fallsBackForRecordsBeyondTheNativeLimit)
{
    label.string.assign(74, 'A');
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*l"));
}

class TestHp2623aFill : public TestHp2623a
{
protected:
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    gks::FillArea area{{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}, {0.25f, 0.75f}},
        {}, GSOLID, 1, 1};

    void drawArea()
    {
        workstation->fillArea(area, transform);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2623aFill, clipsANativeRectangle)
{
    area.clip = Glimit{0.5f, 1, 0, 1};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a1b50,25 75,75E", stream->output);
}

TEST_F(TestHp2623aFill, erasesABackgroundRectangle)
{
    area.colorIndex = 0;
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m1a1b25,25 75,75E", stream->output);
}

TEST_F(TestHp2623aFill, drawsNonrectangularSolidFillsWithSpans)
{
    area.points.pop_back();
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find('E'));
}

class TestHp2623aPattern : public TestHp2623aFill
{
protected:
    void SetUp() override
    {
        TestHp2623aFill::SetUp();
        area.interior = GPATTERN;
        area.patternWidth = {0.02f, 0};
        area.patternHeight = {0, 0.02f};
        area.patternReference = {0.01f, 0};
        area.indexedPattern = std::make_shared<gks::IndexedPattern>(
            gks::IndexedPattern{{2, 2}, {1, 0, 0, 0}});
        stream->output.clear();
    }
};

TEST_F(TestHp2623aPattern, programsTheDisplayPhaseOfARepeatingTile)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m85 0 85 0 85 0 85 0D\x1b*m4a3b25,25 75,75E", stream->output);
}

TEST_F(TestHp2623aPattern, reusesTheDownloadedTile)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m25,25 75,75E", stream->output);
}

TEST_F(TestHp2623aPattern, fallsBackForAWidthThatDoesNotRepeatWithinTheTile)
{
    area.patternWidth = {0.03f, 0};

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ(std::string::npos, stream->output.find("3b"));
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pf"));
}

class TestHp2623aCells : public TestHp2623a
{
protected:
    const Gtran transform{{0, 1, 0, 1}, {0, 16, 0, 16}};
    gks::CellArray cells{{{0.125f, 0.375f}, {0.375f, 0.125f}}, {1, 1}, 1, {1}, {}};

    void drawCells()
    {
        workstation->cellArray(cells, transform);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2623aCells, drawsClippedCellRectanglesInRowOrder)
{
    cells.dimensions = {1, 2};
    cells.colors = {1, 0};
    cells.clip = Glimit{0.1875f, 1, 0, 1};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a1b3,5 5,6E\x1b*m1a3,3 5,4E", stream->output);
}

TEST_F(TestHp2623aCells, usesASolidVectorForAThinCell)
{
    cells.rectangle.lr.y = 0.3125f;
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a1B\x1b*pfa2,6 5,6Z", stream->output);
}

TEST_F(TestHp2623aCells, usesAnExplicitDotForASinglePixelCell)
{
    cells.rectangle.lr = {0.1875f, 0.3125f};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a1B\x1b*pfa2,6D", stream->output);
}

TEST_F(TestHp2623aCells, readsTheTransmittedCellIndices)
{
    cells.dimensions = {1, 2};
    cells.colors = {1, 0};
    Gint indices[2]{-1, -1};
    ASSERT_NO_FATAL_FAILURE(drawCells());

    const bool read = workstation->readPixels({3, 5}, {1, 2}, indices, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(1, indices[0]);
    EXPECT_EQ(0, indices[1]);
}

TEST_F(TestHp2623aCells, reportsClearedPixelsAtTheRasterEdge)
{
    Gint pixel = -1;
    ASSERT_TRUE(workstation->clear(GALWAYS));

    const bool read = workstation->readPixels({511, 389}, {1, 1}, &pixel, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(0, pixel);
}

TEST_F(TestHp2623aCells, leavesUnknownPixelsUnreadableAfterAPartialWrite)
{
    ASSERT_NO_FATAL_FAILURE(drawCells());
    stream->failNextWrite = true;
    cells.colors = {0};
    workstation->cellArray(cells, transform);
    ASSERT_FALSE(workstation->update());
    Gint pixel = -1;

    const bool read = workstation->readPixels({2, 6}, {1, 1}, &pixel, 1);

    EXPECT_FALSE(read);
    EXPECT_EQ(-1, pixel);
}

TEST_F(TestHp2623aPattern, readsTheProgrammedPatternPhase)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    Gint colors[2]{-1, -1};

    const bool read = workstation->readPixels({25, 26}, {2, 1}, colors, 2);

    ASSERT_TRUE(read);
    EXPECT_EQ(1, colors[0]);
    EXPECT_EQ(0, colors[1]);
}

TEST_F(TestHp2623aVectors, drawsWideVectorsUsingClippedSoftwareSpans)
{
    const Glimit clip{0, 1, 0.5f, 0.75f};
    stream->output.clear();

    workstation->polyline({{0, 0.5f}, {1, 0.5f}}, transform, GLN_SOLID, 1, 3, &clip);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa0,50 100,50Z"));
    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa0,51 100,51Z"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa0,49 100,49Z"));
}

TEST_F(TestHp2623aVectors, keepsKnownPixelsOutsideAnUncertainVector)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    drawLine();
    ASSERT_TRUE(workstation->update());
    Gint pixel = -1;

    const bool read = workstation->readPixels({25, 49}, {1, 1}, &pixel, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(0, pixel);
}

TEST_F(TestHp2623aVectors, keepsActiveStateIndependentAcrossWorkstations)
{
    drawLine();
    ASSERT_TRUE(workstation->update());
    std::unique_ptr<Hp2393aStream> secondSink = std::make_unique<Hp2393aStream>();
    Hp2393aStream *secondStream = secondSink.get();
    const std::unique_ptr<gks::Workstation> second =
        gks::openHp2623aWithSink(std::move(secondSink));
    ASSERT_TRUE(second);
    secondStream->output.clear();

    second->polyline({{0, 0.5f}, {1, 0.5f}}, transform, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(second->update());

    EXPECT_EQ("\x1b*m2a4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(secondStream->output).bytes);
}

class TestHp2623aOpen : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 21;
    Hp2393aStream *stream = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return gks::openHp2623aWithSink(std::move(sink));
        });
        const Gint status = gopenws(wsId, nullptr, GWSTYPE_HP2623A);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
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
};

TEST_F(TestHp2623aOpen, replaysMixedNativePrimitivesInRetainedOrder)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(0));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint line[]{{0, 0.5f}, {1, 0.5f}};
    Gpoint rectangle[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}, {0.25f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gfillarea(4, rectangle));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    stream->output.clear();
    viewport = {0, 50, 0, 50};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("\x1b*dA\x1b*m2a4B\x1b*pfa0,25 50,25Z"
        "\x1b*m1a1b13,13 37,37E", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2623aOpen, reportsTheRealizedPatternFillBundle)
{
    const Gflbundl requested{GPATTERN, 1, 1};
    ASSERT_EQ(GERROR_NONE, gsetfillrep(wsId, 2, &requested));
    Gflbundl result{};

    const Gint status = ginqfillrep(wsId, 2, GREALIZED, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GPATTERN, result.interior);
    EXPECT_EQ(1, result.style);
    EXPECT_EQ(1, result.color);
}

TEST_F(TestHp2623aType, reportsOneDeviceForEachGksInputClass)
{
    Gnumdev result{};

    const Gint status = ginqnumavailinput(GWSTYPE_HP2623A, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::array<Gint, 6>{1, 1, 1, 1, 1, 1}),
        (std::array<Gint, 6>{result.locator, result.stroke, result.valuator, result.choice,
            result.pick, result.string}));
}

class TestHp2393a : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openHp2393aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestHp2393a, opensInNativeGraphics)
{
    EXPECT_EQ("\x1b*dC", stream->output);
}

TEST_F(TestHp2393a, closesGraphicsDisplay)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x1b*dD", stream->output);
}

class TestHp2393aType : public TestGKSOpen {};

TEST_F(TestHp2393aType, registersAnOutputInputWorkstation)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_HP2393A, &category);

    ASSERT_EQ(0, status);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestHp2393aType, advertisesTheDefaultRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_HP2393A, &size);

    ASSERT_EQ(0, status);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(390, size.raster.y);
}

TEST_F(TestHp2393aType, advertisesMonochromeColor)
{
    Gint length = 0;
    Gcofac facilities{};

    const Gint status = ginqcolorfacil(GWSTYPE_HP2393A, 0, &length, &facilities);

    ASSERT_EQ(0, status);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
}
}

namespace
{
using gks::hp2393a::StatusFormat;

struct StatusCase
{
    const char *name;
    std::string_view terminator;
};

void PrintTo(const StatusCase &framing, std::ostream *output)
{
    *output << framing.name;
}

class TestHp2393aStatusFrame : public testing::TestWithParam<StatusCase> {};

TEST_P(TestHp2393aStatusFrame, consumesOneConfiguredFrame)
{
    const StatusCase framing = GetParam();
    std::string bytes = std::string("+00000,+00000,065").append(framing.terminator);
    bytes.append("next reply");
    const StatusFormat format{framing.terminator, true};

    const std::optional<std::string> reply = gks::hp2393a::takeStatus(bytes, format);

    ASSERT_TRUE(reply);
    EXPECT_EQ("+00000,+00000,065", *reply);
    EXPECT_EQ("next reply", bytes);
}

INSTANTIATE_TEST_SUITE_P(Terminators, TestHp2393aStatusFrame, testing::Values(
    StatusCase{"CR", "\r"}, StatusCase{"CR LF", "\r\n"}, StatusCase{"RS", "\x1e"}));

TEST(TestHp2393aStatus, waitsForTheSecondByteOfTheTerminator)
{
    std::string bytes = "+00000,+00000,065\r";

    const std::optional<std::string> reply = gks::hp2393a::takeStatus(bytes, {"\r\n", true});

    EXPECT_FALSE(reply);
    EXPECT_EQ("+00000,+00000,065\r", bytes);
}

class TestHp2393aHandshake : public testing::TestWithParam<bool> {};

TEST_P(TestHp2393aHandshake, sendsDc1OnlyWhenConfigured)
{
    std::string output;

    gks::hp2393a::appendStatusRequest(4, {"\r", GetParam()}, output);

    EXPECT_EQ(GetParam() ? "\x1b*s4^\x11" : "\x1b*s4^", output);
}

INSTANTIATE_TEST_SUITE_P(Settings, TestHp2393aHandshake, testing::Bool());

TEST(TestHp2393aStatus, releasesTerminalEchoWithoutEchoingReportData)
{
    std::string output;

    gks::hp2393a::releaseStatusEcho(output);

    EXPECT_EQ("\r", output);
}

TEST(TestHp2393aStatus, decodesTheKeyboardExample)
{
    const std::string_view reply = "+00000,+00000,065";

    const std::optional<gks::hp2393a::CursorStatus> cursor =
        gks::hp2393a::decodeCursorStatus(reply, true);

    ASSERT_TRUE(cursor);
    EXPECT_EQ(0, cursor->position.x);
    EXPECT_EQ(0, cursor->position.y);
    EXPECT_EQ('A', cursor->key);
}

TEST(TestHp2393aStatus, rejectsCoordinatesWithoutTheDocumentedWidth)
{
    const std::string_view reply = "+0,+00000,065";

    const std::optional<gks::hp2393a::CursorStatus> cursor =
        gks::hp2393a::decodeCursorStatus(reply, true);

    EXPECT_FALSE(cursor);
}
}

namespace
{
class TestHp2393aRaster : public testing::TestWithParam<bool> {};

TEST_P(TestHp2393aRaster, adoptsBothReportedRasters)
{
    const bool high = GetParam();
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    sink->duplex = true;
    sink->replies = {high ? "+00000,+00000,+00639," : "+00000,+00000,+00511,",
        high ? "+00399,00003.,00003.,\r" : "+00389,00002.,00002.\r"};

    const std::unique_ptr<gks::Workstation> workstation = gks::openHp2393aWithSink(std::move(sink));

    ASSERT_TRUE(workstation);
    const std::optional<Gipoint> raster = workstation->rasterSize();
    ASSERT_TRUE(raster);
    EXPECT_EQ(high ? 640 : 512, raster->x);
    EXPECT_EQ(high ? 400 : 390, raster->y);
}

INSTANTIATE_TEST_SUITE_P(DisplayModes, TestHp2393aRaster, testing::Bool());

TEST_F(TestHp2393a, defaultsToTheLowRasterOnAWriteOnlyStream)
{
    const std::optional<Gipoint> raster = workstation->rasterSize();

    ASSERT_TRUE(raster);
    EXPECT_EQ(512, raster->x);
    EXPECT_EQ(390, raster->y);
}

TEST_F(TestHp2393aType, acceptsAViewportInTheReportedHighRaster)
{
    gks::setWorkstationFactoryForTest([]([[maybe_unused]] const Gconn *connection)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = true;
        sink->replies = {"+00000,+00000,+00639,+00399,00003.,00003.,\r"};
        return gks::openHp2393aWithSink(std::move(sink));
    });
    const Gint opened = gopenws(1, nullptr, GWSTYPE_HP2393A);
    gks::setWorkstationFactoryForTest({});
    ASSERT_EQ(0, opened);
    Glimit viewport{512, 639, 390, 399};

    const Gint status = gsetwsviewport(1, &viewport);

    EXPECT_EQ(0, status);

    EXPECT_EQ(0, gclosews(1));
}
}

namespace
{
class TestHp2393aVectors : public TestHp2393a
{
protected:
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    void drawLine(Gint style = GLN_DASHED, Gint color = 1)
    {
        workstation->polyline({{-0.5f, 0.5f}, {1.5f, 0.5f}}, transform,
            style, color, 1, nullptr);
    }
};

TEST_F(TestHp2393aVectors, usesThePackedNativeVectorCoordinates)
{
    stream->output.clear();
    const Gtran device{{0, 400, 0, 350}, {0, 400, 0, 350}};
    const std::vector<Gpoint> points{{360, 180}, {348, 186}};

    workstation->polyline(points, device, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pia+(%4j4&Z"));
}


TEST_F(TestHp2393aVectors, drawsClippedDashedVectors)
{
    stream->output.clear();

    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2393aVectors, retainsSelectedModeAndPatternAcrossLines)
{
    drawLine();
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2393aVectors, changesOnlyTheDrawingModeWhenErasing)
{
    drawLine();
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    drawLine(GLN_DASHED, 0);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m1A\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2393aVectors, reselectsAttributesAfterAPartialWrite)
{
    stream->failNextWrite = true;
    drawLine();
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*dC\x1b*m2a4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2393aVectors, keepsAttributesAcrossGraphicsMemoryClear)
{
    drawLine();
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));
    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*dA\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}
}

namespace
{
TEST_F(TestHp2393aVectors, plotsDotsInTheNativePointMode)
{
    stream->output.clear();

    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform,
        nullptr, GMK_DOT, 1, 1, 0);
    ASSERT_TRUE(workstation->update());

    ASSERT_TRUE(drawn);
    EXPECT_EQ("\x1b*m2a11B\x1b*pfb50,50Z", stream->output);
}

TEST_F(TestHp2393aVectors, restoresTheLinePatternAfterAPoint)
{
    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform,
        nullptr, GMK_DOT, 1, 1, 0);
    ASSERT_TRUE(drawn);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    drawLine();
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2393aVectors, leavesScaledCrossesForTheSharedRenderer)
{
    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform,
        nullptr, GMK_DIAGONAL_CROSS, 2, 1, 3);

    EXPECT_FALSE(drawn);
}
}

namespace
{
class TestHp2393aText : public TestHp2393a
{
protected:
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    gks::Text label{{0.5f, 0.5f}, {0.07f, 0}, {0, 0.07f}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
};

TEST_F(TestHp2393aText, drawsAQuarterTurnLabelAtThePen)
{
    label.base = {0, 0.07f};
    label.up = {-0.07f, 0};
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a1b1m2np1Q\x1b*pfa50,50Z\x1b*lAB\r", stream->output);
}

TEST_F(TestHp2393aText, reusesThePreviouslySelectedLabelAttributes)
{
    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*pfa50,50Z\x1b*lAB\r", stream->output);
}

TEST_F(TestHp2393aText, reportsTheRotatedNativeCellExtent)
{
    label.base = {0, 0.07f};
    label.up = {-0.07f, 0};
    Gextent extent{};

    const bool realized = workstation->textExtent(label, transform, extent);

    ASSERT_TRUE(realized);
    EXPECT_FLOAT_EQ(0.5f, extent.corner_2.x);
    EXPECT_FLOAT_EQ(0.64f, extent.corner_2.y);
    EXPECT_FLOAT_EQ(0.40f, extent.corner_3.x);
}

TEST_F(TestHp2393aText, rendersClippedLabelsAsStrokes)
{
    label.clip = Glimit{0.5f, 0.56f, 0.5f, 0.6f};
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*l"));
}
}

namespace
{
class TestHp2393aFill : public TestHp2393a
{
protected:
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    gks::FillArea area{{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}},
        {}, GSOLID, 1, 1};

    void drawArea()
    {
        workstation->fillArea(area, transform);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2393aFill, fillsContainedPolygonsWithNativeClosure)
{
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a1G\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2393aFill, rendersClippedFillsWithHostSpans)
{
    area.clip = Glimit{0.5f, 1, 0, 1};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa50,"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfas"));
}

TEST_F(TestHp2393aFill, drawsAHollowBoundaryWithoutFilling)
{
    area.interior = GHOLLOW;
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a1B\x1b*pfa25,25 75,25 75,75 25,25Z", terminal_test::expandHpVectors(stream->output).bytes);
}
}

namespace
{
class TestHp2393aPattern : public TestHp2393aFill
{
protected:
    void SetUp() override
    {
        TestHp2393aFill::SetUp();
        std::vector<Gint> colors(64);
        for (std::size_t row = 0; row < 8; ++row)
        {
            colors[row * 8] = 1;
        }
        area.interior = GPATTERN;
        area.patternWidth = {0.08f, 0};
        area.patternHeight = {0, 0.08f};
        area.patternReference = {0.02f, 0};
        area.indexedPattern = std::make_shared<gks::IndexedPattern>(
            gks::IndexedPattern{{8, 8}, std::move(colors)});
        stream->output.clear();
    }
};

TEST_F(TestHp2393aPattern, encodesThePhaseShiftAsMostSignificantBitFirst)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m32 32 32 32 32 32 32 32D\x1b*m4a2G"
        "\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2393aPattern, retainsTheDownloadedPattern)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2393aPattern, usesHostSpansForNonNativeTileSizes)
{
    area.patternWidth = {0.04f, 0};

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfas"));
}

TEST_F(TestHp2393aType, reportsTheDocumentedCheckerboard)
{
    Gint colors[64]{};
    Gptbundl pattern{{}, colors};

    const Gint status = ginqpredpatrep(GWSTYPE_HP2393A, 1, 64, &pattern);

    ASSERT_EQ(0, status);
    EXPECT_EQ(8, pattern.dimensions.x_dim);
    EXPECT_EQ(8, pattern.dimensions.y_dim);
    EXPECT_EQ(1, colors[0]);
    EXPECT_EQ(0, colors[1]);
    EXPECT_EQ(0, colors[8]);
}
}

namespace
{
class TestHp2393aCells : public TestHp2393a
{
protected:
    const Gtran transform{{0, 1, 0, 1}, {0, 16, 0, 16}};
    gks::CellArray cell{{{0.125f, 0.375f}, {0.375f, 0.125f}}, {1, 1}, 1, {1}, {}};
};

TEST_F(TestHp2393aCells, emitsAnInclusiveMonochromeRectangle)
{
    stream->output.clear();

    workstation->cellArray(cell, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a1g2,3 5,6E", stream->output);
}

TEST_F(TestHp2393aCells, readsClippedCellRowsInTopToBottomOrder)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    cell.dimensions = {1, 2};
    cell.colors = {1, 0};
    cell.clip = Glimit{0.1875f, 1, 0, 1};
    Gint pixels[2]{-1, -1};

    workstation->cellArray(cell, transform);
    ASSERT_TRUE(workstation->update());
    const bool read = workstation->readPixels({3, 5}, {1, 2}, pixels, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(1, pixels[0]);
    EXPECT_EQ(0, pixels[1]);
}

TEST_F(TestHp2393aCells, readsTheClearedBackground)
{
    Gint pixel = -1;

    ASSERT_TRUE(workstation->clear(GALWAYS));
    const bool read = workstation->readPixels({511, 389}, {1, 1}, &pixel, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(0, pixel);
}

TEST_F(TestHp2393aCells, discardsPixelKnowledgeAfterAPartialWrite)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    Gint pixel = -1;
    stream->failNextWrite = true;

    workstation->cellArray(cell, transform);
    ASSERT_FALSE(workstation->update());
    const bool read = workstation->readPixels({3, 5}, {1, 1}, &pixel, 1);

    EXPECT_FALSE(read);
}
}

namespace
{
class TestHp239xLocatorEcho : public testing::Test, public testing::WithParamInterface<Gwstype>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        stream->replies = {"+00000,+00000,+00511,+00389,00002.,00002.\r", "0\r"};
        workstation = GetParam() == GWSTYPE_HP2393A
            ? gks::openHp2393aWithSink(std::move(sink))
            : gks::openHp2397aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
        input = workstation->requestInput();
        ASSERT_NE(nullptr, input);
        stream->output.clear();
    }

    gks::InputPrompt locator(Gesw echo = GECHO) const
    {
        return {echo, {0, 511, 0, 389}, {}, GFN_REQUEST_LOCATOR,
            false, GREQUEST, Gpoint{12, 34}, 0, 4};
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    gks::RequestInput *input = nullptr;
};

TEST_P(TestHp239xLocatorEcho, movesTheRaisedPenToTheNativeLineAnchor)
{
    const gks::InputPrompt prompt = locator();

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ("\x1b*m1B\x1b*pfa12,34Z\x1b*pA\x1b*dM"
        "\x1b*d12,34O\x1b*s4^\x11", stream->output);
}

TEST_P(TestHp239xLocatorEcho, leavesThePenAloneWithoutEcho)
{
    const gks::InputPrompt prompt = locator(GNOECHO);

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ("\x1b*d12,34O\x1b*dL", stream->output);
}

TEST_P(TestHp239xLocatorEcho, usesTheCursorReportToCompleteThePreview)
{
    stream->replies = {"+00040,+00024,046\r"};
    ASSERT_TRUE(input->begin(locator()));
    stream->output.clear();

    const gks::InputEvent position = input->read();
    const gks::InputEvent trigger = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
    EXPECT_EQ("\r", stream->output);
}

TEST_P(TestHp239xLocatorEcho, removesTheNativeLineWhenCanceling)
{
    ASSERT_TRUE(input->begin(locator()));
    stream->replies = {"\x03"};
    ASSERT_EQ(gks::InputEventKind::Break, input->read().kind);
    stream->output.clear();

    input->end();

    EXPECT_EQ("\x1b*dN\x1b*dL", stream->output);
}

TEST_P(TestHp239xLocatorEcho, disablesAnUncertainPreviewDuringWriteRecovery)
{
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = 28;
    ASSERT_FALSE(input->begin(locator()));
    stream->output.clear();

    input->end();

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*dN\x1b*dL"));
}

TEST_P(TestHp239xLocatorEcho, clipsAndReversesTheHostLine)
{
    gks::InputPrompt prompt = locator();
    prompt.area = {10, 24, 30, 45};
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();
    gks::InputEcho echo{prompt.area};
    echo.paths.push_back({{{12, 34}, {40, 34}}, {GLN_SOLID, 1, 1}});
    input->setEcho(GFN_REQUEST_LOCATOR, echo);

    input->setEcho(GFN_REQUEST_LOCATOR, std::nullopt);

    EXPECT_EQ("\x1b*m3a1B\x1b*pfa12,34 24,34Z\x1b*pA\x1b*m2A"
        "\x1b*m3A\x1b*pfa12,34 24,34Z\x1b*pA\x1b*m2A", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_P(TestHp239xLocatorEcho, reportsHostEchoMotionBeforeASelectionKey)
{
    gks::InputPrompt prompt = locator();
    prompt.area = {10, 24, 30, 45};
    stream->replies = {"+00018,+00036\r"};
    ASSERT_TRUE(input->begin(prompt));

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_FLOAT_EQ(18, event.position.x);
}

TEST_P(TestHp239xLocatorEcho, removesTheHostLineBeforeDrawingAnotherPrimitive)
{
    gks::InputPrompt prompt = locator();
    prompt.area = {10, 24, 30, 45};
    ASSERT_TRUE(input->begin(prompt));
    gks::InputEcho echo{prompt.area};
    echo.paths.push_back({{{12, 34}, {20, 34}}, {GLN_SOLID, 1, 1}});
    input->setEcho(GFN_REQUEST_LOCATOR, echo);
    stream->output.clear();
    const Gtran transform{{0, 100, 0, 100}, {0, 100, 0, 100}};

    workstation->polyline({{30, 50}, {44, 50}}, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    const std::size_t undo = terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa12,34 20,34Z");
    const std::size_t line = terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa30,50 44,50Z");
    ASSERT_NE(std::string::npos, line);
    EXPECT_LT(undo, line);
}

TEST_P(TestHp239xLocatorEcho, complementsEachVisibleRectangleCornerOnce)
{
    gks::InputPrompt prompt = locator();
    prompt.promptEchoType = 5;
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();
    gks::InputEcho echo{{10, 13, 30, 35}};
    echo.paths.push_back({{{12, 34}, {14, 34}, {14, 35}, {12, 35}, {12, 34}},
        {GLN_SOLID, 1, 1}});

    input->setEcho(GFN_REQUEST_LOCATOR, echo);

    EXPECT_EQ("\x1b*m3a11B\x1b*pfb12,34 13,34 12,35 13,35Z"
        "\x1b*pA\x1b*m2a1B", stream->output);
}

TEST_P(TestHp239xLocatorEcho, erasesACollapsedRectangleWithTheSamePixels)
{
    gks::InputPrompt prompt = locator();
    prompt.promptEchoType = 5;
    ASSERT_TRUE(input->begin(prompt));
    gks::InputEcho echo{{10, 13, 30, 35}};
    echo.paths.push_back({{{12, 34}, {12, 34}, {12, 35}, {12, 35}, {12, 34}},
        {GLN_SOLID, 1, 1}});
    stream->output.clear();
    input->setEcho(GFN_REQUEST_LOCATOR, echo);
    const std::string drawn = stream->output;
    stream->output.clear();

    input->setEcho(GFN_REQUEST_LOCATOR, std::nullopt);

    EXPECT_EQ(drawn, stream->output);
    EXPECT_NE(std::string::npos, drawn.find("\x1b*pfb12,34 12,35Z"));
}

INSTANTIATE_TEST_SUITE_P(Hp239x, TestHp239xLocatorEcho,
    testing::Values(GWSTYPE_HP2393A, GWSTYPE_HP2397A));

class TestHp239xGks : public TestGKSOpen, public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 31;
    Hp2393aStream *stream = nullptr;
    bool opened = false;
    bool active = false;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *address)
        {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return GetParam() == GWSTYPE_HP2393A
                ? gks::openHp2393aWithSink(std::move(sink))
                : gks::openHp2397aWithSink(std::move(sink));
        });
        const Gint status = gopenws(wsId, nullptr, GetParam());
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        stream->output.clear();
    }

    void TearDown() override
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    Gint setLayers(Ghp239xlayer alpha, Ghp239xlayer graphics)
    {
        const Ghp239xlayers request{alpha, graphics};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_HP239X_SET_LAYERS, &input, 0, nullptr, nullptr);
    }

    Gint writeRaster(const Ghp239xrasterwrite &request)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_HP239X_WRITE_RASTER, &input, 0, nullptr, nullptr);
    }

    void seedAreaPattern()
    {
        Gint colors[64]{};
        for (Gint i = 0; i < 64; ++i)
        {
            colors[i] = i % 4 < 2 ? 1 : 0;
        }
        const Gptbundl tile{{8, 8}, colors};
        Gpoint reference{0, 0};
        Gpoint size{0.08f, 0.08f};
        ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, 64, &tile));
        ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
        ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
        Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(4, box));
        stream->output.clear();
    }

    Gint programLine(Gint type, Gint mask, Gint repeat)
    {
        const Ghp239xlinepattern pattern{type, mask, repeat};
        Gescin input{};
        input.workstation = {wsId, &pattern, sizeof(pattern)};
        return gescape(GESC_HP239X_SET_LINE_PATTERN, &input, 0, nullptr, nullptr);
    }

    void line(Gfloat y)
    {
        Gpoint points[]{{0.1f, y}, {0.8f, y}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }
};

TEST_P(TestHp239xGks, reportsTheAdditionalPresetLineTypes)
{
    Gint types[8]{};
    Glnfac facilities{};
    facilities.types = {0, types};
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqlinefacil(GetParam(), 8, &count, &facilities));

    ASSERT_EQ(8, count);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
        GLN_HP239X_PRESET_2, GLN_HP239X_PRESET_3, GLN_HP239X_PRESET_6, GLN_HP239X_PRESET_7}),
        (std::vector<Gint>(types, types + count)));
}

TEST_P(TestHp239xGks, selectsTheIndividualFirmwareLineMask)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP239X_PRESET_7));

    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("10B\x1b*pfa10,20 80,20Z"));
}

TEST_P(TestHp239xGks, reusesTheSameFirmwareLineMask)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP239X_PRESET_6));
    ASSERT_NO_FATAL_FAILURE(line(0.2f));
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(line(0.3f));

    EXPECT_EQ("\x1b*pfa10,30 80,30Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_P(TestHp239xGks, selectsTheBundledFirmwareLineMask)
{
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    const Glnbundl lineBundle{GLN_HP239X_PRESET_3, 1, 1};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(wsId, 2, &lineBundle));
    ASSERT_EQ(GERROR_NONE, gsetlineind(2));

    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("6B\x1b*pfa10,20 80,20Z"));
}

TEST_P(TestHp239xGks, programsTheMaskOnlyOnceForConsecutiveLines)
{
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP239X_PRESET_7, 170, 3));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP239X_PRESET_7));
    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    ASSERT_NO_FATAL_FAILURE(line(0.3f));

    const std::size_t first = stream->output.find("170 3C");
    ASSERT_NE(std::string::npos, first);
    EXPECT_EQ(std::string::npos, stream->output.find("170 3C", first + 1));
}

TEST_P(TestHp239xGks, redrawsRetainedLinesAfterAMaskChange)
{
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP239X_PRESET_7, 170, 3));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP239X_PRESET_7));
    ASSERT_EQ(GERROR_NONE, gcreateseg(101));
    ASSERT_NO_FATAL_FAILURE(line(0.2f));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    stream->output.clear();
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP239X_PRESET_7, 204, 4));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, stream->output.find("204 4C"));
}

TEST_P(TestHp239xGks, preservesProgrammableDashPhaseWhenTheLineIsClipped)
{
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP239X_PRESET_7, 240, 2));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP239X_PRESET_7));
    Gpoint points[]{{-0.07f, 0.2f}, {0.30f, 0.2f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa9,20 17,20Z"));
}

TEST_P(TestHp239xGks, usesTheMatchingAreaRowInsteadOfProgrammingItAgain)
{
    ASSERT_NO_FATAL_FAILURE(seedAreaPattern());
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP239X_PRESET_7, 51, 1));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP239X_PRESET_7));

    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("3B\x1b*pfa10,20 80,20Z"));
}

TEST_P(TestHp239xGks, usesTheProgrammedLineWhenTheAreaRowPhaseDiffers)
{
    ASSERT_NO_FATAL_FAILURE(seedAreaPattern());
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP239X_PRESET_7, 204, 1));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP239X_PRESET_7));

    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    EXPECT_NE(std::string::npos, stream->output.find("204 1C"));
}

TEST_P(TestHp239xGks, reportsEachPresetAsAnEightByEightTile)
{
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqpatfacil(GetParam(), &count));

    ASSERT_EQ(9, count);
    for (Gint index = 2; index <= count; ++index)
    {
        SCOPED_TRACE(index);
        Gint indices[64]{};
        Gptbundl pattern{{}, indices};
        ASSERT_EQ(GERROR_NONE, ginqpredpatrep(GetParam(), index, 64, &pattern));
        EXPECT_EQ(8u, pattern.dimensions.x_dim);
        EXPECT_EQ(8u, pattern.dimensions.y_dim);
        EXPECT_NE(indices + 64, std::find(indices, indices + 64, 1));
    }
}

TEST_P(TestHp239xGks, usesTheNativeSelectorForAPhaseMatchingPresetTile)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(8));
    Gpoint reference{0, 0};
    Gpoint size{0.08f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, box));

    EXPECT_NE(std::string::npos, stream->output.find("9G\x1b*m10,10 90,90E"));
}

TEST_P(TestHp239xGks, appliesTheFirmwareHatchWithTheSelectedPen)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHATCH));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(1));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(GetParam() == GWSTYPE_HP2397A ? 3 : 1));
    Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, box));

    EXPECT_NE(std::string::npos, stream->output.find("3G\x1b*m10,10 90,90E"));
}

TEST_P(TestHp239xGks, selectsAllTwelveNativeLabelOrigins)
{
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gpoint anchor{0.5f, 0.5f};
    const Gtxhor columns[]{GAH_LEFT, GAH_CENTER, GAH_RIGHT};
    const Gtxver rows[]{GAV_BOTTOM, GAV_HALF, GAV_TOP, GAV_BASE};
    const Gint origins[][4]{{1, 2, 3, 0}, {4, 5, 6, 10}, {7, 8, 9, 11}};

    for (std::size_t column = 0; column < 3; ++column)
    {
        for (std::size_t row = 0; row < 4; ++row)
        {
            SCOPED_TRACE(origins[column][row]);
            Gtxalign alignment{columns[column], rows[row]};
            ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
            stream->output.clear();
            ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
            const std::string command = std::to_string(origins[column][row]) + "Q\x1b*pfa50,50Z\x1b*lAB\r";
            EXPECT_NE(std::string::npos, stream->output.find(command));
        }
    }
}

TEST_P(TestHp239xGks, reportsTheNativeBaselineAndConcatenation)
{
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gtxalign alignment{GAH_CENTER, GAV_BASE};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gpoint anchor{0.5f, 0.5f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.43f, extent.corner_1.x);
    EXPECT_FLOAT_EQ(0.48f, extent.corner_1.y);
    EXPECT_FLOAT_EQ(0.50f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.50f, extent.concat.y);
}

TEST_P(TestHp239xGks, selectsAndReusesTheNativeSlant)
{
    Gtxfp font{GTXF_HP239X_SLANTED, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gpoint anchor{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    const std::string first = stream->output;
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, first.find("o1Q"));
    EXPECT_EQ("\x1b*pfa50,50Z\x1b*lAB\r", stream->output);
}

TEST_P(TestHp239xGks, restoresUprightTextAfterASlantedLabel)
{
    Gtxfp font{GTXF_HP239X_SLANTED, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gpoint anchor{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    font.font = 1;
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*mP"));
}

TEST_P(TestHp239xGks, includesNativeSlantOverhangInTextExtents)
{
    Gtxfp font{GTXF_HP239X_SLANTED, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gpoint anchor{0.5f, 0.5f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.64f, extent.concat.x);
    EXPECT_NEAR(0.67567f, extent.corner_3.x, 0.00002f);
}

INSTANTIATE_TEST_SUITE_P(Hp239x, TestHp239xGks,
    testing::Values(GWSTYPE_HP2393A, GWSTYPE_HP2397A));

TEST_P(TestHp239xGks, selectsTheDisplayLayersIndependently)
{
    const Ghp239xlayer alpha = GHP239X_SHOW_LAYER;
    const Ghp239xlayer graphics = GHP239X_HIDE_LAYER;

    ASSERT_EQ(GERROR_NONE, setLayers(alpha, graphics));

    EXPECT_EQ("\x1b*dE\x1b*dD", stream->output);
}

TEST_P(TestHp239xGks, suppressesAnUnchangedLayer)
{
    ASSERT_EQ(GERROR_NONE, setLayers(GHP239X_HIDE_LAYER, GHP239X_KEEP_LAYER));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, setLayers(GHP239X_HIDE_LAYER, GHP239X_KEEP_LAYER));

    EXPECT_TRUE(stream->output.empty());
}

class TestHp239xConfiguredRaster : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestHp239xConfiguredRaster() : TestTerminalCapture(GetParam(), false, "raster=640:") {}
};

TEST_P(TestHp239xConfiguredRaster, selectsTheDeclaredHighRasterAtOpen)
{
    const std::string command = "\x1b*d0 0 639 399y";

    const terminal_test::TerminalBytes output = readOutput();

    EXPECT_EQ(0u, output.bytes.find(command));
}

INSTANTIATE_TEST_SUITE_P(HighRaster, TestHp239xConfiguredRaster,
    testing::Values(GWSTYPE_HP2393A, GWSTYPE_HP2397A));

TEST_P(TestHp239xGks, preservesTheTopToBottomOrderOfWrittenIndices)
{
    const Gint bright = GetParam() == GWSTYPE_HP2393A ? 1 : 6;
    const std::array<Gint, 2> pixels{bright, 0};
    const Ghp239xrasterwrite request{{20, 30}, {1, 2}, pixels.data(), 2};
    const Gpoint first{0.2f, 0.3f};
    const Gpoint second{0.2f, 0.29f};
    Gint sample = -1;

    ASSERT_EQ(GERROR_NONE, writeRaster(request));

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &first, &sample));
    EXPECT_EQ(bright, sample);
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &second, &sample));
    EXPECT_EQ(0, sample);
}

TEST_P(TestHp239xGks, rejectsAnInvalidIndexBeforeWriting)
{
    const std::array<Gint, 2> pixels{1, 8};
    const Ghp239xrasterwrite request{{20, 30}, {1, 2}, pixels.data(), 2};

    const Gint status = writeRaster(request);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_TRUE(stream->output.empty());
}

class TestHp239xNationalLabel : public TestGKSOpen, public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 31;
    static constexpr const char *pound = "\xc2\xa3";
    Gpoint anchor{0.5f, 0.5f};

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        std::string name = test->name();
        std::replace(name.begin(), name.end(), '/', '-');
        path = std::filesystem::temp_directory_path() / ("gks-hp239x-" + name + ".tmp");
        const std::string connection = "graphics=uk:" + path.string();
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GetParam()));
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        Gtxfp font{1, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    }

    void TearDown() override
    {
        close();
        std::error_code error;
        std::filesystem::remove(path, error);
        EXPECT_FALSE(error);
        TestGKSOpen::TearDown();
    }

    void close()
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
            opened = false;
        }
    }

    std::string commandStream() const
    {
        std::ifstream stream(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

private:
    std::filesystem::path path;
    bool opened = false;
    bool active = false;
};

TEST_P(TestHp239xNationalLabel, encodesTheBritishPoundInTheGraphicsLabel)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, pound));
    close();

    EXPECT_NE(std::string::npos, commandStream().find("\x1b*l#\r"));
}

TEST_P(TestHp239xNationalLabel, reportsTheNativeExtentOfOneNationalGlyph)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, pound, &extent));

    EXPECT_FLOAT_EQ(0.57f, extent.concat.x);
}

TEST_P(TestHp239xNationalLabel, fallsBackWhenTheTerminalWouldSubstituteAnAsciiGlyph)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "#"));
    close();

    EXPECT_EQ(std::string::npos, commandStream().find("\x1b*l"));
}

INSTANTIATE_TEST_SUITE_P(Hp239x, TestHp239xNationalLabel,
    testing::Values(GWSTYPE_HP2393A, GWSTYPE_HP2397A));

class TestHp2393aRequest : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    gks::RequestInput *input = nullptr;
    const Glimit area{0, 511, 0, 389};

    void open(bool hil = false)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        stream->replies = {"+00000,+00000,+00511,+00389,00002.,00002.\r",
            hil ? "1\r" : "0\r"};
        workstation = gks::openHp2393aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
        input = workstation->requestInput();
        ASSERT_NE(nullptr, input);
        stream->output.clear();
    }

    void SetUp() override { ASSERT_NO_FATAL_FAILURE(open()); }
};

TEST_F(TestHp2393aRequest, positionsTheCursorBeforeAnEchoedWait)
{
    const gks::InputPrompt prompt{GECHO, area, {}, GFN_REQUEST_LOCATOR,
        false, GREQUEST, Gpoint{12, 34}};

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ("\x1b*d12,34O\x1b*s4^\x11", stream->output);
}

TEST_F(TestHp2393aRequest, receivesTheFragmentedPositionBeforeItsTrigger)
{
    stream->replies = {"+00012,", "+00034,065\r"};
    ASSERT_TRUE(input->begin({GECHO, area}));

    const gks::InputEvent position = input->read();
    const gks::InputEvent trigger = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(12, position.position.x);
    EXPECT_EQ(34, position.position.y);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
}

TEST_F(TestHp2393aRequest, finishesAStrokeWithAPrintablePeriod)
{
    stream->replies = {"+00012,+00034,065\r", "+00013,+00035,046\r"};
    ASSERT_TRUE(input->begin({GECHO, area, {}, GFN_REQUEST_STROKE}));

    const gks::InputEvent first = input->read();
    const gks::InputEvent last = input->read();
    const gks::InputEvent trigger = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, first.kind);
    EXPECT_EQ(gks::InputEventKind::Position, last.kind);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
}

TEST_F(TestHp2393aRequest, restoresTheTerminalAfterCancelingACursorWait)
{
    ASSERT_TRUE(input->begin({GECHO, area}));
    stream->replies = {"\x03"};
    stream->output.clear();

    const gks::InputEvent event = input->read();
    input->end();

    EXPECT_EQ(gks::InputEventKind::Break, event.kind);
    EXPECT_EQ("\x1b*dL", stream->output);
}

TEST_F(TestHp2393aRequest, readsPositionWithoutTurningOnTheCursorWhenEchoIsOff)
{
    stream->replies = {"A", "+00012,+00034\r"};
    ASSERT_TRUE(input->begin({GNOECHO, area}));

    const gks::InputEvent position = input->read();
    input->end();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ("\x1b*dL\x1b*s3^\x11\r", stream->output);
}

TEST_F(TestHp2393aRequest, leavesChoiceKeysForSharedInputDecoding)
{
    stream->replies = {"2"};
    ASSERT_TRUE(input->begin({GNOECHO, area, {}, GFN_REQUEST_CHOICE}));

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Key, event.kind);
    EXPECT_EQ('2', event.key);
}
}

namespace
{
class TestHp2393aHil : public TestHp2393aRequest
{
protected:
    void SetUp() override { ASSERT_NO_FATAL_FAILURE(open(true)); }
};

TEST_F(TestHp2393aHil, receivesTheDocumentedPeripheralPick)
{
    stream->replies = {"+00105,+00040,128\r"};
    ASSERT_TRUE(input->begin({GECHO, area, {}, GFN_REQUEST_PICK}));

    const gks::InputEvent position = input->read();
    const gks::InputEvent trigger = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(105, position.position.x);
    EXPECT_EQ(40, position.position.y);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
}

class TestHp239xAccessoryCursor : public testing::TestWithParam<Gwstype>
{
protected:
    void open(bool attached)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        stream->replies = {"+00000,+00000,+00511,+00389,00002.,00002.\r", attached ? "1\r" : "0\r"};
        workstation = GetParam() == GWSTYPE_HP2393A
            ? gks::openHp2393aWithSink(std::move(sink), {}, true)
            : gks::openHp2397aWithSink(std::move(sink), {}, true);
        ASSERT_TRUE(workstation);
        input = workstation->requestInput();
        ASSERT_NE(nullptr, input);
        stream->output.clear();
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    gks::RequestInput *input = nullptr;
    const Glimit area{0, 511, 0, 389};
};

TEST_P(TestHp239xAccessoryCursor, waitsForThePositioningDevice)
{
    ASSERT_NO_FATAL_FAILURE(open(true));

    ASSERT_TRUE(input->begin({GECHO, area}));

    EXPECT_EQ("\x1b*s33^\x11", stream->output);
}

TEST_P(TestHp239xAccessoryCursor, deliversTheDocumentedPositionBeforeTheClick)
{
    ASSERT_NO_FATAL_FAILURE(open(true));
    ASSERT_TRUE(input->begin({GECHO, area}));
    stream->replies = {"+00105,", "+00040,128\r"};

    const gks::InputEvent position = input->read();
    const gks::InputEvent trigger = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(105, position.position.x);
    EXPECT_EQ(40, position.position.y);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
}

TEST_P(TestHp239xAccessoryCursor, usesKeyboardWaitWithoutTheDevice)
{
    ASSERT_NO_FATAL_FAILURE(open(false));

    ASSERT_TRUE(input->begin({GECHO, area}));

    EXPECT_EQ("\x1b*s4^\x11", stream->output);
}

TEST_P(TestHp239xAccessoryCursor, neverTurnsOnTheGraphicsCursorWithEchoOff)
{
    ASSERT_NO_FATAL_FAILURE(open(true));

    ASSERT_TRUE(input->begin({GNOECHO, area}));

    EXPECT_EQ("\x1b*dL", stream->output);
}

TEST_P(TestHp239xAccessoryCursor, displaysMessagesOnTheTerminalStatusLine)
{
    ASSERT_NO_FATAL_FAILURE(open(false));

    ASSERT_TRUE(workstation->message("Drawing"));

    EXPECT_EQ("\x1b&j7LDrawing", stream->output);
}

TEST_P(TestHp239xAccessoryCursor, restoresTheCallerMessageAfterTextInput)
{
    ASSERT_NO_FATAL_FAILURE(open(false));
    ASSERT_TRUE(workstation->message("Ready"));
    ASSERT_TRUE(input->begin({GECHO, area, "initial", GFN_REQUEST_STRING}));
    stream->output.clear();

    input->end();

    EXPECT_EQ("\x1b&j5LReady", stream->output);
}

TEST_P(TestHp239xAccessoryCursor, turnsAnExistingTouchFieldIntoAChoice)
{
    ASSERT_NO_FATAL_FAILURE(open(true));
    ASSERT_TRUE(input->begin({GECHO, area, {}, GFN_REQUEST_CHOICE}));
    stream->replies = {"\x1b", "-zg", "c5Q"};

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Key, event.kind);
    EXPECT_EQ('3', event.key);
}

TEST_P(TestHp239xAccessoryCursor, ignoresTheReleaseOfAnExistingTouchField)
{
    ASSERT_NO_FATAL_FAILURE(open(true));
    ASSERT_TRUE(input->begin({GECHO, area, {}, GFN_REQUEST_CHOICE}));
    stream->replies = {"\x1b-zgc6Q", "4"};

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Key, event.kind);
    EXPECT_EQ('4', event.key);
}

INSTANTIATE_TEST_SUITE_P(Hp239x, TestHp239xAccessoryCursor,
    testing::Values(GWSTYPE_HP2393A, GWSTYPE_HP2397A));

class TestHp239xContourFill : public TestHp239xAccessoryCursor
{
protected:
    void SetUp() override { ASSERT_NO_FATAL_FAILURE(open(false)); }

    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    gks::FillArea area{{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}, {0.25f, 0.75f},
        {0.25f, 0.25f}, {0.4f, 0.4f}, {0.6f, 0.4f}, {0.6f, 0.6f}, {0.4f, 0.6f},
        {0.4f, 0.4f}, {0.25f, 0.25f}}, {}, GSOLID, 1, 1};
};

TEST_P(TestHp239xContourFill, usesSeparateLoopsForTheOuterContourAndHole)
{
    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos,
        stream->output.find("\x1b*pfas25,25 75,25 75,75 25,75a40,40 60,40 60,60 40,60T"));
}

TEST_P(TestHp239xContourFill, usesSpansWhenAnEdgeHasToBeClipped)
{
    area.clip = Glimit{0.45f, 0.9f, 0, 1};

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*pfas"));
}

TEST_P(TestHp239xContourFill, disablesTheIndependentBoundaryOnlyOnTheColorModel)
{
    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    const std::size_t end = stream->output.find("\x1b*pfas");
    ASSERT_NE(std::string::npos, end);
    EXPECT_EQ(GetParam() == GWSTYPE_HP2397A,
        stream->output.substr(0, end).find_first_of("hH") != std::string::npos);
}

INSTANTIATE_TEST_SUITE_P(Hp239x, TestHp239xContourFill,
    testing::Values(GWSTYPE_HP2393A, GWSTYPE_HP2397A));

TEST(TestHp2393aHilProbe, selectsAsciiForAnAttachedPositioningDevice)
{
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    const Hp2393aStream *stream = sink.get();
    sink->duplex = true;
    sink->replies = {"+00000,+00000,+00511,+00389,00002.,00002.\r", "1\r"};

    const std::unique_ptr<gks::Workstation> workstation = gks::openHp2393aWithSink(std::move(sink));

    ASSERT_TRUE(workstation);
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*s32^\x11\r"));
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*j0E"));
}

TEST_F(TestHp2393aRequest, retainsKeyboardSelectWithoutAPeripheral)
{
    stream->replies = {"+00012,+00034,128\r"};
    ASSERT_TRUE(input->begin({GECHO, area}));

    const gks::InputEvent position = input->read();
    const gks::InputEvent trigger = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
}
}

namespace
{
TEST_F(TestHp2393aRequest, rearmsAnEchoedEventAfterGraphicsOutput)
{
    ASSERT_EQ(0, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GECHO));
    ASSERT_EQ(gks::InputEventKind::Idle, input->poll().kind);
    const std::vector<Gpoint> line{{0, 0}, {1, 1}};
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    workstation->polyline(line, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Idle, event.kind);
    EXPECT_EQ("\x1b*s4^\x11", stream->output);
}

TEST_F(TestHp2393aRequest, sendsOnePositionQueryPerPendingSample)
{
    ASSERT_EQ(0, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);
    ASSERT_EQ(gks::InputEventKind::Idle, input->poll().kind);
    ASSERT_NE(std::string::npos, stream->output.find("\x1b*s3^\x11"));
    stream->output.clear();
    input->selectPollDevice(GFN_REQUEST_LOCATOR);

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Idle, event.kind);
    EXPECT_TRUE(stream->output.empty());
}
}

namespace
{
TEST_F(TestHp2393aText, usesStrokesPastTheCenteredLabelBuffer)
{
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    stream = sink.get();
    sink->duplex = true;
    sink->replies = {"+00000,+00000,+00639,+00399,00003.,00003.,\r", "0\r"};
    workstation = gks::openHp2393aWithSink(std::move(sink));
    ASSERT_TRUE(workstation);
    const Gtran wide{{0, 1, 0, 0.5f}, {0, 639, 0, 399}};
    label.string.assign(74, 'A');
    label.alignment.hor = GAH_CENTER;
    label.anchor = {0.5f, 0.25f};
    label.base = {7.0f / 639, 0};
    label.up = {0, 7.0f / 639};
    stream->output.clear();

    workstation->drawText(label, wide);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*l"));
}

TEST_F(TestHp2393aType, reportsTheSupportedFillInteriors)
{
    Gflinter supported[4]{};
    Gflfac facilities{};
    facilities.interiors = supported;
    Gint count = 0;

    const Gint status = ginqfillfacil(GWSTYPE_HP2393A, 0, &count, &facilities);

    ASSERT_EQ(0, status);
    ASSERT_EQ(4, facilities.n_interiors);
    Gflinter *const end = facilities.interiors + facilities.n_interiors;
    EXPECT_NE(end, std::find(facilities.interiors, end, GSOLID));
    EXPECT_NE(end, std::find(facilities.interiors, end, GPATTERN));
}
}

namespace
{
class TestHp2397a : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    void open(std::deque<std::string> replies = {}, bool duplex = false,
        gks::hp2393a::StatusFormat format = {})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = duplex;
        stream->replies = std::move(replies);
        workstation = gks::openHp2397aWithSink(std::move(sink), format);
        ASSERT_TRUE(workstation);
    }

    void SetUp() override { ASSERT_NO_FATAL_FAILURE(open()); }
};

TEST_F(TestHp2397a, enablesTheNativeGraphicsDisplay)
{
    EXPECT_EQ(0u, stream->output.find("\x1b*dC"));
}

TEST_F(TestHp2397a, initializesTheSystemPalette)
{
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*v0pR"));
}

class TestHp2397aType : public TestGKSOpen {};

TEST_F(TestHp2397aType, registersAnOutputInputWorkstation)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_HP2397A, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestHp2397aType, advertisesEightColorMixes)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_HP2397A, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GCOLOR, facilities.coavail);
    EXPECT_EQ(8, facilities.colors);
}

TEST_F(TestHp2397aType, advertisesTheNativeDefaultRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_HP2397A, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(390, size.raster.y);
}
}

namespace
{
class TestHp2397aRaster : public TestHp2397a, public testing::WithParamInterface<bool> {};

TEST_P(TestHp2397aRaster, adoptsTheReportedRaster)
{
    const bool high = GetParam();
    const char *reply = high ? "+00000,+00000,+00639,+00399,00003.,00003.,"
        : "+00000,+00000,+00511,+00389,00002.,00002.";

    ASSERT_NO_FATAL_FAILURE(open({reply, "\r\n"}, true, {"\r\n", false}));
    const std::optional<Gipoint> raster = workstation->rasterSize();

    ASSERT_TRUE(raster);
    EXPECT_EQ(high ? 640 : 512, raster->x);
    EXPECT_EQ(high ? 400 : 390, raster->y);
}

INSTANTIATE_TEST_SUITE_P(RasterModes, TestHp2397aRaster, testing::Bool());

TEST_F(TestHp2397a, usesTheConfiguredStatusHandshake)
{
    ASSERT_NO_FATAL_FAILURE(open({"+00000,+00000,+00639,+00399,00003.,00003.,\x1e"},
        true, {"\x1e", true}));

    EXPECT_EQ(0u, stream->output.find("\x1b*s5^\x11\r"));
}

TEST_F(TestHp2397a, usesTheDefaultRasterWithoutAStatusChannel)
{
    const std::optional<Gipoint> raster = workstation->rasterSize();

    ASSERT_TRUE(raster);
    EXPECT_EQ(512, raster->x);
    EXPECT_EQ(390, raster->y);
}

TEST_F(TestHp2397aType, allowsTheReportedHighRasterViewport)
{
    gks::setWorkstationFactoryForTest([]([[maybe_unused]] const Gconn *connection)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = true;
        sink->replies = {"+00000,+00000,+00639,+00399,00003.,00003.,\r"};
        return gks::openHp2397aWithSink(std::move(sink));
    });
    const Gint opened = gopenws(1, nullptr, GWSTYPE_HP2397A);
    gks::setWorkstationFactoryForTest({});
    ASSERT_EQ(0, opened);
    Glimit viewport{512, 639, 390, 399};

    const Gint status = gsetwsviewport(1, &viewport);

    EXPECT_EQ(0, status);

    EXPECT_EQ(0, gclosews(1));
}
}

namespace
{
class TestHp2397aOpen : public TestHp2397aType
{
protected:
    static constexpr Gint wsId = 17;
    Hp2393aStream *stream = nullptr;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2397aType::SetUp());
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return gks::openHp2397aWithSink(std::move(sink));
        });
        const Gint opened = gopenws(wsId, nullptr, GWSTYPE_HP2397A);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, opened);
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
        TestHp2397aType::TearDown();
    }
};

class TestHp2397aPalette : public TestHp2397aOpen
{
protected:
    Gint select(Gint bank, const Gcobundl *colors = nullptr)
    {
        const Ghp2397apalette request{bank, colors};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_HP2397A_SELECT_PALETTE, &input, 0, nullptr, nullptr);
    }

    std::array<Gcobundl, 8> colors{{
        {0, 0, 0}, {0.2f, 0.9f, 0}, {1, 1, 1}, {0, 0, 1},
        {1, 0, 0}, {1, 0, 1}, {0, 1, 1}, {1, 1, 0}
    }};
};

TEST_F(TestHp2397aPalette, loadsTheSelectedNativeBankThenTargetsSystemMixes)
{
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, select(3, colors.data()));

    EXPECT_EQ(0u, stream->output.find("\x1b*v3P"));
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*v0m.33a1b0c1I"));
    EXPECT_EQ(stream->output.size() - 9, stream->output.rfind("\x1b*vL\x1b*v0P"));
}

TEST_F(TestHp2397aPalette, reportsTheRealizedColorOfTheSelectedBank)
{
    ASSERT_EQ(GERROR_NONE, select(3, colors.data()));
    Gcobundl result{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 1, GREALIZED, &result));

    EXPECT_FLOAT_EQ(1.0f / 3, result.red);
    EXPECT_FLOAT_EQ(1.0f, result.green);
    EXPECT_FLOAT_EQ(0.0f, result.blue);
}

TEST_F(TestHp2397aPalette, restoresThePreviousSystemColors)
{
    Gcobundl previous{0.3f, 0.1f, 0.8f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &previous));
    ASSERT_EQ(GERROR_NONE, select(3, colors.data()));
    Gcobundl result{};

    ASSERT_EQ(GERROR_NONE, select(0));

    ASSERT_EQ(GERROR_NONE, ginqcolorrep(wsId, 1, &result));
    EXPECT_FLOAT_EQ(previous.red, result.red);
    EXPECT_FLOAT_EQ(previous.green, result.green);
    EXPECT_FLOAT_EQ(previous.blue, result.blue);
}

TEST_F(TestHp2397aPalette, loadsAKnownBankWithoutDownloadingItAgain)
{
    ASSERT_EQ(GERROR_NONE, select(3, colors.data()));
    ASSERT_EQ(GERROR_NONE, select(0));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, select(3));

    EXPECT_EQ("\x1b*v3pL\x1b*v0P", stream->output);
}

TEST_F(TestHp2397a, writesOneQuantizedSystemPaletteEntry)
{
    stream->output.clear();

    workstation->setColor(3, {0.2f, 0.7f, 1.0f});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*v0m.33a.66b1c3I", stream->output);
}

TEST_F(TestHp2397a, suppressesAnUnchangedRealizedPaletteEntry)
{
    workstation->setColor(3, {0.2f, 0.7f, 1.0f});
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->setColor(3, {0.25f, 0.69f, 0.95f});
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHp2397a, recoversTheDesiredPaletteAfterAPartialWrite)
{
    stream->failNextWrite = true;
    workstation->setColor(3, {0.2f, 0.7f, 1.0f});
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*v0m.33a.66b1c3I"));
}

TEST_F(TestHp2397a, keepsPaletteWritesIndependentForOpenWorkstations)
{
    workstation->setColor(3, {0.2f, 0.7f, 1.0f});
    ASSERT_TRUE(workstation->update());
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    Hp2393aStream *secondStream = sink.get();
    std::unique_ptr<gks::Workstation> second = gks::openHp2397aWithSink(std::move(sink));
    ASSERT_TRUE(second);
    secondStream->output.clear();

    second->setColor(3, {0.2f, 0.7f, 1.0f});
    ASSERT_TRUE(second->update());

    EXPECT_EQ("\x1b*v0m.33a.66b1c3I", secondStream->output);
}

TEST_F(TestHp2397aType, reportsTheFactoryPaletteIndexOrder)
{
    const std::array<Gcobundl, 8> expected{{
        {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0},
        {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}
    }};
    std::array<Gcobundl, 8> result{};

    for (Gint index = 0; index < static_cast<Gint>(result.size()); ++index)
    {
        ASSERT_EQ(GERROR_NONE, ginqpredcolorrep(GWSTYPE_HP2397A, index, &result[index]));
    }

    for (std::size_t index = 0; index < result.size(); ++index)
    {
        EXPECT_FLOAT_EQ(expected[index].red, result[index].red) << index;
        EXPECT_FLOAT_EQ(expected[index].green, result[index].green) << index;
        EXPECT_FLOAT_EQ(expected[index].blue, result[index].blue) << index;
    }
}

class TestHp2397aColorInquiry : public TestHp2397aOpen,
    public testing::WithParamInterface<bool> {};

TEST_P(TestHp2397aColorInquiry, reportsTheRequestedRepresentation)
{
    Gcobundl requested{0.2f, 0.7f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &requested));
    const bool realized = GetParam();
    Gcobundl result{};

    const Gint status = ginqcolorrepvalue(wsId, 3, realized ? GREALIZED : GSET, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(realized ? 1.0f / 3 : requested.red, result.red);
    EXPECT_FLOAT_EQ(realized ? 2.0f / 3 : requested.green, result.green);
    EXPECT_FLOAT_EQ(requested.blue, result.blue);
}

INSTANTIATE_TEST_SUITE_P(Representations, TestHp2397aColorInquiry, testing::Bool());
}

namespace
{
TEST(TestHp2397aColorStatus, readsTheMixedFieldMaskInWireOrder)
{
    Hp2393aStream stream;
    stream.duplex = true;
    stream.replies = {"1,1,0,+00000,1.0000,", "0.0000,0.0000\r"};

    const std::optional<gks::hp2397a::ColorStatus> status =
        gks::hp2397a::readColorStatus(stream, 31, 1, 0);

    ASSERT_TRUE(status);
    EXPECT_EQ(true, status->defined);
    EXPECT_EQ(true, status->loaded);
    EXPECT_EQ(false, status->usesHsl);
    EXPECT_EQ(0, status->loadedIndex);
    ASSERT_TRUE(status->rgb);
    EXPECT_FLOAT_EQ(1, status->rgb->red);
    EXPECT_FLOAT_EQ(0, status->rgb->green);
    EXPECT_FLOAT_EQ(0, status->rgb->blue);
}

TEST(TestHp2397aColorStatus, sendsAHandshakedRgbQuery)
{
    Hp2393aStream stream;
    stream.duplex = true;
    stream.replies = {"1.0000,0.0000,0.0000\r"};

    const std::optional<gks::hp2397a::ColorStatus> status =
        gks::hp2397a::readColorStatus(stream, 16, 1, 0);

    ASSERT_TRUE(status);
    EXPECT_EQ("\x1b*v16 1 0^\x11\r", stream.output);
}

TEST(TestHp2397aColorStatus, rejectsAComponentOutsideTheDeviceRange)
{
    Hp2393aStream stream;
    stream.duplex = true;
    stream.replies = {"1.0001,0.0000,0.0000\r"};

    const std::optional<gks::hp2397a::ColorStatus> status =
        gks::hp2397a::readColorStatus(stream, 16, 1, 0);

    EXPECT_FALSE(status);
}

TEST(TestHp2397aColorStatus, readsHslWithTheConfiguredReplyTerminator)
{
    Hp2393aStream stream;
    stream.duplex = true;
    stream.replies = {"0.2500,1.0000,0.5000\x1e"};

    const std::optional<gks::hp2397a::ColorStatus> status =
        gks::hp2397a::readColorStatus(stream, 32, 1, 0, {"\x1e", false});

    ASSERT_TRUE(status);
    ASSERT_TRUE(status->hsl);
    EXPECT_EQ((std::array<Gfloat, 3>{0.25f, 1, 0.5f}), *status->hsl);
}

TEST(TestHp2397aColorStatus, skipsTheExchangeOnAnOutputOnlyStream)
{
    Hp2393aStream stream;

    const std::optional<gks::hp2397a::ColorStatus> status =
        gks::hp2397a::readColorStatus(stream, 16, 1, 0);

    EXPECT_FALSE(status);
    EXPECT_TRUE(stream.output.empty());
}
}

namespace
{
class TestHp2397aVectors : public TestHp2397a
{
protected:
    void drawLine(Gint color)
    {
        workstation->polyline({{-0.5f, 0.5f}, {1.5f, 0.5f}}, transform,
            GLN_DASHED, color, 1, nullptr);
    }
};

TEST_F(TestHp2397aVectors, usesThePackedVectorCoordinatesWithAnIndexedPen)
{
    stream->output.clear();
    const Gtran device{{0, 400, 0, 350}, {0, 400, 0, 350}};
    const std::vector<Gpoint> points{{360, 180}, {348, 186}};

    workstation->polyline(points, device, GLN_SOLID, 4, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pia+(%4j4&Z"));
}


class TestHp2397aPrimaryPen : public TestHp2397aVectors,
    public testing::WithParamInterface<Gint> {};

TEST_P(TestHp2397aPrimaryPen, selectsTheIndexedPenForAClippedLine)
{
    const Gint index = GetParam();
    stream->output.clear();

    drawLine(index);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a" + std::to_string(index) + "x4B\x1b*pfa0,50 100,50Z",
        terminal_test::expandHpVectors(stream->output).bytes);
}

INSTANTIATE_TEST_SUITE_P(PaletteIndices, TestHp2397aPrimaryPen, testing::Range(0, 8));

TEST_F(TestHp2397aVectors, changesOnlyThePenWhenTheMixChanges)
{
    drawLine(3);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    drawLine(4);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m4X\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2397aVectors, retainsThePenAndPatternForAnotherLine)
{
    drawLine(3);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    drawLine(3);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2397aVectors, reselectsThePenAndPatternAfterAPartialWrite)
{
    stream->failNextWrite = true;
    drawLine(3);
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    drawLine(3);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*m2a3x4B\x1b*pfa0,50 100,50Z"));
}
}

namespace
{
TEST_F(TestHp2397aVectors, plotsTheDotWithTheIndexedPen)
{
    stream->output.clear();

    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform,
        nullptr, GMK_DOT, 1, 6, 0);
    ASSERT_TRUE(workstation->update());

    ASSERT_TRUE(drawn);
    EXPECT_EQ("\x1b*m2a6x11B\x1b*pfb50,50Z", stream->output);
}

TEST_F(TestHp2397aVectors, restoresOnlyTheLinePatternAfterAPoint)
{
    ASSERT_TRUE(workstation->drawMarker({0.5f, 0.5f}, transform,
        nullptr, GMK_DOT, 1, 6, 0));
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    drawLine(6);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2397aVectors, omitsAPointOutsideTheClipRectangle)
{
    const Glimit clip{0.6f, 1, 0, 1};

    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform,
        &clip, GMK_DOT, 1, 6, 0);

    EXPECT_FALSE(drawn);
}
}

namespace
{
class TestHp2397aText : public TestHp2397aVectors
{
protected:
    gks::Text label{{0.5f, 0.5f}, {0.07f, 0}, {0, 0.07f}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 6, 1, 0};
};

TEST_F(TestHp2397aText, sendsAColorLabelWithTheGraphicsTextPen)
{
    label.base = {0, 0.07f};
    label.up = {-0.07f, 0};
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*n6X\x1b*m2a1b1m2np1Q\x1b*pfa50,50Z\x1b*lAB\r", stream->output);
}

TEST_F(TestHp2397aText, preservesThePrimaryMixAcrossALabel)
{
    drawLine(3);
    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    drawLine(3);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2397aText, reportsTheRotatedNativeExtent)
{
    label.base = {0, 0.07f};
    label.up = {-0.07f, 0};
    Gextent extent{};

    const bool realized = workstation->textExtent(label, transform, extent);

    ASSERT_TRUE(realized);
    EXPECT_FLOAT_EQ(0.40f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(0.64f, extent.corner_3.y);
}

TEST_F(TestHp2397aText, rendersClippedTextAsStrokesWithThePrimaryPen)
{
    label.clip = Glimit{0.5f, 0.56f, 0.5f, 0.6f};
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("6x1B"));
    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*l"));
}
}

namespace
{
class TestHp2397aFill : public TestHp2397a
{
protected:
    gks::FillArea area{{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}},
        {}, GSOLID, 1, 5};

    void drawArea()
    {
        workstation->fillArea(area, transform);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2397aFill, fillsAPolygonWithoutAnAreaBoundary)
{
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a5xh1G\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aFill, usesHostSpansWhenAColorPolygonCrossesTheClip)
{
    area.clip = Glimit{0.5f, 1, 0, 1};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa50,"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfas"));
}

TEST_F(TestHp2397aFill, clearsWithTheBackgroundMix)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("\x1b*e0B\x1b*dA", stream->output);
}

TEST_F(TestHp2397aFill, retainsTheBoundaryAndPrimaryPenStateBetweenFills)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*pfas25,25 75,25 75,75T", stream->output);
}
}

namespace
{
class TestHp2397aPattern : public TestHp2397aFill
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2397aFill::SetUp());
        std::vector<Gint> colors(64, 2);
        for (std::size_t row = 0; row < 8; ++row)
        {
            colors[row * 8] = 6;
        }
        area.interior = GPATTERN;
        area.patternWidth = {0.08f, 0};
        area.patternHeight = {0, 0.08f};
        area.patternReference = {0.02f, 0};
        area.indexedPattern = std::make_shared<gks::IndexedPattern>(
            gks::IndexedPattern{{8, 8}, std::move(colors)});
        stream->output.clear();
    }
};

TEST_F(TestHp2397aPattern, downloadsAShiftedTileAndSelectsBothMixes)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m32 32 32 32 32 32 32 32D\x1b*m4a6x2yh2G"
        "\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aPattern, reusesTheTileAndBothPenMixes)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aPattern, restoresSolidFillModeAfterJam2)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    stream->output.clear();
    area.indexedPattern.reset();
    area.interior = GSOLID;
    area.colorIndex = 6;

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a1G\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aPattern, fallsBackForAThreeColorEightByEightTile)
{
    std::shared_ptr<gks::IndexedPattern> pattern =
        std::make_shared<gks::IndexedPattern>(*area.indexedPattern);
    pattern->colors[1] = 3;
    area.indexedPattern = pattern;

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfas"));
}

TEST_F(TestHp2397aType, exposesThePredefinedCheckerboard)
{
    Gint colors[64]{};
    Gptbundl pattern{{}, colors};

    const Gint status = ginqpredpatrep(GWSTYPE_HP2397A, 1, 64, &pattern);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(8, pattern.dimensions.x_dim);
    EXPECT_EQ(8, pattern.dimensions.y_dim);
    EXPECT_EQ(1, colors[0]);
    EXPECT_EQ(0, colors[1]);
}
}

namespace
{
class TestHp2397aDither : public TestHp2397aFill
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2397aFill::SetUp());
        area.interior = GPATTERN;
        area.patternWidth = {0.04f, 0};
        area.patternHeight = {0, 0.04f};
        area.indexedPattern = std::make_shared<gks::IndexedPattern>(gks::IndexedPattern{{4, 4},
            {0, 1, 0, 1, 3, 0, 3, 0, 0, 1, 0, 1, 3, 0, 3, 0}});
        stream->output.clear();
    }

    void useRedPreset()
    {
        area.indexedPattern = std::make_shared<gks::IndexedPattern>(gks::IndexedPattern{{4, 4},
            {0, 1, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 0}});
    }
};

TEST_F(TestHp2397aDither, selectsThePresetForTheExactRedDither)
{
    useRedPreset();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a8wh0G\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aDither, retainsTheIndexedPresetAcrossAPaletteChange)
{
    useRedPreset();
    ASSERT_NO_FATAL_FAILURE(drawArea());
    workstation->setColor(1, {0, 1, 0});
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aDither, restoresTheUserSelectorAfterAPreset)
{
    const std::shared_ptr<const gks::IndexedPattern> custom = area.indexedPattern;
    ASSERT_NO_FATAL_FAILURE(drawArea());
    useRedPreset();
    ASSERT_NO_FATAL_FAILURE(drawArea());
    area.indexedPattern = custom;
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m1W\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aDither, usesNativeDensitiesForMatchingIndices)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a.5,.25,0v1wh0G\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aDither, preservesTheDitherDefinitionBetweenFills)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2397aDither, usesHostSpansForAMismatchedPhase)
{
    area.patternReference = {0.01f, 0};

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pfb"));
    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*pfas"));
}

TEST_F(TestHp2397aDither, restoresTheSolidAreaSelection)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    area.indexedPattern.reset();
    area.interior = GSOLID;
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m5x1G\x1b*pfas25,25 75,25 75,75T", stream->output);
}
}

namespace
{
class TestHp2397aCells : public TestHp2397a
{
protected:
    const Gtran cellTransform{{0, 1, 0, 1}, {0, 16, 0, 16}};
    gks::CellArray cells{{{0.125f, 0.375f}, {0.375f, 0.125f}}, {1, 1}, 1, {7}, {}};

    void drawCells()
    {
        workstation->cellArray(cells, cellTransform);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2397aCells, emitsAnInclusiveColorRectangle)
{
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a7xh1g2,3 5,6E", stream->output);
}

TEST_F(TestHp2397aCells, writesCellRowsFromTopToBottom)
{
    cells.dimensions = {1, 2};
    cells.colors = {7, 2};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a7xh1g2,5 5,6E\x1b*m2x2,3 5,4E", stream->output);
}

TEST_F(TestHp2397aCells, writesMixZeroWithTheColorPen)
{
    cells.colors = {0};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a0xh1g2,3 5,6E", stream->output);
}

TEST_F(TestHp2397aCells, drawsASingleRowAsAVector)
{
    cells.rectangle.lr.y = 0.3125f;
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a7x1B\x1b*pfa2,6 5,6Z", stream->output);
}

TEST_F(TestHp2397aCells, clipsAPointCellAtTheHighRasterEdge)
{
    ASSERT_NO_FATAL_FAILURE(open({"+00000,+00000,+00639,+00399,00003.,00003.,\r"}, true));
    const Gtran raster{{0, 639, 0, 399}, {0, 639, 0, 399}};
    cells.rectangle = {{639, 399}, {641, 398}};
    stream->output.clear();

    workstation->cellArray(cells, raster);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a7x11B\x1b*pfb639,399Z", stream->output);
}
}

namespace
{
TEST_F(TestHp2397aCells, exposesDeterministicPixelInquiries)
{
    const bool supported = workstation->supportsPixelReadback();

    EXPECT_TRUE(supported);
}

TEST_F(TestHp2397aCells, readsClippedRowsInIndexOrder)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    cells.dimensions = {1, 2};
    cells.colors = {7, 2};
    cells.clip = Glimit{0.1875f, 1, 0, 1};
    Gint indices[2]{-1, -1};

    ASSERT_NO_FATAL_FAILURE(drawCells());
    const bool read = workstation->readPixels({3, 5}, {1, 2}, indices, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(7, indices[0]);
    EXPECT_EQ(2, indices[1]);
}

TEST_F(TestHp2397aCells, retainsWrittenIndicesAfterPaletteChanges)
{
    ASSERT_NO_FATAL_FAILURE(drawCells());
    workstation->setColor(7, {0.2f, 0.7f, 1});
    Gint index = -1;

    ASSERT_TRUE(workstation->update());
    const bool read = workstation->readPixels({2, 6}, {1, 1}, &index, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(7, index);
}

TEST_F(TestHp2397aCells, marksCoverageUnknownAfterAPartialWrite)
{
    ASSERT_NO_FATAL_FAILURE(drawCells());
    stream->failNextWrite = true;
    cells.colors = {2};
    Gint index = -1;

    workstation->cellArray(cells, cellTransform);
    ASSERT_FALSE(workstation->update());
    const bool read = workstation->readPixels({2, 6}, {1, 1}, &index, 1);

    EXPECT_FALSE(read);
}

TEST_F(TestHp2397aOpen, readsTheClearedBackgroundIndexThroughGks)
{
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    const Gpoint point{0.5f, 0.5f};
    Gint index = -1;

    const Gint status = ginqpixel(wsId, &point, &index);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0, index);
}
}

namespace
{
TEST_F(TestHp2397aOpen, readsTheReplayedCellAtTheNewViewport)
{
    Glimit viewport{0, 16, 0, 16};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Grect rectangle{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim size{1, 1};
    Gint mix = 5;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &size, &mix));
    viewport = {0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint point{0.5f, 0.5f};
    Gint index = -1;

    const Gint status = ginqpixel(wsId, &point, &index);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(5, index);
}
}

namespace
{
class TestHp2397aInput : public TestHp2397a
{
protected:
    gks::RequestInput *input = nullptr;
    const Glimit echoArea{0, 511, 0, 389};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(open({"+00000,+00000,+00511,+00389,00002.,00002.\r", "1\r"},
            true));
        input = workstation->requestInput();
        ASSERT_NE(nullptr, input);
    }
};

TEST_F(TestHp2397aInput, enablesAsciiForAnAttachedHpHilDevice)
{
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*j0E"));
}

TEST_F(TestHp2397aInput, decodesAFragmentedHilPick)
{
    stream->replies = {"+00105,", "+00040,128\r"};
    ASSERT_TRUE(input->begin({GECHO, echoArea, {}, GFN_REQUEST_PICK}));

    const gks::InputEvent position = input->read();
    const gks::InputEvent trigger = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(105, position.position.x);
    EXPECT_EQ(40, position.position.y);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
}

TEST_F(TestHp2397aInput, initializesTheNativeLocatorPosition)
{
    stream->output.clear();
    const gks::InputPrompt prompt{GECHO, echoArea, {}, GFN_REQUEST_LOCATOR,
        false, GREQUEST, Gpoint{12, 34}};

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ("\x1b*d12,34O\x1b*s4^\x11", stream->output);
}

TEST_F(TestHp2397aInput, rejectsReportsOutsideTheActiveRaster)
{
    stream->replies = {"+00600,+00048,065\r"};
    ASSERT_TRUE(input->begin({GECHO, echoArea}));

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Failed, event.kind);
}
}

namespace
{
TEST_F(TestHp2397aInput, rearmsAnEchoedWaitAfterAPaletteWrite)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GECHO));
    ASSERT_EQ(gks::InputEventKind::Idle, input->poll().kind);
    workstation->setColor(3, {0.2f, 0.7f, 1});
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Idle, event.kind);
    EXPECT_EQ("\x1b*s4^\x11", stream->output);
}

TEST_F(TestHp2397aInput, leavesAWaitArmedWhenThePaletteIsUnchanged)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GECHO));
    ASSERT_EQ(gks::InputEventKind::Idle, input->poll().kind);
    stream->output.clear();

    workstation->setColor(3, {1, 1, 0});
    ASSERT_TRUE(workstation->update());
    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Idle, event.kind);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHp2397aInput, cancelsAWaitOnChangingBackToRequest)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GECHO));
    ASSERT_EQ(gks::InputEventKind::Idle, input->poll().kind);
    stream->output.clear();

    const GError result = input->changeMode(GFN_SET_LOCATOR_MODE, 1, GREQUEST, GNOECHO);

    EXPECT_EQ(GERROR_NONE, result);
    EXPECT_EQ("\x1b*dL", stream->output);
}
}

namespace
{
TEST_F(TestHp2397aOpen, updatesAVisiblePaletteEntryWithoutReplayingGeometry)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
    Gpoint line[]{{0, 0.5f}, {1, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    stream->output.clear();
    Gcobundl color{0.2f, 0.7f, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 4, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ("\x1b*v0m.33a.66b1c4I", stream->output);
}

TEST_F(TestHp2397aOpen, replaysMixedColorPrimitivesInRetainedOrder)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(6));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint line[]{{0, 0.5f}, {1, 0.5f}};
    Gpoint polygon[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gfillarea(3, polygon));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    stream->output.clear();
    viewport = {0, 50, 0, 50};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("\x1b*e0B\x1b*dA\x1b*m4X\x1b*pfa0,25 50,25Z"
        "\x1b*m6X\x1b*pfas13,13 38,13 38,38T", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2397aOpen, reportsTheRealizedPatternFillBundle)
{
    const Gflbundl requested{GPATTERN, 1, 5};
    ASSERT_EQ(GERROR_NONE, gsetfillrep(wsId, 2, &requested));
    Gflbundl result{};

    const Gint status = ginqfillrep(wsId, 2, GREALIZED, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GPATTERN, result.interior);
    EXPECT_EQ(1, result.style);
    EXPECT_EQ(5, result.color);
}

TEST_F(TestHp2397aType, reportsOneDeviceForEachGksInputClass)
{
    Gnumdev result{};

    const Gint status = ginqnumavailinput(GWSTYPE_HP2397A, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::array<Gint, 6>{1, 1, 1, 1, 1, 1}),
        (std::array<Gint, 6>{result.locator, result.stroke, result.valuator, result.choice,
            result.pick, result.string}));
}

TEST(TestHp2397aColorStatus, rejectsAMultiDigitStatusFlag)
{
    Hp2393aStream stream;
    stream.duplex = true;
    stream.replies = {"01,1.0000,0.0000,0.0000\r"};

    const std::optional<gks::hp2397a::ColorStatus> status =
        gks::hp2397a::readColorStatus(stream, 17, 1, 0);

    EXPECT_FALSE(status);
}
}

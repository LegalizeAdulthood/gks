#include <gks/calcomp81.h>
#include <gks/calcomp81_text.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <thread>

namespace
{
class TestCalcomp81Type : public TestGKSOpen {};

class TestCalcomp81Gks : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 26;
    Hp2393aStream *stream = nullptr;

    void openPlotter(gks::Calcomp81Media media, bool fonts = false)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return gks::openCalcomp81WithSink(std::move(sink), media, false, fonts);
        });
        const Gint opened = gopenws(wsId, nullptr, GWSTYPE_CALCOMP81);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, opened);
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (stream)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }
};

TEST_F(TestCalcomp81Type, registersAnOutputOnlyWorkstation)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_CALCOMP81, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestCalcomp81Type, registersAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_CALCOMP81, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestCalcomp81 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran units{{0, 100, 0, 100}, {0, 100, 0, 100}};

    void openFramed(std::deque<std::string> replies = {"A\r", "A\r", "A\r", "A\r", "A\r"})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        stream->replies = std::move(replies);
        workstation = gks::openCalcomp81WithSink(std::move(sink), gks::Calcomp81Media::SheetA4, true);
    }

    void open(gks::Calcomp81Media media = gks::Calcomp81Media::SheetA4)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openCalcomp81WithSink(std::move(sink), media);
        ASSERT_TRUE(workstation);
    }

    void line(Gpoint first, Gpoint last, Gint style = GLN_SOLID,
        Gint color = 1, Gfloat width = 1)
    {
        workstation->polyline({first, last}, units, style, color, width, nullptr);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestCalcomp81, unloadsThePenAtClose)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("H F0 ", stream->output);
}

TEST(TestCalcomp81File, writesNativeCommandsToACapture)
{
    const std::filesystem::path path = "terminal-capture-calcomp81.plt";
    struct Cleanup
    {
        const std::filesystem::path &path;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } cleanup{path};

    std::unique_ptr<gks::Workstation> workstation = gks::openCalcomp81("terminal-capture-calcomp81.plt");
    ASSERT_TRUE(workstation);
    workstation.reset();
    std::ifstream file(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

    EXPECT_EQ("L0,5 H F0 0/0K ", bytes);
}
struct MediaCase
{
    gks::Calcomp81Media media;
    Gipoint size;
    const char *name;
};

void PrintTo(const MediaCase &media, std::ostream *output)
{
    *output << media.name;
}

class TestCalcomp81Media : public TestCalcomp81, public testing::WithParamInterface<MediaCase> {};

TEST_P(TestCalcomp81Media, exposesTheSelectedMediaGrid)
{
    open(GetParam().media);

    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(GetParam().size.x, size->x);
    EXPECT_EQ(GetParam().size.y, size->y);
}

INSTANTIATE_TEST_SUITE_P(StarlinkProfiles, TestCalcomp81Media, testing::Values(
    MediaCase{gks::Calcomp81Media::SheetA4, {1901, 2801}, "SheetA4"},
    MediaCase{gks::Calcomp81Media::SheetA3, {3381, 2801}, "SheetA3"},
    MediaCase{gks::Calcomp81Media::RollA4, {1901, 2801}, "RollA4"},
    MediaCase{gks::Calcomp81Media::RollA3, {3381, 2801}, "RollA3"},
    MediaCase{gks::Calcomp81Media::RollViewport, {3381, 2801}, "RollViewport"}),
    [](const testing::TestParamInfo<MediaCase> &info) { return info.param.name; });

TEST_F(TestCalcomp81Type, inquiresTheDefaultA4Sheet)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_CALCOMP81, &size));

    EXPECT_FLOAT_EQ(1900, size.device.x);
    EXPECT_FLOAT_EQ(2800, size.device.y);
}

TEST(TestCalcomp81File, rejectsAnUnrecognizedPaperSetting)
{
    EXPECT_FALSE(gks::openCalcomp81("paper=invalid:NUL"));
}

TEST_F(TestCalcomp81, omitsOnlyTheKnownUnchangedAxis)
{
    open();
    stream->output.clear();
    const std::vector<Gpoint> points{{10, 20}, {30, 20}, {30, 40}};

    workstation->polyline(points, units, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("F1 10/20K I 30/K /40K H ", stream->output);
}

TEST_F(TestCalcomp81, sendsCompleteAddressesAfterAFlush)
{
    open();
    line({10, 20}, {30, 20});
    stream->output.clear();

    line({30, 20}, {50, 20});

    EXPECT_EQ("30/20K I 50/K H ", stream->output);
}

TEST_F(TestCalcomp81, truncatesClippedViewportCoordinates)
{
    open();
    stream->output.clear();
    const Gtran transform{{0, 10, 0, 10}, {100, 110, 200, 210}};
    const Glimit clip{1, 9, 0, 10};

    workstation->polyline({{0, 2.9f}, {10, 2.9f}}, transform, GLN_SOLID, 1, 1, &clip);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("F1 101/202K I 109/K H ", stream->output);
}

TEST_F(TestCalcomp81, selectsTheClosestInkSlotOnlyOnce)
{
    open();
    workstation->setColor(3, {0.99f, 0, 0.01f});
    stream->output.clear();

    line({10, 20}, {30, 20}, GLN_SOLID, 3);
    line({30, 20}, {50, 20}, GLN_SOLID, 3);

    EXPECT_EQ("F2 10/20K I 30/K H 30/20K I 50/K H ", stream->output);
}

TEST_F(TestCalcomp81, leavesPaperUnmarked)
{
    open();
    stream->output.clear();

    line({10, 20}, {30, 20}, GLN_SOLID, 0);

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestCalcomp81, emitsTheNativeLinePatternOnce)
{
    open();
    stream->output.clear();

    line({10, 20}, {30, 20}, GLN_DASHED);
    line({30, 20}, {50, 20}, GLN_DASHED);
    line({50, 20}, {70, 20});

    EXPECT_EQ("F1 L2,5 10/20K I 30/K H 30/20K I 50/K H "
        "L0,5 50/20K I 70/K H ", stream->output);
}

struct CalcompLinePattern
{
    Gint type;
    std::string_view command;
};

void PrintTo(const CalcompLinePattern &pattern, std::ostream *output)
{
    *output << pattern.command;
}

class TestCalcomp81LinePattern : public TestCalcomp81,
    public testing::WithParamInterface<CalcompLinePattern> {};

TEST_P(TestCalcomp81LinePattern, usesTheReferenceLinePattern)
{
    open();
    const CalcompLinePattern pattern = GetParam();
    stream->output.clear();

    line({10, 20}, {30, 20}, pattern.type);

    EXPECT_NE(std::string::npos, stream->output.find(pattern.command));
}

// Starlink GK0CSL maps these GKS line patterns to firmware patterns.
INSTANTIATE_TEST_SUITE_P(Starlink, TestCalcomp81LinePattern, testing::Values(
    CalcompLinePattern{GLN_DOTTED, "L1,5 "},
    CalcompLinePattern{GLN_DASHED, "L2,5 "},
    CalcompLinePattern{GLN_DASHDOT, "L4,5 "}));

struct CalcompFont
{
    Gint font;
    std::string_view command;
};

void PrintTo(const CalcompFont &font, std::ostream *output)
{
    *output << font.command;
}

class TestCalcomp81Font : public TestCalcomp81Gks, public testing::WithParamInterface<CalcompFont>
{
protected:
    void prepareLabel(bool fonts)
    {
        ASSERT_NO_FATAL_FAILURE(openPlotter(gks::Calcomp81Media::SheetA4, fonts));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        Gtxfp font{GetParam().font, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        Gtxalign alignment{GAH_LEFT, GAV_BASE};
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.24f));
        stream->output.clear();
    }

    Gpoint anchor{0.3f, 0.4f};
};

TEST_P(TestCalcomp81Font, selectsTheInstalledResidentFont)
{
    ASSERT_NO_FATAL_FAILURE(prepareLabel(true));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, stream->output.find(GetParam().command));
}

TEST_P(TestCalcomp81Font, usesSharedTextWithoutTheInstalledFontProfile)
{
    ASSERT_NO_FATAL_FAILURE(prepareLabel(false));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::string::npos, stream->output.find(GetParam().command));
}

// GK0CXP documents font identifiers 1..5 encoded as firmware values 0..4.
INSTANTIATE_TEST_SUITE_P(Starlink, TestCalcomp81Font, testing::Values(
    CalcompFont{GTXF_CALCOMP81_FONT1, "#1 "},
    CalcompFont{GTXF_CALCOMP81_FONT2, "#2 "},
    CalcompFont{GTXF_CALCOMP81_FONT3, "#3 "},
    CalcompFont{GTXF_CALCOMP81_FONT4, "#4 "}));

TEST_F(TestCalcomp81, sharesPenSpacedWideStrokes)
{
    open();
    stream->output.clear();

    line({10, 48}, {80, 48}, GLN_SOLID, 1, 2);

    EXPECT_EQ(0, stream->output.find("F1 10/45K I 80/K H "));
}

TEST_F(TestCalcomp81, marksADotWithoutMovingTheLoweredPen)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({32, 40}, units, nullptr, GMK_DOT, 1, 2, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("F2 32/40K I H ", stream->output);
}

TEST_F(TestCalcomp81, requestsSharedGeometryForAnOutlineMarker)
{
    open();

    const bool drawn = workstation->drawMarker({32, 40}, units, nullptr, GMK_CIRCLE, 1, 2, 3);

    EXPECT_FALSE(drawn);
}

TEST_F(TestCalcomp81, rendersStrokeTextWithTheSelectedInk)
{
    open();
    stream->output.clear();
    const gks::Text label{{20, 20}, {12, 0}, {0, 12}, "A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STROKE}, 4, 1, 0};

    workstation->drawText(label, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0, stream->output.find("F4 "));
    EXPECT_NE(std::string::npos, stream->output.find("K I "));
}

TEST_F(TestCalcomp81, reportsTheSharedStrokeExtent)
{
    open();
    const gks::Text label{{20, 20}, {12, 0}, {0, 12}, "AA", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STROKE}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, units, extent));

    EXPECT_GT(extent.concat.x, label.anchor.x);
}

TEST_F(TestCalcomp81, plotsNativeCharactersWithQuantizedSize)
{
    open();
    stream->output.clear();
    const gks::Text label{{30, 40}, {24, 0}, {0, 24}, "AB", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("F1 #0 Z24,0,12 30/40K BA\rH 42/40K BB\rH ", stream->output);
}

TEST_F(TestCalcomp81, measuresTheRealizedNativeCharacterAdvance)
{
    open();
    const gks::Text label{{30, 40}, {24, 0}, {0, 24}, "AB", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, units, extent));

    EXPECT_FLOAT_EQ(54, extent.concat.x);
}

TEST_F(TestCalcomp81, realizesCompatibleNativeRotation)
{
    open();
    stream->output.clear();
    const gks::Text label{{40, 40}, {0, 24}, {-24, 0}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_CHAR}, 1, 1, 0};

    workstation->drawText(label, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("F1 #0 Z24,90,12 40/40K BA\rH ", stream->output);
}

TEST_F(TestCalcomp81, fallsBackForAClippedNativeLabel)
{
    open();
    stream->output.clear();
    const gks::Text label{{30, 40}, {24, 0}, {0, 24}, "AB", Glimit{25, 40, 0, 100},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find(" BA\r"));
}

TEST_F(TestCalcomp81, shadesSolidPolygonsWithSharedClippedSpans)
{
    open();
    stream->output.clear();
    const gks::FillArea triangle{{{10, 20}, {70, 20}, {40, 80}}, Glimit{32, 60, 20, 70},
        GSOLID, 1, 1, {}, {}, {}, {}};

    workstation->fillArea(triangle, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0, stream->output.find("F1 32/20K I 60/K H "));
}

TEST_F(TestCalcomp81, outlinesAHollowFill)
{
    open();
    stream->output.clear();
    const gks::FillArea polygon{{{10, 20}, {70, 20}, {40, 80}}, {},
        GHOLLOW, 1, 2, {}, {}, {}, {}};

    workstation->fillArea(polygon, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("F2 10/20K I 70/K 40/80K 10/20K H ", stream->output);
}

TEST_F(TestCalcomp81, mergesAdjacentIndexedCellsAndSkipsPaper)
{
    open();
    stream->output.clear();
    const gks::CellArray row{{{10, 60}, {40, 57}}, {3, 1}, 3, {2, 2, 0}, {}};

    workstation->cellArray(row, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("F2 10/59K I 29/K H ", stream->output);
}

TEST_F(TestCalcomp81, clipsIndexedCellsAgainstTheOriginalGrid)
{
    open();
    stream->output.clear();
    const gks::CellArray row{{{10, 60}, {40, 57}}, {3, 1}, 3, {2, 3, 4},
        Glimit{20, 29, 0, 100}};

    workstation->cellArray(row, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("F3 20/59K I 29/K H ", stream->output);
}

TEST_F(TestCalcomp81, preservesACompletedSingleSheetOnClear)
{
    open();
    line({10, 20}, {30, 40});
    stream->output.clear();

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestCalcomp81, discardsDrawingBeforeItReachesTheSheet)
{
    open();
    stream->output.clear();
    workstation->polyline({{10, 20}, {30, 40}}, units, GLN_SOLID, 1, 1, nullptr);

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("L0,5 H F0 0/0K ", stream->output);
}

TEST_F(TestCalcomp81, doesNotAdvanceMediaOnAPlainUpdate)
{
    open();
    line({10, 20}, {30, 40});
    stream->output.clear();

    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

struct RollCase
{
    gks::Calcomp81Media media;
    Gfloat width;
    const char *advance;
};

void PrintTo(const RollCase &roll, std::ostream *output)
{
    *output << roll.advance;
}

class TestCalcomp81Roll : public TestCalcomp81, public testing::WithParamInterface<RollCase> {};

TEST_P(TestCalcomp81Roll, parksAndAdvancesOneCompletedFrame)
{
    const RollCase &roll = GetParam();
    open(roll.media);
    workstation->setViewport({20, 20 + roll.width, 0, 100});
    line({10, 20}, {30, 40});
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ(roll.advance, stream->output);
}

INSTANTIATE_TEST_SUITE_P(Feeds, TestCalcomp81Roll, testing::Values(
    RollCase{gks::Calcomp81Media::RollA4, 700, "H F0 F0 0/0K U22 "},
    RollCase{gks::Calcomp81Media::RollA3, 700, "H F0 F0 0/0K U37 "},
    RollCase{gks::Calcomp81Media::RollViewport, 700, "H F0 F0 0/0K U7 "}));

TEST_F(TestCalcomp81, advancesACompletedRollFrameOnClose)
{
    open(gks::Calcomp81Media::RollA4);
    line({10, 20}, {30, 40});
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("H F0 F0 0/0K U22 H F0 ", stream->output);
}

TEST_F(TestCalcomp81Gks, advancesUsingTheCompletedViewportBeforeReplay)
{
    openPlotter(gks::Calcomp81Media::RollViewport);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit oldViewport{0, 700, 0, 700};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &oldViewport));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint points[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Glimit newViewport{0, 900, 0, 900};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &newViewport));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ(0, stream->output.find("H F0 F0 0/0K U7 "));
    EXPECT_NE(std::string::npos, stream->output.find("90/90K I 180/180K"));
}

TEST_F(TestCalcomp81, framesTheNativeInitializationForDuplex)
{
    openFramed();

    EXPECT_EQ("\x01P & 17 13 255 0 13 0 0 65 71 L0,5 H F0 0/0K \x11\r\x03",
        stream->output);
}

TEST_F(TestCalcomp81, reseedsTheCoordinatesAtEveryBoundedFrame)
{
    openFramed();
    stream->output.clear();
    std::vector<Gpoint> points;
    for (Gint x = 10; x <= 40; ++x)
    {
        points.push_back({static_cast<Gfloat>(x), 20});
    }

    workstation->polyline(points, units, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    using terminal_test::TerminalBytes;
    EXPECT_EQ((TerminalBytes{
        "\x01P F1 10/20K I 11/K 12/K 13/K 14/K 15/K 16/K 17/K 18/K 19/K 20/K \x11\r\x03"
        "\x01P 21/20K 22/K 23/K 24/K 25/K 26/K 27/K 28/K 29/K 30/K 31/K 32/K \x11\r\x03"
        "\x01P 33/20K 34/K 35/K 36/K 37/K 38/K 39/K 40/K H \x11\r\x03"}),
        (TerminalBytes{stream->output}));
}

TEST_F(TestCalcomp81, keepsTheNativeLabelTerminatorInsideTheFrame)
{
    openFramed();
    stream->output.clear();
    const gks::Text label{{30, 40}, {24, 0}, {0, 24}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("BA\rH \x11\r\x03"));
}

TEST_F(TestCalcomp81, pollsAFullBufferWithoutResendingTheDrawing)
{
    openFramed({"G\r", "A", "\r"});
    ASSERT_TRUE(workstation);

    EXPECT_EQ("\x01P & 17 13 255 0 13 0 0 65 71 L0,5 H F0 0/0K \x11\r\x11\r\x03",
        stream->output);
}

TEST_F(TestCalcomp81, rejectsAnUnknownDuplexReply)
{
    openFramed({"X\r"});

    EXPECT_FALSE(workstation);
}

TEST_F(TestCalcomp81, rejectsADisconnectMidReply)
{
    openFramed({"A"});

    EXPECT_FALSE(workstation);
}

class UnresponsiveCalcomp81Stream : public Hp2393aStream
{
public:
    bool supportsRead() const override { return true; }

    gks::TerminalReadResult readSome([[maybe_unused]] char *bytes,
        [[maybe_unused]] std::size_t capacity) override
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        return {gks::TerminalReadStatus::Timeout, 0};
    }
};

TEST(TestCalcomp81File, timesOutWhenTheDuplexPeerDoesNotReply)
{
    std::unique_ptr<UnresponsiveCalcomp81Stream> sink = std::make_unique<UnresponsiveCalcomp81Stream>();

    std::unique_ptr<gks::Workstation> workstation =
        gks::openCalcomp81WithSink(std::move(sink), gks::Calcomp81Media::SheetA4, true);

    EXPECT_FALSE(workstation);
}

TEST_F(TestCalcomp81, stopsSendingAfterAPartialVector)
{
    open();
    workstation->polyline({{10, 20}, {30, 40}}, units, GLN_SOLID, 1, 1, nullptr);
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = std::string_view("F1 10/20K I 30").size();
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    const bool updated = workstation->update();

    EXPECT_FALSE(updated);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestCalcomp81, sendsNoCommandsThatCouldExtendAPartialLabel)
{
    open();
    const gks::Text label{{30, 40}, {24, 0}, {0, 24}, "A", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    workstation->drawText(label, units);
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = std::string_view("F1 #0 Z24,0,12 30/40K BA").size();
    ASSERT_FALSE(workstation->update());
    ASSERT_EQ('A', stream->output.back());
    stream->output.clear();

    const bool closed = workstation->close();

    EXPECT_FALSE(closed);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestCalcomp81, doesNotRepeatAnUncertainRollAdvance)
{
    open(gks::Calcomp81Media::RollA4);
    line({10, 20}, {30, 40});
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = std::string_view("H F0 F0 0/0K U").size();
    ASSERT_FALSE(workstation->clear(GALWAYS));
    stream->output.clear();

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestCalcomp81, liftsThePenAfterEachNativeCharacter)
{
    open();
    stream->output.clear();
    const gks::Text label{{30, 40}, {24, 0}, {0, 24}, "AB", {},
        {GAH_NORMAL, GAV_NORMAL}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("BA\rH 42/40K BB\rH "));
}

TEST_F(TestCalcomp81Gks, preservesRetainedOutputWhenASheetCannotBeCleared)
{
    openPlotter(gks::Calcomp81Media::SheetA4);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint points[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Gwsdus state{};

    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, ginqwsdeferupdatest(wsId, &state));

    EXPECT_EQ(GNOTEMPTY, state.dspsurf);
}

TEST_F(TestCalcomp81Gks, reportsTheRealizedInkForAnOpenPlotter)
{
    openPlotter(gks::Calcomp81Media::SheetA4);
    Gcobundl requested{0.98f, 0.99f, 0.02f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &requested));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 1, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(1, realized.red);
    EXPECT_FLOAT_EQ(1, realized.green);
    EXPECT_FLOAT_EQ(0, realized.blue);
}

TEST_F(TestCalcomp81Gks, keepsRasterReadbackUnavailable)
{
    openPlotter(gks::Calcomp81Media::SheetA4);
    const Gpoint point{10, 10};
    Gint color = -1;

    const Gint result = ginqpixel(wsId, &point, &color);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, result);
}
} // namespace

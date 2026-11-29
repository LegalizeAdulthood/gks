#include <gks/calcomp1043gt.h>
#include <gks/gkserror.h>
#include <gks/stroke_text.h>

#include <TestGKSOpen.h>
#include <hp_test_stream.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>

namespace
{
class TestCalcomp1043gtType : public TestGKSOpen {};

TEST_F(TestCalcomp1043gtType, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_CALCOMP1043GT, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestCalcomp1043gtType, opensThroughTheWorkstationRegistry)
{
    const std::filesystem::path path = "terminal-capture-calcomp1043gt.plt";
    struct Cleanup
    {
        const std::filesystem::path &path;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } cleanup{path};

    const Gint result = gopenws(40, "terminal-capture-calcomp1043gt.plt", GWSTYPE_CALCOMP1043GT);

    EXPECT_EQ(GERROR_NONE, result);

    if (result == GERROR_NONE)
    {
        gclosews(40);
    }
}
TEST(TestCalcomp1043gtSheet, reportsTheConfiguredRaster)
{
    const gks::Calcomp1043gtSheet sheet{{-20, 40}, {70000, 35000}, 2032, true};

    const std::unique_ptr<gks::Workstation> workstation =
        gks::openCalcomp1043gtWithSink(std::make_unique<Hp2393aStream>(), sheet);

    ASSERT_TRUE(workstation);
    const std::optional<Gipoint> size = workstation->rasterSize();
    ASSERT_TRUE(size);
    EXPECT_EQ(35001, size->x);
    EXPECT_EQ(70001, size->y);
}

TEST(TestCalcomp1043gtSheet, convertsLandscapeCoordinatesIntoPciUnits)
{
    const gks::Calcomp1043gtSheet sheet{{-20, 40}, {70000, 35000}, 2032, true};

    const Gipoint point = sheet.pciPoint({3, 15});

    EXPECT_EQ(69965, point.x);
    EXPECT_EQ(43, point.y);
}

TEST(TestCalcomp1043gtSheet, rejectsAUsableEdgeOutsideTheIntegerRange)
{
    const gks::Calcomp1043gtSheet sheet{{2147483600, 0}, {100, 100}, 2032, false};

    const std::unique_ptr<gks::Workstation> workstation =
        gks::openCalcomp1043gtWithSink(std::make_unique<Hp2393aStream>(), sheet);

    EXPECT_FALSE(workstation);
}

TEST_F(TestCalcomp1043gtType, reportsTheDefaultDisplaySizeInMeters)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_CALCOMP1043GT, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.2032f, size.device.x);
    EXPECT_FLOAT_EQ(0.254f, size.device.y);
}
TEST(TestCalcompPciRecords, biasesCommandBytesBetweenOrcadDelimiters)
{
    gks::CalcompPciRecords records;
    std::string output;

    ASSERT_TRUE(records.append("\x02\x03\x04\x01", output));
    records.flush(output);

    EXPECT_EQ("\x02\"#$!\x03", output);
}

TEST(TestCalcompPciRecords, startsANewRecordBeforeAnUnfittableCommand)
{
    gks::CalcompPciRecords records;
    std::string output;
    ASSERT_TRUE(records.append(std::string(116, '\0'), output));

    ASSERT_TRUE(records.append("\x04\x08", output));
    records.flush(output);

    EXPECT_EQ("\x02" + std::string(116, ' ') + "\x03\x02$(\x03", output);
}

TEST(TestCalcompPciRecords, rejectsBytesOutsideTheSixBitAlphabet)
{
    gks::CalcompPciRecords records;
    std::string output;

    ASSERT_FALSE(records.append("\x40", output));
    records.flush(output);

    EXPECT_TRUE(output.empty());
}
TEST(TestCalcompPciMotion, encodesTheDocumentedNegativeXPositiveYOpcode)
{
    gks::CalcompPciRecords records;
    std::string output;

    records.move({0, 0}, {-70, 3}, output);
    records.flush(output);

    EXPECT_EQ("\x02]!&#\x03", output);
}

TEST(TestCalcompPciMotion, splitsMovesBeyondThreeRadix64Digits)
{
    gks::CalcompPciRecords records;
    std::string output;

    records.move({0, 0}, {262144, 0}, output);
    records.flush(output);

    EXPECT_EQ("\x02>@  >@  \x03", output);
}

TEST(TestCalcompPciMotion, fitsTheLargestMoveInOneCommand)
{
    gks::CalcompPciRecords records;
    std::string output;

    records.move({0, 0}, {262143, 0}, output);
    records.flush(output);

    EXPECT_EQ("\x02>___\x03", output);
}
class TestCalcomp1043gt : public testing::Test
{
protected:
    void open(gks::Calcomp1043gtSheet sheet = gks::calcomp1043gtDefaultSheet)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openCalcomp1043gtWithSink(std::move(sink), sheet);
        ASSERT_TRUE(workstation);
    }

    void line(Gpoint first, Gpoint last, Gint color = 1, Gint style = GLN_SOLID,
        Gfloat width = 1, const Glimit *clip = nullptr)
    {
        workstation->polyline({first, last}, units, style, color, width, clip);
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran units{{0, 100, 0, 100}, {0, 100, 0, 100}};
};

TEST_F(TestCalcomp1043gt, keepsThePenDownAcrossConnectedPaths)
{
    open();

    line({0, 0}, {10, 0});
    line({10, 0}, {20, 0});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x02$!\"F*F*#\x03", stream->output);
}

TEST_F(TestCalcomp1043gt, selectsTheNearestInstalledInkForAColorIndex)
{
    open();
    workstation->setColor(2, {0.1f, 0.1f, 0.9f});

    line({0, 0}, {10, 0}, 2);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x02$$\"F*#\x03", stream->output);
}

TEST_F(TestCalcomp1043gt, leavesPaperUnmarked)
{
    open();

    line({0, 0}, {10, 0}, 0);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}
TEST_F(TestCalcomp1043gt, clipsNativeVectorsBeforeMovingThePen)
{
    open();
    const Glimit clip{5, 15, 0, 100};

    line({0, 0}, {20, 0}, 1, GLN_SOLID, 1, &clip);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x02$!F%\"F*#\x03", stream->output);
}

TEST_F(TestCalcomp1043gt, travelsWithThePenRaisedBetweenDashes)
{
    open({{0, 0}, {100, 100}, 100, false});

    line({0, 0}, {30, 0}, 1, GLN_DASHED);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x02$!\"F(#F%\"F(#F%\"F$#\x03", stream->output);
}

TEST_F(TestCalcomp1043gt, drawsAdditionalSpansForWideLines)
{
    open();

    line({10, 50}, {80, 50}, 1, GLN_SOLID, 2);
    ASSERT_TRUE(workstation->update());

    EXPECT_GT(std::count(stream->output.begin(), stream->output.end(), '"'), 1);
}
TEST_F(TestCalcomp1043gt, lowersAndRaisesThePenAtTheDot)
{
    open();

    ASSERT_TRUE(workstation->drawMarker({5, 6}, units, nullptr, GMK_DOT, 1, 1, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x02$!8%&\"#\x03", stream->output);
}

TEST_F(TestCalcomp1043gt, requestsSharedGeometryForOutlineMarkers)
{
    open();

    const bool drawn = workstation->drawMarker({40, 50}, units, nullptr, GMK_PLUS, 1, 1, 3);

    EXPECT_FALSE(drawn);
}
TEST_F(TestCalcomp1043gt, rendersStrokeTextInTheSelectedInk)
{
    open();
    const gks::Text label{{20, 20}, {12, 0}, {0, 12}, "A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STROKE}, 4, 1, 0};

    workstation->drawText(label, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0, stream->output.find("\x02$$"));
}

TEST_F(TestCalcomp1043gt, reportsTheStrokeTextAdvance)
{
    open();
    const gks::Text label{{20, 20}, {12, 0}, {0, 12}, "AA", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STROKE}, 1, 1, 0};
    const Gextent expected = gks::strokeTextExtent(label);
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, units, extent));

    EXPECT_FLOAT_EQ(expected.concat.x, extent.concat.x);
}
TEST_F(TestCalcomp1043gt, outlinesHollowPolygons)
{
    open();
    const gks::FillArea area{{{10, 10}, {20, 10}, {20, 20}}, {},
        GHOLLOW, 1, 2, {}, {}, {}, {}};

    workstation->fillArea(area, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x02$\"8**\"F*D*;**#\x03", stream->output);
}

TEST_F(TestCalcomp1043gt, omitsSolidSpansInThePaperColor)
{
    open();
    const gks::FillArea area{{{10, 10}, {80, 10}, {80, 80}, {10, 80}}, {},
        GSOLID, 1, 0, {}, {}, {}, {}};

    workstation->fillArea(area, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}
TEST_F(TestCalcomp1043gt, mergesEqualInkInAReversedCellRow)
{
    open();
    const gks::CellArray row{{{40, 60}, {10, 57}}, {3, 1}, 3, {1, 1, 0}, {}};

    workstation->cellArray(row, units);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x02$!84[\"F3#\x03", stream->output);
}
TEST_F(TestCalcomp1043gt, endsAMarkedSheetOnClose)
{
    open();
    line({0, 0}, {10, 0});
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x02/\x03", stream->output);
}

TEST_F(TestCalcomp1043gt, closesAnEmptyJobWithoutSendingAnEndOfPlot)
{
    open();

    ASSERT_TRUE(workstation->close());

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestCalcomp1043gt, discardsUnsentMarksOnClear)
{
    open();
    line({0, 0}, {10, 0});

    ASSERT_TRUE(workstation->clear(GCONDITIONALLY));

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestCalcomp1043gt, preservesInkOnAnAlreadyMarkedSheet)
{
    open();
    line({0, 0}, {10, 0});
    ASSERT_TRUE(workstation->update());

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
}
class TestCalcomp1043gtGks : public TestGKSOpen
{
protected:
    void open()
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return gks::openCalcomp1043gtWithSink(std::move(sink));
        });
        const Gint result = gopenws(wsId, nullptr, GWSTYPE_CALCOMP1043GT);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void drawLine()
    {
        Gpoint points[]{{0, 0}, {0.5f, 0}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    void setSmallerViewport()
    {
        Glimit viewport{0, 20, 0, 20};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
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

    static constexpr Gint wsId = 40;
    Hp2393aStream *stream = nullptr;
    bool opened = false;
    bool active = false;
};

TEST_F(TestCalcomp1043gtGks, replaysTheUnsentDrawingWithTheRequestedViewport)
{
    open();
    drawLine();
    setSmallerViewport();

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ("\x02$!\"F*#\x03", stream->output);
}

TEST_F(TestCalcomp1043gtGks, refusesToReplayOverTransmittedInk)
{
    open();
    drawLine();
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    setSmallerViewport();

    const Gint result = gupdatews(wsId, GPERFORM);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
}
TEST(TestCalcomp1043gtFile, rejectsLiveDuplexEndpoints)
{
    const std::string path = "terminal-calcomp1043gt-duplex-test.tmp";
    {
        std::ofstream file(path, std::ios::binary);
        ASSERT_TRUE(file);
    }
    const std::string address = "duplex:" + path;

    const std::unique_ptr<gks::Workstation> workstation =
        gks::openCalcomp1043gt(address.c_str());

    EXPECT_FALSE(workstation);

    std::error_code error;
    std::filesystem::remove(path, error);
}

TEST(TestCalcomp1043gtFile, writesTheDocumentedFramingToACapture)
{
    constexpr char path[] = "terminal-calcomp1043gt-file-test.plt";
    std::unique_ptr<gks::Workstation> workstation =
        gks::openCalcomp1043gt("sheet=0,0,100,100,2032,portrait:terminal-calcomp1043gt-file-test.plt");
    ASSERT_TRUE(workstation);
    const Gtran units{{0, 100, 0, 100}, {0, 100, 0, 100}};
    workstation->polyline({{0, 0}, {10, 0}}, units, GLN_SOLID, 1, 1, nullptr);

    ASSERT_TRUE(workstation->update());
    workstation.reset();
    std::ifstream file(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

    EXPECT_EQ("\x02$!\"F*#\x03", bytes);

    file.close();
    std::error_code error;
    std::filesystem::remove(path, error);
}
enum class PciWritePhase { Drawing, Completion };

void PrintTo(PciWritePhase phase, std::ostream *output)
{
    *output << (phase == PciWritePhase::Drawing ? "drawing" : "completion");
}

class TestCalcomp1043gtInterrupted : public TestCalcomp1043gt,
    public testing::WithParamInterface<PciWritePhase> {};

TEST_P(TestCalcomp1043gtInterrupted, refusesToSendAnyMoreBytesAfterAPartialRecord)
{
    open();
    line({0, 0}, {10, 0});
    const bool endingJob = GetParam() == PciWritePhase::Completion;
    if (endingJob)
    {
        ASSERT_TRUE(workstation->update());
    }
    stream->acceptedBeforeFailure = 1;
    stream->failNextWrite = true;
    ASSERT_FALSE(endingJob ? workstation->close() : workstation->update());
    stream->output.clear();

    line({10, 0}, {20, 0});
    const bool written = workstation->update();

    EXPECT_FALSE(written);
    EXPECT_TRUE(stream->output.empty());
}

INSTANTIATE_TEST_SUITE_P(Phases, TestCalcomp1043gtInterrupted,
    testing::Values(PciWritePhase::Drawing, PciWritePhase::Completion));
struct PciMark
{
    Gint pen;
    Gipoint from;
    Gipoint to;
};

bool operator==(const PciMark &left, const PciMark &right)
{
    return left.pen == right.pen && left.from.x == right.from.x && left.from.y == right.from.y
        && left.to.x == right.to.x && left.to.y == right.to.y;
}

void PrintTo(const PciMark &mark, std::ostream *output)
{
    *output << "pen " << mark.pen << " (" << mark.from.x << ", " << mark.from.y
        << ") to (" << mark.to.x << ", " << mark.to.y << ")";
}

// Decode the subset used by this drawing directly from the Oce opcode table.
// The fixture interprets independent absolute marks and never calls the encoder.
std::vector<PciMark> decodeFixtureMarks(std::string_view job)
{
    std::vector<PciMark> marks;
    Gint pen = 0;
    Gipoint current{};
    bool down = false;
    bool moved = false;
    const auto raise = [&] {
        if (down && !moved)
        {
            marks.push_back({pen, current, current});
        }
        down = false;
    };
    const auto move = [&](Gint x, Gint y) {
        const Gipoint next{current.x + x, current.y + y};
        if (down)
        {
            marks.push_back({pen, current, next});
            moved = true;
        }
        current = next;
    };

    while (!job.empty())
    {
        const std::size_t end = job.find('\x03');
        if (job.front() != '\x02' || end == std::string_view::npos || end > 118)
        {
            ADD_FAILURE() << "Invalid PCI fixture record";
            break;
        }
        std::string_view record = job.substr(1, end - 1);
        job.remove_prefix(end + 1);
        const auto byte = [&] {
            if (record.empty())
            {
                ADD_FAILURE() << "Truncated PCI fixture command";
                return 0;
            }
            const int value = record.front() - ' ';
            record.remove_prefix(1);
            return value;
        };
        while (!record.empty())
        {
            const Gint command = byte();
            switch (command)
            {
            case 0x02:
                down = true;
                moved = false;
                break;
            case 0x03:
                raise();
                break;
            case 0x04:
                raise();
                pen = byte();
                break;
            case 0x18:
            case 0x19:
            {
                const Gint x = byte();
                const Gint y = byte();
                move(command == 0x19 ? -x : x, y);
                break;
            }
            case 0x26:
                move(byte(), 0);
                break;
            case 0x0F:
                EXPECT_TRUE(record.empty());
                EXPECT_TRUE(job.empty());
                break;
            default:
                ADD_FAILURE() << "Unknown PCI fixture command " << command;
                return marks;
            }
        }
    }
    return marks;
}

TEST_F(TestCalcomp1043gt, decodesAMixedPrimitiveJob)
{
    open();
    line({0, 0}, {10, 0});
    ASSERT_TRUE(workstation->drawMarker({5, 6}, units, nullptr, GMK_DOT, 1, 3, 0));
    const gks::CellArray row{{{40, 60}, {10, 57}}, {3, 1}, 3, {1, 1, 0}, {}};
    workstation->cellArray(row, units);
    ASSERT_TRUE(workstation->close());
    const std::vector<PciMark> expected{{1, {0, 0}, {10, 0}},
        {3, {5, 6}, {5, 6}}, {1, {20, 59}, {39, 59}}};

    const std::vector<PciMark> marks = decodeFixtureMarks(stream->output);

    EXPECT_EQ(expected, marks);
}

TEST_F(TestCalcomp1043gt, endsWithAStandaloneEndOfPlotRecord)
{
    open();
    line({0, 0}, {10, 0});

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x02$!\"F*#\x03\x02/\x03", stream->output);
}
} // namespace

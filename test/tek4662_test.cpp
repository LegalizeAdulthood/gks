#include <gks/gks.h>
#include <gks/tek_coordinates.h>
#include <gks/tek4662.h>
#include <gks/tek4662_serial.h>
#include <gks/tek4662_gpib.h>
#include <gks/hp1350a.h>
#include <gks/hpgl.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>
#include <tek_graph_capture.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string>

namespace
{
class TestTek4662Type : public TestGKSOpen {};

TEST_F(TestTek4662Type, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4662, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestTek4662Capture : public TestGKSOpen
{
protected:
    void openPlotter(const std::string &connection)
    {
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_TEK4662));
        opened = true;
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(name.begin(), name.end(), '/', '-');
        return "tek4662-" + name + ".plt";
    }

    static constexpr Gint wsId = 41;
    const std::string path = capturePath();
    bool opened = false;
};

TEST_F(TestTek4662Capture, recordsAddressedPlotterOn)
{
    openPlotter("address=C:" + path);

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    std::ifstream capture(path, std::ios::binary);
    const std::string output{std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};
    EXPECT_EQ("\x1b" "CE", output.substr(0, 3));
}

TEST_F(TestTek4662Capture, rejectsAnInvalidPlotterAddress)
{
    const std::string connection = "address=Z:" + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4662);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

TEST_F(TestTek4662Type, reportsThePhysicalPageInMeters)
{
    Gdspsize dimensions{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4662, &dimensions));

    EXPECT_EQ(GDC_METERS, dimensions.units);
    EXPECT_FLOAT_EQ(0.381f, dimensions.device.x);
    EXPECT_FLOAT_EQ(0.254f, dimensions.device.y);
}

TEST_F(TestTek4662Capture, opensWithInclusiveSerialEndpoints)
{
    openPlotter(path);
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(4095, transform.current.v.xmax);
    EXPECT_FLOAT_EQ(2730, transform.current.v.ymax);
}


TEST(TestTek4662Coordinates, packsLowBitsIntoTheExtraByte)
{
    std::string bytes;

    gks::appendTekCoordinate(131, 133, true, false, bytes);

    EXPECT_EQ("!ga!@", bytes);
}

TEST(TestTek4662Coordinates, packsTheInclusivePageEndpoint)
{
    std::string bytes;

    gks::appendTekCoordinate(4095, 2730, true, false, bytes);

    EXPECT_EQ("5kj?_", bytes);
}


constexpr char graphMode = '\x1d';

class TestTek4662 : public testing::Test
{
protected:
    void open(gks::Tek4662Setup setup = {}, bool duplex = false)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = duplex;
        workstation = gks::openTek4662WithSink(std::move(sink), setup);
        ASSERT_TRUE(workstation);
        stream->output.clear();
    }

    void line(Gpoint first, Gpoint last, Gint type = GLN_SOLID, Gint color = 1, Gfloat width = 1)
    {
        workstation->polyline({first, last}, coordinates, type, color, width, nullptr);
    }

    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestTek4662, keepsAConnectedPathInGraphMode)
{
    open();

    line({0, 0}, {4, 4});
    line({4, 4}, {8, 8});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string(1, graphMode) + " `` @aAbB", stream->output);
}

TEST_F(TestTek4662, escapesDeleteInAnAbbreviatedLowY)
{
    open();
    const Gtran pixels{{0, 200, 0, 200}, {0, 200, 0, 200}};

    workstation->polyline({{0, 120}, {4, 124}}, pixels, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string(1, graphMode) + " `~ @\x1b?A", stream->output);
}

TEST_F(TestTek4662, startsADisconnectedPathWithAMove)
{
    open();

    line({0, 0}, {4, 4});
    line({8, 8}, {12, 12});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(2, std::count(stream->output.begin(), stream->output.end(), graphMode));
}

TEST_F(TestTek4662, ignoresAPathTouchingOnlyThePageCorner)
{
    open();
    const Gtran shifted{{0, 100, 0, 100}, {-10, 90, -10, 90}};

    workstation->polyline({{5, 15}, {15, 5}}, shifted, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}


TEST_F(TestTek4662, movesPenUpAcrossDashGaps)
{
    open();

    line({10, 20}, {100, 20}, GLN_DASHED);
    ASSERT_TRUE(workstation->update());

    EXPECT_GT(std::count(stream->output.begin(), stream->output.end(), graphMode), 1);
}

TEST_F(TestTek4662, strokesAWideLineWithMultiplePasses)
{
    open();

    line({10, 20}, {100, 20}, GLN_SOLID, 1, 2);
    ASSERT_TRUE(workstation->update());

    EXPECT_GT(std::count(stream->output.begin(), stream->output.end(), graphMode), 1);
}


TEST_F(TestTek4662Capture, reportsTheActualLoadedInk)
{
    openPlotter("ink=00ff00:" + path);
    Gcobundl requested{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &requested));
    Gcobundl actual{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 1, GREALIZED, &actual));

    EXPECT_FLOAT_EQ(0, actual.red);
    EXPECT_FLOAT_EQ(1, actual.green);
    EXPECT_FLOAT_EQ(0, actual.blue);
}

TEST_F(TestTek4662, leavesPaperColorUnmarked)
{
    open();

    line({10, 20}, {100, 20}, GLN_SOLID, 0);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}


TEST_F(TestTek4662, drawsADotWithAShortStrokeByDefault)
{
    open();

    ASSERT_TRUE(workstation->drawMarker({4, 4}, coordinates, nullptr, GMK_DOT, 1, 1, 3));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string(1, graphMode) + " ca @aaA", stream->output);
}

TEST_F(TestTek4662, emitsDrawFirstForAQualifiedStationaryDot)
{
    gks::Tek4662Setup setup;
    setup.stationaryDot = true;
    open(setup);

    ASSERT_TRUE(workstation->drawMarker({4, 4}, coordinates, nullptr, GMK_DOT, 1, 1, 3));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string(1, graphMode) + " `a A" + graphMode + "\x07 `a A", stream->output);
}


gks::Text labelAt(Gpoint anchor, Gtxfp font = {1, GP_STRING})
{
    return {anchor, {12, 0}, {0, 22}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, font, 1, 1, 0};
}

TEST_F(TestTek4662, printsARepresentableAlphaLabel)
{
    open();
    const gks::Text label = labelAt({20, 20});

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1f\x1b" "AI20,36\x1a"
        "\x1b" "AJ0\x1a\x1b" "AT0\x1a" "AB"));
}

TEST_F(TestTek4662, measuresTheQuantizedAlphaAdvance)
{
    open();
    const gks::Text label = labelAt({20, 20});
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(60, extent.concat.x);
}


TEST_F(TestTek4662, rotatesResidentAlphaText)
{
    open();
    gks::Text label = labelAt({65, 20}, {2, GP_STRING});
    label.base = {0, 12};
    label.up = {-22, 0};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b" "AJ90\x1a\x1b" "AT1\x1a" "AB"));
}

TEST_F(TestTek4662, reusesTheAcceptedAlphaSetup)
{
    open();
    workstation->drawText(labelAt({10, 20}), coordinates);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->drawText(labelAt({10, 50}), coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("\x1b"));
}

TEST_F(TestTek4662, strokesAnUnrepresentableLabel)
{
    open();
    gks::Text label = labelAt({20, 20});
    label.spacing = 0.3f;

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    ASSERT_FALSE(stream->output.empty());
    EXPECT_EQ(std::string::npos, stream->output.find('\x1f'));
}


gks::FillArea fillBox(Gflinter interior)
{
    return {{{10, 12}, {22, 12}, {22, 18}, {10, 18}}, {},
        interior, -1, 1, {}, {}, {}, {}};
}

class TestTek4662Fill : public TestTek4662, public testing::WithParamInterface<Gflinter> {};

TEST_P(TestTek4662Fill, drawsTheSelectedFillInterior)
{
    open();
    gks::FillArea area = fillBox(GetParam());
    if (area.interior == GPATTERN)
    {
        area.patternWidth = {4, 0};
        area.patternHeight = {0, 4};
        area.patternReference = {10, 12};
        area.indexedPattern = std::make_shared<gks::IndexedPattern>(gks::IndexedPattern{{2, 1}, {0, 1}});
    }

    workstation->fillArea(area, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(graphMode));
}

INSTANTIATE_TEST_SUITE_P(Interiors, TestTek4662Fill,
    testing::Values(GHOLLOW, GSOLID, GHATCH, GPATTERN));


TEST_F(TestTek4662, mergesReversedInkCells)
{
    open();
    const gks::CellArray cells{{{40, 60}, {10, 57}}, {3, 1}, 3, {1, 1, 0}, {}};

    workstation->cellArray(cells, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(1, std::count(stream->output.begin(), stream->output.end(), graphMode));
}

TEST_F(TestTek4662, leavesPaperCellsBlank)
{
    open();
    const gks::CellArray cells{{{10, 57}, {40, 60}}, {1, 1}, 1, {0}, {}};

    workstation->cellArray(cells, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}


TEST_F(TestTek4662Capture, exposesAllOption31InkSlots)
{
    openPlotter("option31:" + path);
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 8, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(0.5f, realized.red);
}

TEST_F(TestTek4662, cachesTheTurretSelection)
{
    gks::Tek4662Setup setup;
    setup.option31 = true;
    open(setup);

    line({10, 20}, {20, 20}, GLN_SOLID, 8);
    line({20, 20}, {30, 20}, GLN_SOLID, 8);
    ASSERT_TRUE(workstation->update());

    const std::string selection = "\x1b" "ABP8\x1a";
    const std::size_t first = stream->output.find(selection);
    ASSERT_NE(std::string::npos, first);
    EXPECT_EQ(std::string::npos, stream->output.find(selection, first + selection.size()));
}

TEST_F(TestTek4662, unloadsTheTurretPenOnClose)
{
    gks::Tek4662Setup setup;
    setup.option31 = true;
    open(setup);
    line({10, 20}, {20, 20}, GLN_SOLID, 2);

    ASSERT_TRUE(workstation->close());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b" "ABP0\x1a"));
}


TEST_F(TestTek4662, selectsTheNearestConfiguredTurretInk)
{
    gks::Tek4662Setup setup;
    setup.option31 = true;
    setup.turretInks[8] = {0.4f, 0.4f, 0.4f};
    open(setup);
    workstation->setColor(2, {0.4f, 0.4f, 0.4f});

    line({10, 20}, {20, 20}, GLN_SOLID, 2);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0U, stream->output.find("\x1b" "ABP8\x1a"));
}


TEST_F(TestTek4662Capture, opensAnExplicitOption31SpeedProfile)
{
    const std::string connection = "option31:firmware=5:speed=230:" + path;

    openPlotter(connection);

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    std::ifstream capture(path, std::ios::binary);
    const std::string output{std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};
    EXPECT_NE(std::string::npos, output.find("\x1b" "ABY230\x1a"));
}

TEST_F(TestTek4662Capture, rejectsAnOutOfRangeTurretSpeed)
{
    const std::string connection = "option31:firmware=5:speed=580:" + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4662);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}


TEST_F(TestTek4662Capture, opensAQualifiedModifiedGrid)
{
    openPlotter("option31:firmware=5:units=modified:" + path);
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(3000, transform.current.v.xmax);
    EXPECT_FLOAT_EQ(2000, transform.current.v.ymax);
}

TEST_F(TestTek4662Capture, requiresQualifiedFirmwareForModifiedUnits)
{
    const std::string connection = "option31:firmware=4:units=modified:" + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4662);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}


TEST_F(TestTek4662, discardsUnsentMarks)
{
    open();
    line({10, 20}, {20, 20});

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestTek4662, preservesAMarkedSheet)
{
    open();
    line({10, 20}, {20, 20});
    ASSERT_TRUE(workstation->update());

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
}

TEST_F(TestTek4662, turnsOffWithThePenRaisedAtClose)
{
    open();
    line({0, 0}, {4, 4});

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ(std::string(1, graphMode) + " `` @aA" + graphMode + " `a A\x1b" "AF",
        stream->output);
}


TEST_F(TestTek4662Capture, opensAnExplicitDuplexEndpoint)
{
    std::ofstream endpoint(path, std::ios::binary);
    ASSERT_TRUE(endpoint);
    endpoint.close();

    openPlotter("duplex:" + path);

    EXPECT_TRUE(opened);
}

TEST_F(TestTek4662, waitsForDc1AfterDc3)
{
    gks::Tek4662Setup setup;
    setup.option31 = true;
    setup.flagging = true;
    open(setup, true);
    stream->replies = {"\x13", "\x11"};

    line({10, 20}, {30, 40});
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->replies.empty());
}

TEST_F(TestTek4662, refusesDrawingWhileThePlotterRemainsPaused)
{
    gks::Tek4662Setup setup;
    setup.option31 = true;
    setup.flagging = true;
    setup.timeout = std::chrono::milliseconds::zero();
    open(setup, true);
    stream->replies = {"\x13"};
    line({10, 20}, {30, 40});

    const bool written = workstation->update();

    EXPECT_FALSE(written);
    EXPECT_TRUE(stream->output.empty());
}


TEST(TestTek4662Replies, decodesASignedSizeFrameAcrossFragments)
{
    gks::Tek4662Setup setup;
    setup.signature = 'Z';
    std::string bytes = "Z!0";

    ASSERT_FALSE(gks::takeTek4662Reply(bytes, setup));
    bytes.append("<!%\"K\r");

    const std::optional<gks::Tek4662Reply> reply = gks::takeTek4662Reply(bytes, setup);
    ASSERT_TRUE(reply);
    EXPECT_EQ(gks::Tek4662ReplyKind::Size, reply->kind);
    EXPECT_EQ(3850, reply->first);
    EXPECT_EQ(0x8045, reply->second);
}

TEST(TestTek4662Replies, decodesARegisterThreeStatus)
{
    gks::Tek4662Setup setup;
    std::string bytes = " ! ;!6R\r";

    const std::optional<gks::Tek4662Reply> reply = gks::takeTek4662Reply(bytes, setup);

    ASSERT_TRUE(reply);
    EXPECT_EQ(gks::Tek4662ReplyKind::Status, reply->kind);
    EXPECT_EQ(3, reply->first);
    EXPECT_EQ(3820, reply->second);
}

TEST(TestTek4662Replies, keepsFlaggingOutsideTheControlReply)
{
    gks::Tek4662Setup setup;
    setup.replyEnd = gks::Tek4662ReplyEnd::CrEot;
    std::string bytes = "\x13" "A\x11\r\x04";

    const std::optional<gks::Tek4662Reply> reply = gks::takeTek4662Reply(bytes, setup);

    ASSERT_TRUE(reply);
    EXPECT_EQ(gks::Tek4662ReplyKind::Accepted, reply->kind);
    EXPECT_TRUE(reply->messageEnd);
}

TEST(TestTek4662Replies, refusesAMismatchedSizeProbe)
{
    gks::Tek4662Setup setup;
    setup.verifyPage = true;
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    sink->duplex = true;
    sink->replies = {"      C\r"};

    const std::unique_ptr<gks::Workstation> workstation =
        gks::openTek4662WithSink(std::move(sink), setup);

    EXPECT_FALSE(workstation);
}


TEST(TestTek4662Blocks, matchesTheManualChecksumExample)
{
    const std::string_view payload = "ABC";

    const std::string block = gks::frameTek4662Block('A', payload);

    EXPECT_EQ("\x1b" "A(ABC\x1b" "A)371\r", block);
}

TEST(TestTek4662Blocks, appliesEndAroundCarryToAFullPayload)
{
    const std::string payload(113, '~');

    const std::string block = gks::frameTek4662Block('A', payload);

    EXPECT_EQ(payload, block.substr(3, 113));
    EXPECT_EQ("\x1b" "A)2126\r", block.substr(116));
}

TEST(TestTek4662Blocks, splitsOnlyCompleteCoordinatesAtTheBlockLimit)
{
    std::string commands(1, graphMode);
    for (Gint index = 0; index < 46; ++index)
    {
        commands.append(" `` @");
    }
    bool graph = false;

    const std::optional<std::vector<std::string>> payloads =
        gks::splitTek4662Blocks(commands, graph);

    ASSERT_TRUE(payloads);
    ASSERT_EQ(3U, payloads->size());
    EXPECT_EQ(111U, (*payloads)[0].size());
    EXPECT_EQ(110U, (*payloads)[1].size());
    EXPECT_EQ(10U, (*payloads)[2].size());
}


TEST(TestTek4662Blocks, keepsAnEscapedLowYWithItsLowXAtTheBlockLimit)
{
    const std::string first = std::string(1, graphMode) + " `` @" + std::string(106, '@');
    const std::string address = "\x1b?A";
    bool graph = false;

    const std::optional<std::vector<std::string>> payloads =
        gks::splitTek4662Blocks(first + address, graph);

    ASSERT_TRUE(payloads);
    EXPECT_EQ((std::vector<std::string>{first, address}), *payloads);
}

TEST_F(TestTek4662, retransmitsTheSameBlockAfterAnExplicitRejection)
{
    gks::Tek4662Setup setup;
    setup.block = true;
    open(setup, true);
    stream->replies = {"I\r", "A\r"};

    line({0, 0}, {4, 4});
    ASSERT_TRUE(workstation->update());

    const std::string frame = "\x1b" "A(\x1d `` @aA\x1b" "A)684\r";
    EXPECT_EQ(frame + frame, stream->output);
}

TEST_F(TestTek4662, neverRetransmitsWithoutACompleteAcknowledgement)
{
    gks::Tek4662Setup setup;
    setup.block = true;
    open(setup, true);
    stream->replies = {"A"};

    line({0, 0}, {4, 4});
    const bool written = workstation->update();

    EXPECT_FALSE(written);
    EXPECT_EQ(1U, std::count(stream->output.begin(), stream->output.end(), '('));
}


class TestTek4662Gks : public TestGKSOpen
{
protected:
    void openPlotter(gks::Tek4662Setup setup)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            sink->duplex = true;
            stream = sink.get();
            return gks::openTek4662WithSink(std::move(sink), setup);
        });
        const Gint status = gopenws(wsId, nullptr, GWSTYPE_TEK4662);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 42;
    Hp2393aStream *stream = nullptr;
    bool opened = false;
};

TEST_F(TestTek4662Gks, mapsTheFrontPanelPositionToWorldSpace)
{
    gks::Tek4662Setup setup;
    setup.locator = true;
    openPlotter(setup);
    Glimit viewport{0, 400, 0, 400};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    stream->replies = {" !9", "2  @\r"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.25f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.y);
}

TEST_F(TestTek4662, turnsOffThePromptWhenInputEnds)
{
    gks::Tek4662Setup setup;
    setup.locator = true;
    open(setup, true);
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    input->end();

    EXPECT_EQ("\x1b" "AK\x1b" "AL", stream->output);
}


TEST_F(TestTek4662Gks, sendsDigitizeForAnExplicitSample)
{
    gks::Tek4662Setup setup;
    setup.locator = true;
    setup.continuousLocator = true;
    openPlotter(setup);
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    Gloc position{};
    stream->output.clear();
    stream->replies = {" !92  @\r"};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &position));

    EXPECT_EQ("\x1b" "AM", stream->output);
}

TEST_F(TestTek4662Gks, armsTheCallPanelForAnEvent)
{
    gks::Tek4662Setup setup;
    setup.locator = true;
    setup.continuousLocator = true;
    openPlotter(setup);
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    Gevent event{};
    stream->replies = {" !92  @\r"};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));

    EXPECT_NE(std::string::npos, stream->output.find("\x1b" "AK"));
}


class TestTek4662Controller : public gks::Tek4662GpibController
{
public:
    bool listen(Guint address, std::optional<Guint> secondary) override
    {
        events.push_back("L" + std::to_string(address)
            + (secondary ? "/" + std::to_string(*secondary) : ""));
        return true;
    }

    bool write(std::string_view data, bool eoi) override
    {
        events.push_back(std::string(data) + (eoi ? " [EOI]" : ""));
        return true;
    }

    bool unaddress() override
    {
        events.emplace_back("UNT/UNL");
        return true;
    }

    bool talk(Guint address) override
    {
        events.push_back("T" + std::to_string(address));
        return true;
    }

    gks::TerminalReadResult read(char *bytes, std::size_t capacity, bool wait) override
    {
        if (replies.empty())
        {
            return {wait ? gks::TerminalReadStatus::Closed : gks::TerminalReadStatus::Timeout, 0};
        }
        const std::size_t count = std::min(capacity, replies.front().size());
        std::copy_n(replies.front().data(), count, bytes);
        replies.front().erase(0, count);
        if (replies.front().empty())
        {
            replies.pop_front();
        }
        return {gks::TerminalReadStatus::Data, count};
    }

    bool servicePending(Guint address) override { return pendingService && address == 1; }

    bool serialPoll(Guint address) override
    {
        events.push_back("SRQ" + std::to_string(address));
        pendingService = false;
        return true;
    }

    bool pendingService = false;
    std::vector<std::string> events;
    std::deque<std::string> replies;
};

class TestTek4662GpibOutput : public testing::TestWithParam<bool> {};

TEST_P(TestTek4662GpibOutput, writesTheMoveWithItsCommandAddressAndEoi)
{
    const bool msa = GetParam();
    std::unique_ptr<TestTek4662Controller> controller = std::make_unique<TestTek4662Controller>();
    TestTek4662Controller *trace = controller.get();
    std::unique_ptr<gks::Workstation> workstation =
        gks::openTek4662WithController(std::move(controller), 1, msa);
    ASSERT_TRUE(workstation);
    const Gtran coordinates{{0, 3000, 0, 2000}, {0, 3000, 0, 2000}};

    workstation->polyline({{1000, 1000}, {1010, 1020}}, coordinates, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    const std::vector<std::string> expected = msa
        ? std::vector<std::string>{"L1/21", "50,50 [EOI]", "UNT/UNL",
            "L1/20", "50.5,51 [EOI]", "UNT/UNL"}
        : std::vector<std::string>{"L1", "M50,50 [EOI]", "UNT/UNL",
            "L1", "D50.5,51 [EOI]", "UNT/UNL"};
    EXPECT_EQ(expected, trace->events);
}

TEST_P(TestTek4662GpibOutput, batchesDrawPairsOnlyForDataByteCommands)
{
    const bool msa = GetParam();
    std::unique_ptr<TestTek4662Controller> controller = std::make_unique<TestTek4662Controller>();
    TestTek4662Controller *trace = controller.get();
    std::unique_ptr<gks::Workstation> workstation =
        gks::openTek4662WithController(std::move(controller), 1, msa);
    ASSERT_NE(nullptr, workstation);
    const Gtran coordinates{{0, 3000, 0, 2000}, {0, 3000, 0, 2000}};

    workstation->polyline({{1000, 1000}, {1010, 1020}, {1020, 1010}, {1030, 1040}},
        coordinates, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    const std::vector<std::string> expected = msa
        ? std::vector<std::string>{"L1/21", "50,50 [EOI]", "UNT/UNL",
            "L1/20", "50.5,51 [EOI]", "UNT/UNL", "L1/20", "51,50.5 [EOI]", "UNT/UNL",
            "L1/20", "51.5,52 [EOI]", "UNT/UNL"}
        : std::vector<std::string>{"L1", "M50,50 [EOI]", "UNT/UNL",
            "L1", "D50.5,51,51,50.5,51.5,52 [EOI]", "UNT/UNL"};
    EXPECT_EQ(expected, trace->events);
}

INSTANTIATE_TEST_SUITE_P(CommandForms, TestTek4662GpibOutput, testing::Bool());



class TestGpibPlotterOutput : public testing::TestWithParam<Gint>
{
protected:
    std::unique_ptr<gks::Workstation> open(Guint address)
    {
        std::unique_ptr<TestTek4662Controller> controller = std::make_unique<TestTek4662Controller>();
        trace = controller.get();
        switch (GetParam())
        {
        case GWSTYPE_HPGL:
            return gks::openHpglWithGpib(std::move(controller), address, gks::HpglPaper::A);
        case GWSTYPE_HP1350A:
            return gks::openHp1350aWithGpib(std::move(controller), address, {});
        default:
            return gks::openHp1351aWithGpib(std::move(controller), address, {});
        }
    }

    TestTek4662Controller *trace = nullptr;
};

TEST_P(TestGpibPlotterOutput, sendsNativeDrawingBytesToTheSpecifiedPrimaryListener)
{
    const std::unique_ptr<gks::Workstation> workstation = open(12);
    ASSERT_TRUE(workstation);
    trace->events.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    workstation->polyline({{10, 20}, {30, 40}}, coordinates, GLN_SOLID, 1, 1, nullptr);

    const bool updated = workstation->update();

    ASSERT_TRUE(updated);
    ASSERT_FALSE(trace->events.empty());
    ASSERT_EQ(0u, trace->events.size() % 3);
    std::string bytes;
    for (std::size_t index = 0; index < trace->events.size(); index += 3)
    {
        EXPECT_EQ("L12", trace->events[index]);
        EXPECT_EQ("UNT/UNL", trace->events[index + 2]);
        const std::string &record = trace->events[index + 1];
        ASSERT_GE(record.size(), 6u);
        EXPECT_EQ(" [EOI]", record.substr(record.size() - 6));
        bytes.append(record, 0, record.size() - 6);
    }
    EXPECT_NE(std::string::npos, bytes.find(GetParam() == GWSTYPE_HPGL ? "PD" : "PA"));
}

TEST_P(TestGpibPlotterOutput, rejectsAnOutOfRangePrimaryAddress)
{
    const std::unique_ptr<gks::Workstation> workstation = open(31);

    EXPECT_FALSE(workstation);
}

INSTANTIATE_TEST_SUITE_P(Plotter, TestGpibPlotterOutput,
    testing::Values(GWSTYPE_HPGL, GWSTYPE_HP1350A, GWSTYPE_HP1351A));

struct Tek4663ChannelCase
{
    gks::Tek4663GpibChannel channel;
    std::optional<Guint> secondary;
};

void PrintTo(const Tek4663ChannelCase &channel, std::ostream *output)
{
    switch (channel.channel)
    {
    case gks::Tek4663GpibChannel::Text: *output << "Text"; break;
    case gks::Tek4663GpibChannel::Draw: *output << "Draw"; break;
    case gks::Tek4663GpibChannel::Move: *output << "Move"; break;
    case gks::Tek4663GpibChannel::Command: *output << "Command"; break;
    }
    if (channel.secondary)
    {
        *output << " (function " << *channel.secondary << ')';
    }
}

class TestTek4663GpibFormat : public testing::TestWithParam<Tek4663ChannelCase> {};

TEST_P(TestTek4663GpibFormat, usesTheFormatsDocumentedFunctionChannel)
{
    const Tek4663ChannelCase channel = GetParam();

    const std::optional<gks::Tek4663GpibTransfer> transfer =
        gks::tek4663GpibTransfer(8, channel.channel);

    ASSERT_TRUE(transfer);
    EXPECT_EQ(channel.secondary, transfer->secondary);
}

INSTANTIATE_TEST_SUITE_P(Format1, TestTek4663GpibFormat, testing::Values(
    Tek4663ChannelCase{gks::Tek4663GpibChannel::Text, std::nullopt},
    Tek4663ChannelCase{gks::Tek4663GpibChannel::Draw, 20},
    Tek4663ChannelCase{gks::Tek4663GpibChannel::Move, 21},
    Tek4663ChannelCase{gks::Tek4663GpibChannel::Command, 32}));

class TestTek4662GpibInput : public testing::Test
{
protected:
    void beginInput(bool msa = false, bool immediate = false)
    {
        std::unique_ptr<TestTek4662Controller> controller = std::make_unique<TestTek4662Controller>();
        trace = controller.get();
        gks::Tek4662Setup setup;
        setup.locator = true;
        setup.gpibImmediate = immediate;
        workstation = gks::openTek4662WithController(std::move(controller), 1, msa, setup);
        ASSERT_TRUE(workstation);
        input = workstation->requestInput();
        ASSERT_TRUE(input);
        ASSERT_TRUE(input->begin({GNOECHO, {}}));
    }

    void TearDown() override
    {
        if (input)
        {
            input->end();
        }
    }

    std::unique_ptr<gks::Workstation> workstation;
    TestTek4662Controller *trace = nullptr;
    gks::RequestInput *input = nullptr;
};

TEST_F(TestTek4662GpibInput, readsTheCallPointInGdu)
{
    ASSERT_NO_FATAL_FAILURE(beginInput());
    trace->replies = {"+5.05E+1,+5.10E+1,0\r\n"};

    const gks::InputEvent point = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, point.kind);
    EXPECT_FLOAT_EQ(1010, point.position.x);
    EXPECT_FLOAT_EQ(1020, point.position.y);
}

TEST_F(TestTek4662GpibInput, turnsOffThePromptAfterCall)
{
    ASSERT_NO_FATAL_FAILURE(beginInput());
    trace->replies = {"50.5,51,0\r\n"};
    trace->events.clear();

    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);

    ASSERT_GE(trace->events.size(), 2U);
    EXPECT_EQ("T0 [EOI]", trace->events[trace->events.size() - 2]);
}


TEST_F(TestTek4662GpibInput, acknowledgesPendingServiceBeforeTalk)
{
    ASSERT_NO_FATAL_FAILURE(beginInput(true));
    trace->events.clear();
    trace->pendingService = true;
    trace->replies = {"0,0,1\r\n"};

    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);

    ASSERT_GE(trace->events.size(), 2U);
    EXPECT_EQ("SRQ1", trace->events[0]);
    EXPECT_EQ("T1", trace->events[1]);
}

TEST_F(TestTek4662GpibInput, requestsTheCurrentPositionInImmediateMode)
{
    ASSERT_NO_FATAL_FAILURE(beginInput(false, true));

    EXPECT_NE(trace->events.end(), std::find(trace->events.begin(), trace->events.end(), "G [EOI]"));
}

TEST_F(TestTek4662GpibInput, endsCallOnASingleStatusValue)
{
    ASSERT_NO_FATAL_FAILURE(beginInput());
    trace->replies = {"0\r\n"};

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Break, event.kind);
}


TEST_F(TestTek4662, emitsNoMoreCommandsAfterAPartialDraw)
{
    open();
    line({10, 20}, {20, 20});
    stream->failNextWrite = true;
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    line({20, 20}, {30, 20});
    const bool written = workstation->update();

    EXPECT_FALSE(written);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestTek4662, refusesOutputAfterAnIncompleteLocatorReply)
{
    gks::Tek4662Setup setup;
    setup.locator = true;
    open(setup, true);
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    stream->replies = {" !9"};
    ASSERT_EQ(gks::InputEventKind::Closed, input->read().kind);
    stream->output.clear();

    input->end();
    line({10, 20}, {30, 40});
    ASSERT_FALSE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestTek4662, refusesReplayAfterAnAmbiguousBlock)
{
    gks::Tek4662Setup setup;
    setup.block = true;
    open(setup, true);
    stream->replies = {"A"};
    line({10, 20}, {30, 40});
    ASSERT_FALSE(workstation->update());

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
}


struct Tek4662Mark
{
    Gipoint first;
    Gipoint last;

    bool operator==(const Tek4662Mark &other) const
    {
        return first.x == other.first.x && first.y == other.first.y
            && last.x == other.last.x && last.y == other.last.y;
    }
};

void PrintTo(const Tek4662Mark &mark, std::ostream *output)
{
    *output << "(" << mark.first.x << ", " << mark.first.y << ") to ("
        << mark.last.x << ", " << mark.last.y << ")";
}

std::optional<std::vector<Tek4662Mark>> decodeGraphCapture(std::string_view capture)
{
    std::vector<Tek4662Mark> strokes;
    Gipoint pen{};
    terminal_test::TekAddressCapture addresses;
    std::size_t offset = 0;
    while (offset < capture.size())
    {
        const bool move = capture[offset] == graphMode;
        offset += move ? 1 : 0;
        std::string address;
        if (!addresses.append(capture, offset, true, address, move))
        {
            return std::nullopt;
        }
        const Gipoint target{(address[3] - ' ') * 128 + (address[4] - '@') * 4 + (address[1] & 3),
            (address[0] - ' ') * 128 + (address[2] - '`') * 4 + ((address[1] >> 2) & 3)};
        if (!move)
        {
            strokes.push_back({pen, target});
        }
        pen = target;
    }
    return strokes;
}

TEST_F(TestTek4662Gks, producesTheExpectedMixedLineAndMarkerGeometry)
{
    openPlotter({});
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint line[]{{0.1f, 0.2f}, {0.3f, 0.4f}};
    Gpoint dot[]{{0.6f, 0.5f}};
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, dot));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::optional<std::vector<Tek4662Mark>> decoded = decodeGraphCapture(stream->output);
    const std::vector<Tek4662Mark> expected{{{10, 20}, {30, 40}}, {{59, 50}, {61, 50}}};
    ASSERT_TRUE(decoded);
    EXPECT_EQ(expected, *decoded);
}

TEST_F(TestTek4662, raisesThePenWhenTheLastAlphaPositionIsUnknown)
{
    open();
    workstation->drawText(labelAt({20, 20}), coordinates);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ(std::string(1, graphMode) + " `` @\x1b" "AF", stream->output);
}


TEST_F(TestTek4662, terminatesAlphaArgumentsWithoutMovingTheCarriage)
{
    open();
    workstation->drawText(labelAt({20, 20}), coordinates);

    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find('\r'));
    EXPECT_NE(std::string::npos, stream->output.find('\x1a'));
}
} // namespace

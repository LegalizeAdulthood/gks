#include <gks/whizzard_wire.h>
#include <gks/character_terminal.h>
#include <gks/whizzard.h>
#include <gks/whizzard1645.h>
#include <gks/tek4014.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <input_event_test.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <deque>
#include <ostream>

namespace gks
{
void PrintTo(const WhizzardGeometry &geometry, std::ostream *output)
{
    *output << geometry.width << " by " << geometry.height
        << " pixels, pitch " << geometry.pitch;
}

namespace whizzard
{
void PrintTo(ReplyTerminator terminator, std::ostream *output)
{
    constexpr const char *names[]{"CR", "CR LF", "CR EOT", "CR ETX"};
    *output << names[static_cast<unsigned>(terminator)];
}

void PrintTo(ReplyState state, std::ostream *output)
{
    constexpr const char *names[]{"Incomplete", "Ready", "Invalid"};
    *output << names[static_cast<unsigned>(state)];
}
}
}

namespace
{
using namespace gks::whizzard;

struct WhizzardStream : gks::TerminalByteSink
{
    std::string output;
    std::deque<std::string> replies;
    bool duplex = false;

    bool supportsRead() const override { return duplex; }

    gks::TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return replies.empty() ? gks::TerminalReadResult{gks::TerminalReadStatus::Timeout, 0}
            : readSome(bytes, capacity);
    }

    gks::TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        if (replies.empty())
        {
            return {gks::TerminalReadStatus::Closed, 0};
        }
        std::string &reply = replies.front();
        const std::size_t count = std::min(capacity, reply.size());
        std::copy_n(reply.data(), count, bytes);
        reply.erase(0, count);
        if (reply.empty())
        {
            replies.pop_front();
        }
        return {gks::TerminalReadStatus::Data, count};
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        output.append(bytes);
        return {bytes.size(), false};
    }
};

class TestWhizzard : public testing::Test
{
protected:
    explicit TestWhizzard(gks::WhizzardGeometry geometry = gks::whizzard1024) : geometry(geometry) {}

    const gks::WhizzardGeometry geometry;
    WhizzardStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    void SetUp() override
    {
        std::unique_ptr<WhizzardStream> sink = std::make_unique<WhizzardStream>();
        stream = sink.get();
        workstation = gks::openWhizzardWithSink(std::move(sink), geometry);
        ASSERT_TRUE(workstation);
    }
};

class TestWhizzardNativeVectors : public TestWhizzard,
    public testing::WithParamInterface<gks::WhizzardGeometry>
{
protected:
    TestWhizzardNativeVectors() : TestWhizzard(GetParam()) {}

    const Gfloat centerX = static_cast<Gfloat>(geometry.width / 2);
    const Gfloat centerY = static_cast<Gfloat>(geometry.height / 2);
    const Gtran deviceTransform{{0, 1000, 0, 950}, {0, 1000, 0, 950}};
};

TEST_P(TestWhizzardNativeVectors, packsSignedDeltasWithAnExactSharedMultiplier)
{
    stream->output.clear();
    const std::vector<Gpoint> points{{centerX, centerY}, {centerX + 35, centerY}, {centerX, centerY - 1}};

    workstation->polyline(points, deviceTransform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    const terminal_test::TerminalBytes expected{geometry.pitch == 4
        ? "\x1dKAKhP@@@@YCHc@N]?\x1d\x1f"
        : "\x1dKAKhP@@@@YAHc@N]?\x1d\x1f"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{stream->output}));
}

TEST_P(TestWhizzardNativeVectors, usesFixedXWhenShortDeltasCannotRepresentY)
{
    stream->output.clear();
    const std::vector<Gpoint> points{{centerX, centerY},
        {centerX + 15, centerY + 151}, {centerX + 30, centerY - 2}, {centerX + 45, centerY + 150}};

    workstation->polyline(points, deviceTransform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    const terminal_test::TerminalBytes expected{geometry.pitch == 4
        ? "\x1dKAKhP@@@@[@@|AI\\A?xAIX\x1d\x1f"
        : "\x1dKAKhP@@@@[@@^ADnA?|ADl\x1d\x1f"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{stream->output}));
}

INSTANTIATE_TEST_SUITE_P(Native, TestWhizzardNativeVectors,
    testing::Values(gks::whizzard1024, gks::whizzard1280));

class TestWhizzardResident : public terminal_test::TestTerminalCapture
{
protected:
    explicit TestWhizzardResident(Gwstype type = GWSTYPE_WHIZZARD1645)
        : TestTerminalCapture(type) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }

    static constexpr Gint segment = 1000000;
};

TEST_F(TestWhizzardResident, definesTheSegmentWithALocalName)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = readOutput().bytes.substr(before);
    const std::size_t open = commands.find("\x1d@A@A\x1f");
    ASSERT_NE(std::string::npos, open);
    EXPECT_NE(std::string::npos, commands.find("\x1d" "D\x1f", open));
}

TEST_F(TestWhizzardResident, repaintsTheSegmentByName)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1d~YI@A\x1f"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestWhizzardNativeView : public TestWhizzardResident
{
protected:
    Gint selectViewport(const Gwhizzardviewport &view)
    {
        Gescin input{};
        input.workstation = {wsId, &view, sizeof(view)};
        return gescape(GESC_WHIZZARD_SET_VIEWPORT, &input, 0, nullptr, nullptr);
    }

    const Gwhizzardviewport viewport{{512, 480}, {520, 486}, 1, 1};
};

TEST_F(TestWhizzardNativeView, selectsNativeClipCoordinatesForTheResidentSegment)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, selectViewport(viewport));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, commands.find("\x1dJ@AF@@@@@`@X\x1f"));
}

TEST_F(TestWhizzardNativeView, repaintsAnUnchangedViewportWithoutRewritingTheSegment)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, selectViewport(viewport));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, selectViewport(viewport));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1d~Yh@@@@@`@X\x1f"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestWhizzardNativeView, retainsTheViewportAtTheNextRetainedRedraw)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, selectViewport(viewport));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1d~Yh@@@@@`@X\x1f"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestWhizzardResident, hidesTheNamedSegment)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetvis(segment, GINVISIBLE));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, commands.find("\x1dH@Ax\x1f"));
}

TEST_F(TestWhizzardResident, restoresOverlapWhenDeletingTheTopSegment)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(segment + 1));
    Gpoint points[]{{0.25f, 0.75f}, {0.75f, 0.25f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gdelseg(segment + 1));

    EXPECT_EQ((terminal_test::TerminalBytes{
        "\x1d" "C@B\x1f\x1d~Y``@b@_|]|\x1f\x1d~YI@@\x1f\x1d~YI@A\x1f"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestWhizzardResident, translatesTheNamedSegmentByADeviceGridStep)
{
    Glimit viewport{0, 512, 0, 512};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Gfloat translate[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, translate));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, commands.find("\x1dJ@A@D@@@\x1f"));
}

TEST_F(TestWhizzardResident, abandonsAResidentBuildThatExceedsTheDefinitionBudget)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(segment + 1));
    std::vector<Gpoint> points(4000);
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        points[i] = i % 2 == 0 ? Gpoint{0.10f, 0.15f} : Gpoint{0.20f, 0.25f};
    }
    ASSERT_EQ(GERROR_NONE, gpolyline(static_cast<Gint>(points.size()), points.data()));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find("\x1d@A@"));
}

class TestWhizzard1280Resident : public TestWhizzardResident
{
protected:
    TestWhizzard1280Resident() : TestWhizzardResident(GWSTYPE_WHIZZARD1645_1280) {}
};

TEST_F(TestWhizzard1280Resident, usesThe1280PitchAndRepaintViewportForTranslation)
{
    Glimit viewport{0, 512, 0, 512};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Gfloat translate[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, translate));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1dJ@A@B@@@\x1f\x1d~Y`l@q@S~N~\x1f\x1d~YI@@\x1f\x1d~YI@A\x1f"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestWhizzard1280Resident, replaysTheHostVectorsWhenTranslationChangesTheClip)
{
    Glimit viewport{0, 512, 0, 512};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Gfloat translate[2][3]{{1, 0, 0.5f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, translate));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, commands.find("\x1d@A@A\x1f"));
    EXPECT_EQ(std::string::npos, commands.find("\x1dJ@A@"));
}

TEST_F(TestWhizzard, acceptsTheLargestResidentName)
{
    Gsegattr attributes{};
    attributes.seg = 2047;
    attributes.vis = GVISIBLE;
    stream->output.clear();

    ASSERT_TRUE(workstation->beginResidentSegment(attributes));
    ASSERT_TRUE(workstation->endResidentSegment());
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1d@A_?\x1f"));
}

TEST_F(TestWhizzard, reservesNameZeroForNonsegmentOutput)
{
    Gsegattr attributes{};
    attributes.vis = GVISIBLE;

    const bool opened = workstation->beginResidentSegment(attributes);

    EXPECT_FALSE(opened);
}

TEST_F(TestWhizzard, resumesNonsegmentOutputAfterClosingAResidentSegment)
{
    Gsegattr attributes{};
    attributes.seg = 1;
    attributes.vis = GVISIBLE;
    ASSERT_TRUE(workstation->beginResidentSegment(attributes));
    const std::vector<Gpoint> points{{0, 0.5f}, {1, 0.5f}};
    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->endResidentSegment());
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1dKAKhP`@eHQfPeH\x1f"}),
        (terminal_test::TerminalBytes{stream->output}));
}

TEST_F(TestWhizzard, startsWithAnEmptyNativeDisplayList)
{
    EXPECT_EQ("\x1f\x1d" "D~_B~AA~]@\x1f\x1dG~Z@~X\x1f", stream->output);
}

TEST_F(TestWhizzard, clearsTheDisplayListAndRepaints)
{
    stream->output.clear();

    const bool cleared = workstation->clear(GALWAYS);

    ASSERT_TRUE(cleared);
    EXPECT_EQ("\x1dG~X\x1f", stream->output);
}

TEST_F(TestWhizzard, closesTheActiveSegmentAndRestoresTerminalMode)
{
    stream->output.clear();

    const bool closed = workstation->close();

    ASSERT_TRUE(closed);
    EXPECT_EQ("\x1d" "D\x1f", stream->output);
}

TEST_F(TestWhizzard, clipsPolylinesBeforeEncodingVirtualCoordinates)
{
    stream->output.clear();
    const std::vector<Gpoint> points{{-0.5f, 0.5f}, {1.5f, 0.5f}};

    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1dKAKh" "P" "`" "@" "eHQfPeH\x1f", stream->output);
}

TEST_F(TestWhizzard, reusesDashAndColorStateForTheNextPolyline)
{
    const std::vector<Gpoint> points{{0, 0.5f}, {1, 0.5f}};
    workstation->polyline(points, transform, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->polyline(points, transform, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1dP" "`" "@eHQfPeH\x1f", stream->output);
}

TEST_F(TestWhizzard, encodesAHardwareDashPattern)
{
    const std::vector<Gpoint> points{{0, 0.5f}, {1, 0.5f}};
    stream->output.clear();

    workstation->polyline(points, transform, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("KiLoCp"));
}

class TestWhizzardLineTexture : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
public:
    TestWhizzardLineTexture() : TestTerminalCapture(GetParam()) {}
};

TEST_P(TestWhizzardLineTexture, listsStandardAndAdditionalTypes)
{
    Gint types[6]{};
    Glnfac facilities{};
    facilities.types = {numOf(types), types};
    Gint count{};

    const Gint status = ginqlinefacil(GetParam(), numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
        GLN_WHIZZARD_LONG_DASH, GLN_WHIZZARD_DASH_DOT_DOT}), (std::vector<Gint>{std::begin(types), std::end(types)}));
    EXPECT_EQ(numOf(types), count);
}

TEST_P(TestWhizzardLineTexture, selectsTheSameTextureOnceAcrossClippedPaths)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_WHIZZARD_LONG_DASH));
    Gpoint points[]{{-0.25f, 0.5f}, {1.25f, 0.5f}};
    const std::string texture = "Lo|@";

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    const std::size_t selected = bytes.find(texture);
    ASSERT_NE(std::string::npos, selected);
    EXPECT_EQ(std::string::npos, bytes.find(texture, selected + 1));
}

INSTANTIATE_TEST_SUITE_P(Native, TestWhizzardLineTexture,
    testing::Values(GWSTYPE_WHIZZARD1645, GWSTYPE_WHIZZARD1645_1280));

TEST_F(TestWhizzard, placesAPlusUsingTheNativeMarkerCommand)
{
    stream->output.clear();

    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform, nullptr,
        GMK_PLUS, 1, 1, 3);
    ASSERT_TRUE(workstation->update());

    ASSERT_TRUE(drawn);
    EXPECT_EQ("\x1dKAKh~J@+\\@cHeH\x1f", stream->output);
}

TEST_F(TestWhizzard, reusesTheSelectedMarker)
{
    ASSERT_TRUE(workstation->drawMarker({0.5f, 0.5f}, transform, nullptr, GMK_STAR, 1, 1, 3));
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({0.5f, 0.5f}, transform, nullptr, GMK_STAR, 1, 1, 3));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1d\\@cHeH\x1f", stream->output);
}

TEST_F(TestWhizzard, leavesClippedMarkersForTheVectorFallback)
{
    const Glimit clip{0.5f, 1, 0, 1};

    const bool drawn = workstation->drawMarker({0.5f, 0.5f}, transform, &clip,
        GMK_PLUS, 1, 1, 3);

    EXPECT_FALSE(drawn);
}

class TestWhizzardCells : public TestWhizzard
{
protected:
    const Gtran pixelTransform{{0, 1, 0, 1}, {0, 16, 0, 16}};
    gks::CellArray array{{{0, 0.125f}, {0.4375f, 0.0625f}}, {1, 1}, 1, {1}, {}};
};

TEST_F(TestWhizzardCells, packsSevenPixelsIntoOneFullAndOnePartialGroup)
{
    stream->output.clear();

    workstation->cellArray(array, pixelTransform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1d~^@~pF@@@H@\\@D~qA?A\x1f", stream->output);
}

TEST_F(TestWhizzardCells, replacesBackgroundPixelsAfterAForegroundCell)
{
    workstation->cellArray(array, pixelTransform);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();
    array.colors.front() = 0;

    workstation->cellArray(array, pixelTransform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1d~pF@@@H@\\@D~qA@@\x1f", stream->output);
}

TEST_F(TestWhizzardCells, clipsAReversedCellBeforeComputingItsPixelExtent)
{
    std::swap(array.rectangle.ul, array.rectangle.lr);
    array.clip = Glimit{0.125f, 0.25f, 0, 1};
    stream->output.clear();

    workstation->cellArray(array, pixelTransform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1d~^@~pF@H@H@L@D~qAG\x1f", stream->output);
}

TEST_F(TestWhizzardCells, readsTransmittedCellIndicesOnWriteOnlyConnections)
{
    workstation->cellArray(array, pixelTransform);
    ASSERT_TRUE(workstation->update());
    Gint index = -1;

    const bool read = workstation->readPixels({3, 2}, {1, 1}, &index, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(1, index);
}

class TestWhizzardPixels : public TestWhizzard
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWhizzard::SetUp());
        stream->duplex = true;
        stream->output.clear();
    }
};

TEST_F(TestWhizzardPixels, readsNativePixelsInTopDownOrder)
{
    stream->replies = {"BI", "\r"};
    Gint pixels[4]{};

    const bool read = workstation->readPixels({1, 2}, {2, 2}, pixels, 2);

    ASSERT_TRUE(read);
    EXPECT_EQ((std::vector<Gint>{0, 1, 1, 0}), (std::vector<Gint>{pixels, pixels + 4}));
}

TEST_F(TestWhizzardPixels, followsAFullRecordWithTheFinalRecord)
{
    stream->replies = {"@" + std::string(79, '@') + "\r", "BA\r"};
    std::vector<Gint> pixels(480, -1);

    const bool read = workstation->readPixels({0, 0}, {480, 1}, pixels.data(), pixels.size());

    ASSERT_TRUE(read);
    EXPECT_EQ(1, pixels[474]);
    EXPECT_EQ(0, pixels.back());
}

TEST_F(TestWhizzardPixels, rejectsAnOutsideWindowResponse)
{
    stream->replies = {"A\r"};
    Gint color = -1;

    const bool read = workstation->readPixels({0, 0}, {1, 1}, &color, 1);

    EXPECT_FALSE(read);
}

TEST_F(TestWhizzardPixels, doesNotPublishPixelsAfterAnIncompleteRecord)
{
    stream->replies = {"BA"};
    Gint color = -1;

    const bool read = workstation->readPixels({0, 0}, {1, 1}, &color, 1);

    EXPECT_FALSE(read);
    EXPECT_EQ(-1, color);
}

class TestWhizzardRequest : public TestWhizzardPixels
{
protected:
    gks::RequestInput *begin(GFunction function, Gesw echo = GECHO)
    {
        gks::RequestInput *input = workstation->requestInput();
        if (!input || !input->begin({echo, {0, 100, 0, 100}, {}, function}))
        {
            ADD_FAILURE() << "Could not begin the device request";
            return nullptr;
        }
        return input;
    }
};

TEST_F(TestWhizzardRequest, decodesACenteredJoystickLocator)
{
    stream->replies = {"@@@", "@@@\r"};
    gks::RequestInput *input = begin(GFN_REQUEST_LOCATOR);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent position = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(512, position.position.x);
    EXPECT_FLOAT_EQ(480, position.position.y);
    input->end();
}

TEST_F(TestWhizzardRequest, finishesAStrokeOnReturn)
{
    stream->replies = {"@@@@@@\r", "@@@@D@\r", "\r"};
    gks::RequestInput *input = begin(GFN_REQUEST_STROKE);
    ASSERT_NE(nullptr, input);
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Trigger, event.kind);
    input->end();
}

TEST_F(TestWhizzardRequest, decodesTheSignedValuatorMeasure)
{
    stream->replies = {"H@@\r"};
    gks::RequestInput *input = begin(GFN_REQUEST_VALUATOR);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->read();

    ASSERT_EQ(gks::InputEventKind::Valuator, event.kind);
    EXPECT_FLOAT_EQ(0, event.fraction);
    input->end();
}

TEST_F(TestWhizzardRequest, decodesNativeFunctionKeysAsChoices)
{
    stream->replies = {"O@@@@@@@@@\r"};
    gks::RequestInput *input = begin(GFN_REQUEST_CHOICE);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->read();

    ASSERT_EQ(gks::InputEventKind::Choice, event.kind);
    EXPECT_EQ(16, event.choice);
    input->end();
}

TEST_F(TestWhizzardRequest, decodesCrosshairsFromTheNativePickReply)
{
    stream->replies = {"@@@@D@H\r"};
    gks::RequestInput *input = begin(GFN_REQUEST_PICK);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_FLOAT_EQ(513, event.position.x);
    EXPECT_FLOAT_EQ(482, event.position.y);
    input->end();
}

TEST_F(TestWhizzardRequest, assemblesANativeKeyboardString)
{
    stream->replies = {"PA", "Z\r"};
    gks::RequestInput *input = begin(GFN_REQUEST_STRING, GNOECHO);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->read();

    ASSERT_EQ(gks::InputEventKind::Key, event.kind);
    EXPECT_EQ('Z', event.key);
    input->end();
}

TEST_F(TestWhizzardRequest, releasesTheDeviceAfterACancellation)
{
    stream->replies = {"\x03"};
    gks::RequestInput *input = begin(GFN_REQUEST_LOCATOR);
    ASSERT_NE(nullptr, input);
    ASSERT_EQ(gks::InputEventKind::Break, input->read().kind);
    stream->output.clear();

    input->end();

    EXPECT_EQ("\x1d" "qB\x1f", stream->output);
}

class TestWhizzardSample : public TestWhizzardPixels
{
protected:
    gks::RequestInput *sample(GFunction request)
    {
        gks::RequestInput *input = workstation->requestInput();
        if (!input)
        {
            ADD_FAILURE() << "Missing native input adapter";
            return nullptr;
        }
        const auto found = std::find(gks::inputRequests.begin(), gks::inputRequests.end(), request);
        const GFunction setMode = static_cast<GFunction>(GFN_SET_LOCATOR_MODE
            + (found - gks::inputRequests.begin()));
        EXPECT_EQ(GERROR_NONE, input->changeMode(setMode, 1, GSAMPLE, GNOECHO));
        input->selectPollDevice(request);
        return input;
    }
};

TEST_F(TestWhizzardSample, samplesTheLocatorWithoutBlocking)
{
    stream->replies = {"@@@@@@\r"};
    gks::RequestInput *input = sample(GFN_REQUEST_LOCATOR);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_NE(std::string::npos, stream->output.find("\x1drB\x1f"));
}

TEST_F(TestWhizzardSample, capturesAStrokePointWhenTheButtonIsPressed)
{
    stream->replies = {"A@@@@@\r"};
    gks::RequestInput *input = sample(GFN_REQUEST_STROKE);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, event.kind);
}

TEST_F(TestWhizzardSample, samplesAnEnabledValuator)
{
    stream->replies = {"H@@\r"};
    gks::RequestInput *input = sample(GFN_REQUEST_VALUATOR);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Valuator, event.kind);
}

TEST_F(TestWhizzardSample, resolvesTheFunctionKeyBitmap)
{
    stream->replies = {"@@@D@@@@@@\r"};
    gks::RequestInput *input = sample(GFN_REQUEST_CHOICE);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->poll();

    ASSERT_EQ(gks::InputEventKind::Choice, event.kind);
    EXPECT_EQ(3, event.choice);
}

TEST_F(TestWhizzardSample, samplesTheNativePickPosition)
{
    stream->replies = {"@@@@D@H\r"};
    gks::RequestInput *input = sample(GFN_REQUEST_PICK);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, event.kind);
}

TEST_F(TestWhizzardSample, samplesKeyboardCharactersWithoutReturn)
{
    stream->replies = {"@Ax\r"};
    gks::RequestInput *input = sample(GFN_REQUEST_STRING);
    ASSERT_NE(nullptr, input);

    const gks::InputEvent event = input->poll();

    ASSERT_EQ(gks::InputEventKind::Key, event.kind);
    EXPECT_EQ('x', event.key);
}

TEST_F(TestWhizzardSample, disablesTheNativeDeviceWhenReturningToRequest)
{
    stream->replies = {"@@@@@@\r"};
    gks::RequestInput *input = sample(GFN_REQUEST_LOCATOR);
    ASSERT_NE(nullptr, input);
    ASSERT_EQ(gks::InputEventKind::Position, input->poll().kind);
    stream->output.clear();

    const GError status = input->changeMode(GFN_SET_LOCATOR_MODE, 1, GREQUEST, GNOECHO);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("\x1dqB\x1f", stream->output);
}

class TestWhizzardEvent : public TestWhizzardPixels
{
protected:
    gks::RequestInput *subscribe(GFunction request)
    {
        gks::RequestInput *input = workstation->requestInput();
        if (!input)
        {
            ADD_FAILURE() << "Missing native event adapter";
            return nullptr;
        }
        const auto found = std::find(gks::inputRequests.begin(), gks::inputRequests.end(), request);
        const GFunction setMode = static_cast<GFunction>(GFN_SET_LOCATOR_MODE
            + (found - gks::inputRequests.begin()));
        EXPECT_EQ(GERROR_NONE, input->changeMode(setMode, 1, GEVENT, GNOECHO));
        input->selectPollDevice(std::nullopt);
        return input;
    }
};

TEST_F(TestWhizzardEvent, pollsTheNativeQueueWithAFiniteZeroTimeout)
{
    gks::RequestInput *input = subscribe(GFN_REQUEST_LOCATOR);
    ASSERT_NE(nullptr, input);
    stream->replies = {"\x60\r"};
    stream->output.clear();

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Idle, event.kind);
    EXPECT_EQ("\x1dj\x60" "@@\x1f", stream->output);
}

TEST_F(TestWhizzardEvent, routesAJoystickReportToLocatorAndStroke)
{
    gks::RequestInput *input = subscribe(GFN_REQUEST_LOCATOR);
    ASSERT_NE(nullptr, input);
    ASSERT_EQ(input, subscribe(GFN_REQUEST_STROKE));
    stream->replies = {"@B@@@@@@@\r"};

    const gks::InputEvent event = input->poll();

    ASSERT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_EQ(3u, event.targets);
}

TEST_F(TestWhizzardEvent, preservesOrderAcrossPhysicalPeripherals)
{
    gks::RequestInput *input = subscribe(GFN_REQUEST_CHOICE);
    ASSERT_NE(nullptr, input);
    ASSERT_EQ(input, subscribe(GFN_REQUEST_VALUATOR));
    stream->replies = {"@FO@@@@@@@@@@\r", "@E@H@@\r"};
    ASSERT_EQ(gks::InputEventKind::Choice, input->poll().kind);
    ASSERT_EQ(gks::InputEventKind::Trigger, input->poll().kind);

    const gks::InputEvent event = input->poll();

    ASSERT_EQ(gks::InputEventKind::Valuator, event.kind);
    EXPECT_EQ(4u, event.targets);
}

TEST_F(TestWhizzardEvent, routesAPickReportToHostPicking)
{
    gks::RequestInput *input = subscribe(GFN_REQUEST_PICK);
    ASSERT_NE(nullptr, input);
    stream->replies = {"@D@@@@@D@H\r"};

    const gks::InputEvent event = input->poll();

    ASSERT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_EQ(16u, event.targets);
}

TEST_F(TestWhizzardEvent, routesCompletedKeyboardStrings)
{
    gks::RequestInput *input = subscribe(GFN_REQUEST_STRING);
    ASSERT_NE(nullptr, input);
    stream->replies = {"@@@PAx\r"};
    ASSERT_EQ(gks::InputEventKind::Key, input->poll().kind);

    const gks::InputEvent event = input->poll();

    ASSERT_EQ(gks::InputEventKind::Trigger, event.kind);
    EXPECT_EQ(32u, event.targets);
}

TEST_F(TestWhizzardEvent, flushesThePhysicalQueueWhenStoppingAllSubscriptions)
{
    gks::RequestInput *input = subscribe(GFN_REQUEST_LOCATOR);
    ASSERT_NE(nullptr, input);
    stream->output.clear();

    input->stopContinuousInput();

    EXPECT_NE(std::string::npos, stream->output.find("\x1d~@\x1f"));
}

TEST_F(TestWhizzardEvent, preservesOutputWhileTheNativeQueueIsEnabled)
{
    ASSERT_NE(nullptr, subscribe(GFN_REQUEST_LOCATOR));
    stream->output.clear();
    const std::vector<Gpoint> points{{0, 0}, {1, 1}};

    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find('Q'));
}

class TestWhizzardEventGKS : public TestGKSOpen
{
protected:
    static constexpr Gint workstationId = 17;
    WhizzardStream *stream = nullptr;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<WhizzardStream> sink = std::make_unique<WhizzardStream>();
            stream = sink.get();
            stream->duplex = true;
            return gks::openWhizzardWithSink(std::move(sink));
        });
        const Gint status = gopenws(workstationId, nullptr, GWSTYPE_WHIZZARD1645);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(workstationId));
        }
        TestGKSOpen::TearDown();
    }
};

TEST_F(TestWhizzardEventGKS, flushesOnlyTheRequestedLogicalDevice)
{
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(workstationId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(workstationId, 1, GEVENT, GNOECHO));
    stream->replies = {"@FO@@@@@@@@@@\r", "@B@@@@@@@\r", "\x60\r"};
    Gevent event{};

    ASSERT_EQ(GERROR_NONE, gflushevents(workstationId, GCHOICE, 1));
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));

    EXPECT_EQ(GLOCATOR, event.inputClass);
}

class TestWhizzardHardwarePick : public TestWhizzardEventGKS
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWhizzardEventGKS::SetUp());
        Glimit viewport{0, 96, 0, 96};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(workstationId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(workstationId));
        ASSERT_NO_FATAL_FAILURE(addSegment(101, 42, 43));
        ASSERT_NO_FATAL_FAILURE(addSegment(202, 45, 78000));
        ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(workstationId));
        }
        TestWhizzardEventGKS::TearDown();
    }

    void addSegment(Gint segment, Gint firstId, Gint secondId)
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
        ASSERT_EQ(GERROR_NONE, gsetpickid(firstId));
        Gpoint first[]{{0.125f, 0.25f}, {0.5f, 0.25f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
        ASSERT_EQ(GERROR_NONE, gsetpickid(secondId));
        Gpoint second[]{{0.5f, 0.25f}, {0.875f, 0.25f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, second));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gsetdet(segment, GDETECTABLE));
    }

    static std::string fullPickReply(unsigned segment, unsigned label)
    {
        std::string reply(60, '@');
        reply[8] = gks::whizzard::encodeGroup(segment);
        reply[14] = gks::whizzard::encodeGroup(label);
        reply += gks::whizzard::encodeGroup((segment + label) % 63);
        reply += '\r';
        return reply;
    }
};

TEST_F(TestWhizzardHardwarePick, insertsPickLabelsIntoTheResidentDisplayList)
{
    const std::string &output = stream->output;

    EXPECT_NE(std::string::npos, output.find("\x1d" "LP@B\x1f"));
}

TEST_F(TestWhizzardHardwarePick, selectsSubsegmentEchoBeforeAnEchoedPick)
{
    ASSERT_EQ(GERROR_NONE, gsetpickmode(workstationId, 1, GREQUEST, GECHO));
    stream->output.clear();
    stream->replies = {fullPickReply(1, 2)};
    Gqpick result{};

    const Gint status = greqpick(workstationId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    const std::size_t echo = stream->output.find("\x1dI@APPA\x1f");
    const std::size_t read = stream->output.find("\x1dsDA@\x1f");
    ASSERT_NE(std::string::npos, read);
    EXPECT_LT(echo, read);
}

TEST_F(TestWhizzardHardwarePick, restoresWholeSegmentEchoAfterCancellation)
{
    ASSERT_EQ(GERROR_NONE, gsetpickmode(workstationId, 1, GREQUEST, GECHO));
    stream->output.clear();
    stream->replies = {"\x03"};
    Gqpick result{};

    const Gint status = greqpick(workstationId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    const std::size_t disable = stream->output.find("\x1dqD\x1f");
    ASSERT_NE(std::string::npos, disable);
    EXPECT_NE(std::string::npos, stream->output.find("\x1dI@APP@\x1f", disable));
}

TEST_F(TestWhizzardHardwarePick, leavesSegmentEchoLevelsAloneWhenEchoIsOff)
{
    ASSERT_EQ(GERROR_NONE, gsetpickmode(workstationId, 1, GREQUEST, GNOECHO));
    stream->output.clear();
    stream->replies = {fullPickReply(1, 2)};
    Gqpick result{};

    const Gint status = greqpick(workstationId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(std::string::npos, stream->output.find("\x1dI@APP"));
}

TEST_F(TestWhizzardHardwarePick, requestsTheFullResidentPickIdentity)
{
    stream->replies = {fullPickReply(1, 2)};
    Gqpick result{};

    const Gint status = greqpick(workstationId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(101, result.pick.segment);
    EXPECT_EQ(43, result.pick.identifier);
}

TEST_F(TestWhizzardHardwarePick, samplesTheSubsegmentLabel)
{
    ASSERT_EQ(GERROR_NONE, gsetpickmode(workstationId, 1, GSAMPLE, GNOECHO));
    stream->replies = {fullPickReply(2, 2)};
    Gqpick result{};

    const Gint status = gsamplepick(workstationId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(78000, result.pick.identifier);
}

TEST_F(TestWhizzardHardwarePick, queuesTheSubsegmentLabel)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(workstationId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetpickmode(workstationId, 1, GEVENT, GNOECHO));
    stream->replies = {"@D@" + fullPickReply(1, 1)};
    Gevent event{};
    Gqpick result{};

    const Gint status = gawaitevent(0, &event);
    const Gint pickStatus = ggetpick(&result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GERROR_NONE, pickStatus);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(42, result.pick.identifier);
}

TEST_F(TestWhizzardHardwarePick, resolvesThePrimitiveByCoordinatesForACompactReply)
{
    std::string reply{"@@A"};
    const Gipoint address = gks::whizzard1024.vectorAddress({32, 24});
    gks::whizzard::appendCoordinate(reply, static_cast<unsigned>(address.x));
    gks::whizzard::appendCoordinate(reply, static_cast<unsigned>(address.y));
    stream->replies = {reply + '\r'};
    Gqpick result{};

    const Gint status = greqpick(workstationId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(101, result.pick.segment);
    EXPECT_EQ(42, result.pick.identifier);
}

TEST_F(TestWhizzardHardwarePick, rejectsACorruptedPickBlock)
{
    std::string reply = fullPickReply(1, 2);
    reply[reply.size() - 2] = '@';
    stream->replies = {reply};
    Gqpick result{};

    const Gint status = greqpick(workstationId, 1, &result);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
}

class TestWhizzardTek : public testing::TestWithParam<Gwstype>
{
protected:
    WhizzardStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    void SetUp() override
    {
        std::unique_ptr<WhizzardStream> sink = std::make_unique<WhizzardStream>();
        stream = sink.get();
        workstation = gks::openTek4014WithSink(std::move(sink), GetParam());
        ASSERT_TRUE(workstation);
    }
};

TEST_P(TestWhizzardTek, opensTheOperatorSelectedEmulationInAlphaMode)
{
    EXPECT_EQ("\x1f", stream->output);
}

TEST_P(TestWhizzardTek, shortensTheSelectedCompatibilityAddressFormat)
{
    stream->output.clear();
    const std::vector<Gpoint> points{{0.25f, 0.25f}, {0.75f, 0.25f}};

    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    const bool enhanced = GetParam() == GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED;
    EXPECT_EQ((terminal_test::TerminalBytes{enhanced ? "\x1d ef FgfR" : "\x1d y Yy\"K"}),
        (terminal_test::TerminalBytes{stream->output}));
}

TEST_P(TestWhizzardTek, leavesUnsupportedBackgroundVectorsOutOfTheStream)
{
    stream->output.clear();
    const std::vector<Gpoint> points{{0, 0}, {1, 1}};

    workstation->polyline(points, transform, GLN_SOLID, 0, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

TEST_P(TestWhizzardTek, leavesSegmentReplayOnTheHost)
{
    const bool usesNativeSegments = workstation->supportsResidentSegments();

    EXPECT_FALSE(usesNativeSegments);
}

INSTANTIATE_TEST_SUITE_P(Compatibility, TestWhizzardTek,
    testing::Values(GWSTYPE_WHIZZARD1645_TEK4014, GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED));

struct WhizzardGinCase
{
    gks::TekGinTerminator terminator;
    std::string suffix;
};

class TestWhizzardGin : public testing::TestWithParam<WhizzardGinCase>
{
};

TEST_P(TestWhizzardGin, decodesAnEnhancedReportAndItsConfiguredSuffix)
{
    std::unique_ptr<WhizzardStream> sink = std::make_unique<WhizzardStream>();
    WhizzardStream *stream = sink.get();
    stream->duplex = true;
    stream->replies = {"a!0!0"};
    if (!GetParam().suffix.empty())
    {
        stream->replies.push_back(GetParam().suffix);
    }
    std::unique_ptr<gks::Workstation> workstation = gks::openTek4014WithSink(std::move(sink),
        GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED, GetParam().terminator);
    ASSERT_TRUE(workstation);
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GECHO, {0, 1000, 0, 1000}}));

    const gks::InputEvent event = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_FLOAT_EQ(192, event.position.x);
    EXPECT_TRUE(stream->replies.empty());
    input->end();
}

INSTANTIATE_TEST_SUITE_P(EmulationTerminators, TestWhizzardGin, testing::Values(
    WhizzardGinCase{gks::TekGinTerminator::None, ""},
    WhizzardGinCase{gks::TekGinTerminator::Cr, "\r"},
    WhizzardGinCase{gks::TekGinTerminator::EotCr, "\x04\r"}),
    ([](const testing::TestParamInfo<WhizzardGinCase> &info) {
        constexpr const char *names[]{"None", "Cr", "EotCr"};
        return names[info.index];
    }));

TEST(TestWhizzardGin, restoresAlphaAfterCancelledGin)
{
    std::unique_ptr<WhizzardStream> sink = std::make_unique<WhizzardStream>();
    WhizzardStream *stream = sink.get();
    stream->duplex = true;
    stream->replies = {"\x1b"};
    std::unique_ptr<gks::Workstation> workstation = gks::openTek4014WithSink(std::move(sink),
        GWSTYPE_WHIZZARD1645_TEK4014);
    ASSERT_TRUE(workstation);
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GECHO, {0, 100, 0, 100}}));
    ASSERT_EQ(gks::InputEventKind::Break, input->read().kind);
    stream->output.clear();

    input->end();

    EXPECT_EQ("\x1f", stream->output);
}

class TestWhizzardFill : public TestWhizzard
{
protected:
    gks::FillArea area{{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}},
        {}, GSOLID, 1, 1, {}, {}, {}, {}};
};

TEST_F(TestWhizzardFill, wrapsConvexFillInNativePolygonCommands)
{
    stream->output.clear();

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1dKAKh~H@A@DPadcdQdlcdQdlflQadcd~I\x1f", stream->output);
}

TEST_F(TestWhizzardFill, drawsAxisAlignedRectanglesWithTheShortFillCommand)
{
    area.points.push_back({0.25f, 0.75f});
    stream->output.clear();

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1dKAKh~N" "`" "adfldlcdA@D\x1f", stream->output);
}

TEST_F(TestWhizzardFill, usesClippedHostSpansWhenNativeFillWouldCrossTheClip)
{
    area.clip = Glimit{0, 0.5f, 0, 1};
    stream->output.clear();

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find('Q'));
    EXPECT_EQ(std::string::npos, stream->output.find("~H"));
}

class TestWhizzardHatch : public TestWhizzard,
    public testing::WithParamInterface<gks::WhizzardGeometry>
{
protected:
    TestWhizzardHatch() : TestWhizzard(GetParam()) {}

    gks::FillArea area{{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.375f}, {0.25f, 0.375f}},
        {}, GHATCH, -8, 1, {}, {}, {}, {}};
};

TEST_P(TestWhizzardHatch, usesTheHostScanlinePhaseAndSpacingInTheNativeRectangle)
{
    stream->output.clear();

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    const terminal_test::TerminalBytes expected{GetParam().width == 1024
        ? "\x1dKAKh~N" "\x60" "addTdlcdA@H\x1f"
        : "\x1dKAKh~N" "\x60" "lrrJnVqrA@D\x1f"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{stream->output}));
}

TEST_P(TestWhizzardHatch, usesIndividualSpansWhenClipped)
{
    area.clip = Glimit{0.4f, 0.6f, 0.25f, 0.375f};
    stream->output.clear();

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find('Q'));
    EXPECT_EQ(std::string::npos, stream->output.find("~N"));
}

TEST_P(TestWhizzardHatch, retainsSpansForChangingContourWidth)
{
    area.points[2].x = 0.5f;
    stream->output.clear();

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find('Q'));
    EXPECT_EQ(std::string::npos, stream->output.find("~N"));
}

INSTANTIATE_TEST_SUITE_P(Native, TestWhizzardHatch,
    testing::Values(gks::whizzard1024, gks::whizzard1280));

class TestWhizzardText : public TestWhizzard
{
protected:
    gks::Text text{{0.25f, 0.25f}, {0.09f, 0}, {0, 0.09f}, "Ab", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
};

TEST_F(TestWhizzardText, sendsTheNativeCharacterString)
{
    stream->output.clear();

    workstation->drawText(text, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1dKAKhPadcdXA@Ab\x1d\x1f", stream->output);
}

TEST_F(TestWhizzardText, reportsTheSameNativeCellsAsDrawing)
{
    Gextent extent{};

    const bool measured = workstation->textExtent(text, transform, extent);

    ASSERT_TRUE(measured);
    EXPECT_FLOAT_EQ(0.37f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.34f, extent.corner_3.y);
}

TEST_F(TestWhizzardText, usesStrokesWhenACharacterCellWouldCrossTheClip)
{
    text.clip = Glimit{0, 0.32f, 0, 1};
    stream->output.clear();

    workstation->drawText(text, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find('Q'));
    EXPECT_EQ(std::string::npos, stream->output.find("XA@"));
}

TEST_F(TestWhizzard, realizesRequestedRedAsMonochromeBackground)
{
    const Gcobundl requested{1, 0, 0};

    const Gcobundl realized = gks::realizeWhizzardColor(requested);

    EXPECT_FLOAT_EQ(0, realized.red);
    EXPECT_FLOAT_EQ(0, realized.green);
    EXPECT_FLOAT_EQ(0, realized.blue);
}

class TestWhizzardGeometry : public TestGKSOpen,
    public testing::WithParamInterface<std::pair<Gwstype, gks::WhizzardGeometry>>
{
};

TEST_P(TestWhizzardGeometry, reportsThePhysicalRasterSize)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GetParam().first, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GetParam().second.width, size.raster.x);
    EXPECT_EQ(GetParam().second.height, size.raster.y);
}

TEST_P(TestWhizzardGeometry, mapsCornersIntoCenteredVirtualCoordinates)
{
    const gks::WhizzardGeometry expected = GetParam().second;
    const gks::WhizzardGeometry geometry = GetParam().first == GWSTYPE_WHIZZARD1645
        ? gks::whizzard1024 : gks::whizzard1280;

    const Gipoint lower = geometry.vectorAddress({0, 0});
    const Gipoint upper = geometry.vectorAddress({static_cast<Gfloat>(expected.width - 1),
        static_cast<Gfloat>(expected.height - 1)});

    EXPECT_EQ(-expected.width * expected.pitch / 2, lower.x);
    EXPECT_EQ(-expected.height * expected.pitch / 2, lower.y);
    EXPECT_EQ(-lower.x - expected.pitch, upper.x);
    EXPECT_EQ(-lower.y - expected.pitch, upper.y);
}

INSTANTIATE_TEST_SUITE_P(Native, TestWhizzardGeometry, testing::Values(
    std::pair<Gwstype, gks::WhizzardGeometry>{GWSTYPE_WHIZZARD1645, {1024, 960, 4}},
    std::pair<Gwstype, gks::WhizzardGeometry>{GWSTYPE_WHIZZARD1645_1280, {1280, 960, 2}}));

TEST(TestWhizzardWire, framesACommandWithGraphicsAndTerminalControls)
{
    std::string output;

    appendCommand(output, "ABC");

    EXPECT_EQ("\x1d" "ABC\x1f", output);
}

TEST(TestWhizzardWire, encodesTheAllOnesGroupWithoutSendingDelete)
{
    const char encoded = encodeGroup(0x3f);

    EXPECT_EQ('?', encoded);
}

TEST(TestWhizzardWire, packsCoordinatesHighGroupFirst)
{
    std::string payload;

    appendCoordinate(payload, 0xfc1);

    EXPECT_EQ("?A", payload);
}

TEST(TestWhizzardWire, packsAWordWithReservedBitsClear)
{
    std::string payload;

    appendWord(payload, 0xf03f);

    EXPECT_EQ("O@?", payload);
}

TEST(TestWhizzardWire, preservesSevenBitTextAndEndsItWithGs)
{
    std::string payload;

    appendGraphicsString(payload, "Az?");

    EXPECT_EQ("Az?\x1d", payload);
}

class TestWhizzardReplies : public testing::TestWithParam<std::pair<ReplyTerminator, std::string>>
{
};

TEST_P(TestWhizzardReplies, decodesTheConfiguredTerminator)
{
    std::string input = "ABC" + GetParam().second + "DEF";
    std::string payload;

    const ReplyState state = takeReply(input, GetParam().first, payload);

    ASSERT_EQ(ReplyState::Ready, state);
    EXPECT_EQ("ABC", payload);
    EXPECT_EQ("DEF", input);
}

INSTANTIATE_TEST_SUITE_P(Terminators, TestWhizzardReplies, testing::Values(
    std::pair<ReplyTerminator, std::string>{ReplyTerminator::Cr, "\r"},
    std::pair<ReplyTerminator, std::string>{ReplyTerminator::CrLf, "\r\n"},
    std::pair<ReplyTerminator, std::string>{ReplyTerminator::CrEot, "\r\x04"},
    std::pair<ReplyTerminator, std::string>{ReplyTerminator::CrEtx, "\r\x03"}));

TEST(TestWhizzardWire, waitsForTheSecondByteOfAFragmentedTerminator)
{
    std::string input = "ABC\r";
    std::string payload;

    const ReplyState state = takeReply(input, ReplyTerminator::CrLf, payload);

    EXPECT_EQ(ReplyState::Incomplete, state);
    EXPECT_EQ("ABC\r", input);
}

TEST(TestWhizzardWire, rejectsAReplyWithAnUnexpectedTerminator)
{
    std::string input = "ABC\r\x04";
    std::string payload;

    const ReplyState state = takeReply(input, ReplyTerminator::CrLf, payload);

    EXPECT_EQ(ReplyState::Invalid, state);
}
}

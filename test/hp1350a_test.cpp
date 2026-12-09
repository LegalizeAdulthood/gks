#include <gks/character_terminal.h>
#include <gks/hp1350a.h>
#include <gks/hp135x_markers.h>
#include <gks/hp1350a_serial.h>
#include <gks/gkserror.h>
#include <gks/resident_segment_edit.h>
#include <gks/terminal_escapes.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>
#include <string>

namespace
{
class TestHp1350a : public TestGKSOpen
{
protected:
    void openDisplay(Gwstype type = GWSTYPE_HP1350A, std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        const Gint result = gopenws(wsId, connection.c_str(), type);
        opened = result == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, result);
    }

    void beginDrawing(Gwstype type = GWSTYPE_HP1350A, std::string_view options = {})
    {
        ASSERT_NO_FATAL_FAILURE(openDisplay(type, options));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    std::string capture() const
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    void closeDisplay()
    {
        if (active)
        {
            ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        ASSERT_EQ(GERROR_NONE, gclosews(wsId));
        opened = false;
    }

    void TearDown() override
    {
        if (opened)
        {
            closeDisplay();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 42;
    static std::string capturePath()
    {
        const testing::TestInfo *info = testing::UnitTest::GetInstance()->current_test_info();
        std::string filename = std::string(info->test_suite_name()) + "-" + info->name() + ".dat";
        std::replace(filename.begin(), filename.end(), '/', '-');
        return filename;
    }

    const std::string path = capturePath();
    bool opened = false;
    bool active = false;
};

TEST_F(TestHp1350a, isOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_HP1350A, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestHp1350a, isVector)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_HP1350A, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestHp1350a, hasNoInputDevices)
{
    Gnumdev input{};

    const Gint result = ginqnumavailinput(GWSTYPE_HP1350A, &input);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_F(TestHp1350a, usesAsymmetricDeviceLimits)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay());
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_EQ(0, transform.current.v.xmin);
    EXPECT_EQ(1022, transform.current.v.xmax);
    EXPECT_EQ(0, transform.current.v.ymin);
    EXPECT_EQ(1023, transform.current.v.ymax);
}

TEST_F(TestHp1350a, opensAndClosesABinaryCapture)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay());

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_TRUE(std::ifstream(path, std::ios::binary).is_open());
}
constexpr std::string_view startup = "\x03\x14:EM:EN:EX:SN:SX:UM:";

TEST_F(TestHp1350a, writesTheDocumentedStartup)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay());

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(startup, capture());
}

class Hp1350aSink : public gks::TerminalByteSink
{
public:
    explicit Hp1350aSink(std::string &output) : output(output) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        const std::size_t count = std::min(bytes.size(), limit);
        output.append(bytes.substr(0, count));
        return {count, fail};
    }

    std::size_t limit = std::string_view::npos;
    bool fail = false;

private:
    std::string &output;
};

TEST(TestHp1350aStream, rejectsAConnectionWhenStartupFails)
{
    std::string bytes;
    std::unique_ptr<Hp1350aSink> sink = std::make_unique<Hp1350aSink>(bytes);
    sink->fail = true;
    sink->limit = 0;

    const std::unique_ptr<gks::Workstation> display = gks::openHp1350aWithSink(std::move(sink));

    EXPECT_FALSE(display);
}
class TestHp1350aVectors : public testing::Test
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp1350aSink> transport = std::make_unique<Hp1350aSink>(bytes);
        sink = transport.get();
        display = gks::openHp1350aWithSink(std::move(transport));
        ASSERT_TRUE(display);
        bytes.clear();
    }

    void path(const std::vector<Gpoint> &points, const Glimit *clip = nullptr)
    {
        display->polyline(points, coordinates, GLN_SOLID, 1, 1, clip);
    }

    void queueTwoWordPaths(std::size_t count)
    {
        const std::vector<Gpoint> line{{1, 1}, {2, 2}};
        for (std::size_t i = 0; i < count; ++i)
        {
            path(line);
        }
    }

    const gks::Text label{{390, 440}, {48, 0}, {0, 48}, "1350A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    const Gtran coordinates{{0, 1022, 0, 1023}, {0, 1022, 0, 1023}};
    std::string bytes;
    Hp1350aSink *sink = nullptr;
    std::unique_ptr<gks::Workstation> display;
};

class TestHp1350aResidentFile : public TestHp1350aVectors
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1350aVectors::SetUp());
        path({{1, 1}, {2, 2}});
        Gsegattr attributes{};
        attributes.seg = 1;
        attributes.vis = GVISIBLE;
        ASSERT_TRUE(display->beginResidentSegment(attributes));
        path({{2, 2}, {3, 3}});
        ASSERT_TRUE(display->endResidentSegment());
        ASSERT_TRUE(display->update());
        bytes.clear();
    }

    bool edit(gks::ResidentSegmentEditKind kind, Gsegvis visibility = GVISIBLE)
    {
        return display->editResidentSegment({kind, 1, visibility, GUNDETECTABLE, {}});
    }
};

TEST_F(TestHp1350aResidentFile, blanksOnlyTheSelectedFile)
{
    ASSERT_TRUE(edit(gks::ResidentSegmentEditKind::Visibility, GINVISIBLE));

    ASSERT_TRUE(display->update());

    EXPECT_EQ("BF1,:", bytes);
}

TEST_F(TestHp1350aResidentFile, unblanksWithoutSendingVectors)
{
    ASSERT_TRUE(edit(gks::ResidentSegmentEditKind::Visibility, GINVISIBLE));
    ASSERT_TRUE(display->update());
    bytes.clear();

    ASSERT_TRUE(edit(gks::ResidentSegmentEditKind::Visibility));
    ASSERT_TRUE(display->update());

    EXPECT_EQ("UF1,:", bytes);
}

TEST_F(TestHp1350aResidentFile, restoresTheAppendPointerAfterErase)
{
    ASSERT_TRUE(edit(gks::ResidentSegmentEditKind::Delete));

    ASSERT_TRUE(display->update());

    EXPECT_EQ("EF1,:FL2,:", bytes);
}

TEST_F(TestHp1350aResidentFile, recoversErasedTrailingWordsInTheWordBudget)
{
    ASSERT_TRUE(edit(gks::ResidentSegmentEditKind::Delete));
    ASSERT_TRUE(display->update());
    bytes.clear();
    queueTwoWordPaths(1023);

    const bool updated = display->update();

    EXPECT_TRUE(updated);
    EXPECT_EQ(2046, std::count(bytes.begin(), bytes.end(), ';'));
}

TEST_F(TestHp1350aResidentFile, restoresBlankingAfterAWriteFailure)
{
    ASSERT_TRUE(edit(gks::ResidentSegmentEditKind::Visibility, GINVISIBLE));
    ASSERT_TRUE(display->update());
    sink->fail = true;
    sink->limit = 0;
    path({{4, 4}, {5, 5}});
    ASSERT_FALSE(display->update());
    sink->fail = false;
    sink->limit = std::string::npos;
    bytes.clear();

    ASSERT_TRUE(display->update());

    const std::size_t blank = bytes.rfind("BF1,:UM:");
    ASSERT_NE(std::string::npos, blank);
    EXPECT_EQ("BF1,:UM:", bytes.substr(blank));
}

TEST_F(TestHp1350aResidentFile, reusesTheCurrentRefreshWithoutWritingVectors)
{
    ASSERT_TRUE(display->redisplayResidentSegments());

    ASSERT_TRUE(display->update());

    EXPECT_TRUE(bytes.empty());
}

class TestHp135xResidentMemory : public testing::Test,
    public testing::WithParamInterface<Gwstype>
{
protected:
    void SetUp() override
    {
        const bool larger = GetParam() == GWSTYPE_HP1351A;
        capacity = larger ? 8192 : 2048;
        std::unique_ptr<Hp1350aSink> transport = std::make_unique<Hp1350aSink>(bytes);
        sink = transport.get();
        display = larger ? gks::openHp1351aWithSink(std::move(transport))
                         : gks::openHp1350aWithSink(std::move(transport));
        ASSERT_NE(nullptr, display);

        ASSERT_NO_FATAL_FAILURE(saveFile(1, {{1, 1}, {2, 2}}));
        std::vector<Gpoint> outline;
        for (std::size_t index = 0; index < capacity - 2; ++index)
        {
            outline.push_back({static_cast<Gfloat>(index % 1000),
                static_cast<Gfloat>(index / 1000)});
        }
        ASSERT_NO_FATAL_FAILURE(saveFile(2, outline));
        ASSERT_TRUE(display->update());
        bytes.clear();
    }

    void saveFile(Gint name, const std::vector<Gpoint> &points)
    {
        Gsegattr segment{};
        segment.seg = name;
        segment.vis = GVISIBLE;
        ASSERT_TRUE(display->beginResidentSegment(segment));
        draw(points, *display);
        ASSERT_TRUE(display->endResidentSegment());
    }

    static void draw(const std::vector<Gpoint> &points, gks::Workstation &target)
    {
        const Gtran coordinates{{0, 1020, 0, 1020}, {0, 1020, 0, 1020}};
        target.polyline(points, coordinates, GLN_SOLID, 1, 1, nullptr);
    }

    bool erase(Gint id)
    {
        return display->editResidentSegment(
            {gks::ResidentSegmentEditKind::Delete, id, GVISIBLE, GUNDETECTABLE, {}});
    }

    std::size_t capacity = 0;
    std::string bytes;
    Hp1350aSink *sink = nullptr;
    std::unique_ptr<gks::Workstation> display;
};

TEST_P(TestHp135xResidentMemory, reusesErasedTrailingWordsWithoutWritingTheNeighbor)
{
    ASSERT_TRUE(erase(2));
    ASSERT_TRUE(display->update());

    ASSERT_NO_FATAL_FAILURE(saveFile(3, {{8, 9}, {10, 11}}));
    ASSERT_TRUE(display->update());

    EXPECT_EQ("EF2,:FL2,:NF3,:PE0,:PA8,9;:PE1,:PA10,11;:SN:", bytes);
}

TEST_P(TestHp135xResidentMemory, keepsInteriorErasedWordsOutOfTheAppendRange)
{
    ASSERT_TRUE(erase(1));
    ASSERT_TRUE(display->update());
    Gsegattr segment{};
    segment.seg = 3;
    segment.vis = GVISIBLE;
    ASSERT_TRUE(display->beginResidentSegment(segment));
    draw({{8, 9}, {10, 11}}, *display);

    const bool finished = display->endResidentSegment();

    EXPECT_FALSE(finished);
}

TEST_P(TestHp135xResidentMemory, blocksResidentEditsAfterAPartialTransfer)
{
    ASSERT_TRUE(erase(2));
    ASSERT_NO_FATAL_FAILURE(saveFile(3, {{8, 9}, {10, 11}}));
    sink->limit = 8;
    sink->fail = true;
    ASSERT_FALSE(display->update());

    const bool deleted = erase(1);

    EXPECT_FALSE(deleted);
}

TEST_P(TestHp135xResidentMemory, rebuildsGeometryAndVisibilityAfterAPartialTransfer)
{
    ASSERT_TRUE(erase(2));
    ASSERT_NO_FATAL_FAILURE(saveFile(3, {{8, 9}, {10, 11}}));
    ASSERT_TRUE(display->editResidentSegment(
        {gks::ResidentSegmentEditKind::Visibility, 3, GINVISIBLE, GUNDETECTABLE, {}}));
    sink->limit = 8;
    sink->fail = true;
    ASSERT_FALSE(display->update());
    sink->limit = std::string_view::npos;
    sink->fail = false;
    bytes.clear();

    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("NF1,:PE0,:PA1,1;:PE1,:PA2,2;:SN:"));
    const std::string tail = "EF2,:FL2,:NF3,:PE0,:PA8,9;:PE1,:PA10,11;:SN:BF3,:UM:";
    ASSERT_GE(bytes.size(), tail.size());
    EXPECT_EQ(tail, bytes.substr(bytes.size() - tail.size()));
}

TEST_P(TestHp135xResidentMemory, blocksNewFilesUntilAPartialTransferIsRecovered)
{
    ASSERT_TRUE(erase(2));
    ASSERT_NO_FATAL_FAILURE(saveFile(3, {{8, 9}, {10, 11}}));
    sink->limit = 8;
    sink->fail = true;
    ASSERT_FALSE(display->update());
    Gsegattr segment{};
    segment.seg = 4;

    const bool began = display->beginResidentSegment(segment);

    EXPECT_FALSE(began);
}

INSTANTIATE_TEST_SUITE_P(Hp135x, TestHp135xResidentMemory,
    testing::Values(GWSTYPE_HP1350A, GWSTYPE_HP1351A));

class TestHp1350aCapacity : public TestHp1350aVectors,
    public testing::WithParamInterface<std::size_t>
{};

TEST_P(TestHp1350aCapacity, acceptsAPathWithinMemory)
{
    std::vector<Gpoint> points;
    for (std::size_t i = 0; i < GetParam(); ++i)
    {
        points.push_back({static_cast<Gfloat>(i % 1023), static_cast<Gfloat>(i / 1023)});
    }
    path(points);

    ASSERT_TRUE(display->update());

    EXPECT_EQ(GetParam(), std::count(bytes.begin(), bytes.end(), ';'));
}

INSTANTIATE_TEST_SUITE_P(PathWords, TestHp1350aCapacity, testing::Values(2047u, 2048u));

TEST_F(TestHp1350aVectors, rejectsAnUpdateThatWouldWrapMemory)
{
    queueTwoWordPaths(1024);
    ASSERT_TRUE(display->update());
    bytes.clear();
    path({{3, 3}, {4, 4}});

    EXPECT_FALSE(display->update());

    EXPECT_TRUE(bytes.empty());
}

TEST_F(TestHp1350aVectors, reclaimsAllWordsOfARejectedUpdate)
{
    queueTwoWordPaths(1025);
    ASSERT_FALSE(display->update());
    path({{3, 3}, {4, 4}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA3,3;:PE1,:PA4,4;:", bytes);
}

TEST_F(TestHp1350aVectors, batchesConnectedEndpoints)
{
    path({{0, 0}, {500, 500}, {1000, 0}, {0, 0}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA0,0;:PE1,:PA500,500;1000,0;0,0;:", bytes);
}

TEST_F(TestHp1350aVectors, clipsToInclusiveHardwareLimits)
{
    path({{-1, 1023}, {1024, 1023}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA0,1023;:PE1,:PA1022,1023;:", bytes);
}

TEST_F(TestHp1350aVectors, clipsToThePrimitiveRectangle)
{
    const Glimit clip{4, 11, 6, 14};
    path({{0, 10}, {20, 10}}, &clip);

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA4,10;:PE1,:PA11,10;:", bytes);
}

TEST_F(TestHp1350aVectors, movesBetweenUnconnectedRunsWithTheBeamOff)
{
    path({{0, 0}, {10, 10}});
    path({{20, 20}, {30, 30}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA0,0;:PE1,:PA10,10;:PE0,:PA20,20;:PE1,:PA30,30;:", bytes);
}
TEST_F(TestHp1350aVectors, rendersDashesWithBeamOffGaps)
{
    display->polyline({{0, 10}, {21, 10}}, coordinates, GLN_DASHED, 1, 1, nullptr);

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA0,10;:PE1,:PA8,10;:PE0,:PA13,10;:PE1,:PA21,10;:", bytes);
}

TEST_F(TestHp1350aVectors, budgetsTheExtraEndpointsOfAWideStroke)
{
    queueTwoWordPaths(1023);
    ASSERT_TRUE(display->update());
    bytes.clear();
    display->polyline({{4, 10}, {20, 10}}, coordinates, GLN_SOLID, 1, 4, nullptr);

    EXPECT_FALSE(display->update());

    EXPECT_TRUE(bytes.empty());
}

TEST_F(TestHp1350aVectors, keepsTheBeamSettingForAnEquivalentForeground)
{
    path({{1, 2}, {3, 4}});
    display->setColor(1, {1, 0.75f, 1});
    path({{3, 4}, {5, 6}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA1,2;:PE1,:PA3,4;:PA5,6;:", bytes);
}

TEST_F(TestHp1350aVectors, suppressesAnUnlitLine)
{
    display->setColor(1, {0, 0, 0});
    path({{1, 2}, {3, 4}});

    ASSERT_TRUE(display->update());

    EXPECT_TRUE(bytes.empty());
}
TEST_F(TestHp1350a, advertisesTheSharedMarkerTypes)
{
    Gint types[5]{};
    Gmkfac facilities{};
    facilities.types = {0, types};
    Gint total = 0;

    ASSERT_EQ(GERROR_NONE, ginqmarkerfacil(GWSTYPE_HP1350A, 5, &total, &facilities));

    EXPECT_EQ(5, facilities.types.number);
    EXPECT_EQ((std::vector<Gint>{GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS}),
        (std::vector<Gint>{types, types + facilities.types.number}));
}

TEST_F(TestHp1350a, clipsAMarkerAtTheRightBoundary)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    Gpoint point{1, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA97,50;:PE1,:PA100,50;:"
        "PE0,:PA100,47;:PE1,:PA100,53;:", capture());
}

TEST_F(TestHp1350a, retainsStrokeMarkerOrderingWithPolylines)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(1.25f));
    Gpoint point{0.5f, 0.5f};
    Gpoint first[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    Gpoint last[]{{0.8f, 0.8f}, {0.9f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, last));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA10,10;:PE1,:PA20,20;:"
        "PE0,:PA46,50;:PE1,:PA54,50;:PE0,:PA50,46;:PE1,:PA50,54;:"
        "PE0,:PA80,80;:PE1,:PA90,90;:", capture());
}
TEST_F(TestHp1350aVectors, writesTheManualNativeLabel)
{
    display->drawText(label, coordinates);

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA390,440;:PE1,:CS2,:TX1350A\x03:", bytes);
}

TEST_F(TestHp1350aVectors, reportsNativeLabelAdvance)
{
    Gextent extent{};

    ASSERT_TRUE(display->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(630, extent.concat.x);
}

TEST_F(TestHp1350aVectors, rotatesTheNativeLabelCounterclockwise)
{
    gks::Text vertical = label;
    vertical.base = {0, 48};
    vertical.up = {-48, 0};

    display->drawText(vertical, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA390,440;:PE1,:CS6,:TX1350A\x03:", bytes);
}

TEST_F(TestHp1350aVectors, reusesTheSelectedCharacterSize)
{
    gks::Text second = label;
    second.anchor = {600, 800};

    display->drawText(label, coordinates);
    display->drawText(second, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA390,440;:PE1,:CS2,:TX1350A\x03:"
        "PE0,:PA600,800;:PE1,:TX1350A\x03:", bytes);
}

TEST_F(TestHp1350aVectors, fallsBackForTextWithAnUnsupportedExpansion)
{
    gks::Text expanded = label;
    expanded.expansion = 1.5f;

    display->drawText(expanded, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("PA"));
    EXPECT_EQ(std::string::npos, bytes.find("TX"));
}

TEST_F(TestHp1350aVectors, budgetsEveryNativeTextCharacter)
{
    queueTwoWordPaths(1022);
    ASSERT_TRUE(display->update());
    bytes.clear();
    display->drawText(label, coordinates);

    EXPECT_FALSE(display->update());

    EXPECT_TRUE(bytes.empty());
}
TEST_F(TestHp1350aVectors, combinesNativeTicksForAPlusMarker)
{
    const Gpoint center{80, 70};

    ASSERT_TRUE(display->drawOrientedMarker(center, coordinates, nullptr,
        GMK_PLUS, 1, 1, 3, {0, 1}));
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA80,70;:PE1,:CS0,:TX\x0b\x0c\x03:", bytes);
}

TEST_F(TestHp1350aVectors, movesBetweenNativeTextAndMarkersWithTheBeamOff)
{
    display->drawText(label, coordinates);

    ASSERT_TRUE(display->drawOrientedMarker({80, 70}, coordinates, nullptr,
        GMK_DIAGONAL_CROSS, 1, 1, 3, {0, 1}));
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA390,440;:PE1,:CS2,:TX1350A\x03:"
        "PE0,:PA80,70;:PE1,:CS0,:TX\x0e\x03:", bytes);
}

TEST_F(TestHp1350aVectors, fallsBackWhenTheNativeMarkerWouldCrossTheClip)
{
    const Glimit clip{75, 100, 65, 80};

    const bool native = display->drawOrientedMarker({80, 70}, coordinates, &clip,
        GMK_DIAGONAL_CROSS, 2, 1, 6, {0, 1});

    EXPECT_FALSE(native);
}
TEST_F(TestHp1350aVectors, outlinesAHollowFill)
{
    const gks::FillArea area{{{10, 10}, {14, 10}, {14, 12}, {10, 12}},
        {}, GHOLLOW, 1, 1, {}, {}, {}, {}};

    display->fillArea(area, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA10,10;:PE1,:PA14,10;14,12;10,12;10,10;:", bytes);
}

TEST_F(TestHp1350aVectors, clipsSolidFillSpans)
{
    const gks::FillArea area{{{10, 10}, {14, 10}, {14, 12}, {10, 12}},
        Glimit{11, 13, 9, 13}, GSOLID, 1, 1, {}, {}, {}, {}};

    display->fillArea(area, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("PA11,11;:PE1,:PA13,11;:"));
}

TEST_F(TestHp1350aVectors, drawsOnlyTheLitPatternRuns)
{
    const std::shared_ptr<gks::IndexedPattern> pattern =
        std::make_shared<gks::IndexedPattern>(gks::IndexedPattern{{2, 1}, {1, 0}});
    const gks::FillArea area{{{10, 10}, {17, 10}, {17, 12}, {10, 12}},
        {}, GPATTERN, 1, 1, {4, 0}, {0, 1}, {10, 10}, pattern};

    display->fillArea(area, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("PA10,11;:PE1,:PA11,11;:"));
    EXPECT_NE(std::string::npos, bytes.find("PA14,11;:PE1,:PA15,11;:"));
    EXPECT_EQ(std::string::npos, bytes.find("12,11"));
}

TEST_F(TestHp1350aVectors, rejectsAnOversizedFillBeforeSendingItsSpans)
{
    queueTwoWordPaths(1023);
    ASSERT_TRUE(display->update());
    bytes.clear();
    const gks::FillArea area{{{10, 10}, {14, 10}, {14, 12}, {10, 12}},
        {}, GHOLLOW, 1, 1, {}, {}, {}, {}};
    display->fillArea(area, coordinates);

    EXPECT_FALSE(display->update());

    EXPECT_TRUE(bytes.empty());
}
TEST_F(TestHp1350aVectors, rendersTheClippedForegroundCellRun)
{
    const gks::CellArray array{{{10, 12}, {18, 10}}, {2, 1}, 2, {1, 0},
        Glimit{11, 16, 10, 12}};

    display->cellArray(array, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("PA11,11;:PE1,:PA13,11;:"));
    EXPECT_EQ(std::string::npos, bytes.find("15,11"));
}

TEST_F(TestHp1350aVectors, rejectsAnOversizedCellArrayUpdate)
{
    queueTwoWordPaths(1023);
    ASSERT_TRUE(display->update());
    bytes.clear();
    const gks::CellArray array{{{10, 13}, {18, 10}}, {1, 1}, 1, {1}, {}};
    display->cellArray(array, coordinates);

    EXPECT_FALSE(display->update());

    EXPECT_TRUE(bytes.empty());
}

TEST_F(TestHp1350a, pixelInquiryReportsUnavailableReadback)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay());
    const Gpoint point{0.5f, 0.5f};
    Gint color = 0;

    const Gint status = ginqpixel(wsId, &point, &color);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, status);
}
TEST_F(TestHp1350aVectors, clearsTheDisplayAndReclaimsItsMemory)
{
    queueTwoWordPaths(1024);
    ASSERT_TRUE(display->update());
    bytes.clear();

    ASSERT_TRUE(display->clear(GALWAYS));

    EXPECT_EQ("BM:EM:UM:", bytes);
}

TEST_F(TestHp1350aVectors, reloadsASmallerFrameWithRefreshBlanked)
{
    path({{1, 1}, {2, 2}, {3, 3}});
    ASSERT_TRUE(display->update());
    bytes.clear();

    ASSERT_TRUE(display->clearForRegeneration());
    path({{5, 5}, {6, 6}});
    ASSERT_TRUE(display->update());

    EXPECT_EQ("BM:EM:PE0,:PA5,5;:PE1,:PA6,6;:UM:", bytes);
}

TEST_F(TestHp1350aVectors, preflightsAReplacementBeforeBlankingTheDisplay)
{
    path({{1, 1}, {2, 2}});
    ASSERT_TRUE(display->update());
    bytes.clear();
    ASSERT_TRUE(display->clearForRegeneration());
    for (std::size_t i = 0; i < 1025; ++i)
    {
        path({{3, 3}, {4, 4}});
    }

    EXPECT_FALSE(display->update());

    EXPECT_TRUE(bytes.empty());
}

TEST_F(TestHp1350a, replaysAfterAViewportChange)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint line[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    Glimit viewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA10,10;:PE1,:PA20,20;:"
        "BM:EM:PE0,:PA20,20;:PE1,:PA40,40;:UM:", capture());
}
TEST_F(TestHp1350aVectors, retriesShortWritesWithoutDuplicatingBytes)
{
    sink->limit = 3;
    path({{5, 5}, {6, 6}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA5,5;:PE1,:PA6,6;:", bytes);
}

class TestHp1350aInterrupted : public TestHp1350aVectors,
    public testing::WithParamInterface<bool>
{};

TEST_P(TestHp1350aInterrupted, restartsAndRestoresTheDesiredDisplay)
{
    path({{1, 1}, {2, 2}});
    ASSERT_TRUE(display->update());
    bytes.clear();
    const bool interruptedText = GetParam();
    if (interruptedText)
    {
        display->drawText(label, coordinates);
    }
    else
    {
        path({{5, 5}, {6, 6}});
    }
    sink->limit = interruptedText ? 31 : 8;
    sink->fail = true;
    ASSERT_FALSE(display->update());
    bytes.clear();
    sink->limit = std::string_view::npos;
    sink->fail = false;

    ASSERT_TRUE(display->update());

    const std::string_view retried = interruptedText
        ? "PE0,:PA390,440;:PE1,:CS2,:TX1350A\x03:"
        : "PE0,:PA5,5;:PE1,:PA6,6;:";
    EXPECT_EQ(std::string(startup) + "BM:PE0,:PA1,1;:PE1,:PA2,2;:"
        + std::string(retried) + "UM:", bytes);
}

INSTANTIATE_TEST_SUITE_P(Commands, TestHp1350aInterrupted, testing::Bool());

TEST_F(TestHp1350aVectors, recoveryIsLocalToTheInterruptedDisplay)
{
    std::string otherBytes;
    const std::unique_ptr<gks::Workstation> other =
        gks::openHp1350aWithSink(std::make_unique<Hp1350aSink>(otherBytes));
    ASSERT_TRUE(other);
    path({{5, 5}, {6, 6}});
    sink->fail = true;
    sink->limit = 8;
    ASSERT_FALSE(display->update());
    sink->fail = false;

    ASSERT_TRUE(display->update());

    EXPECT_EQ(startup, otherBytes);
}
class Hp1350aSerialCapture : public gks::Hp1350aSerialSink
{
public:
    explicit Hp1350aSerialCapture(std::vector<std::string> &transfers) : transfers(transfers) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        transfers.emplace_back(bytes);
        return {bytes.size(), false};
    }

    bool waitForMemoryCommand() override
    {
        transfers.emplace_back("drain");
        return ready;
    }

    bool ready = true;

private:
    std::vector<std::string> &transfers;
};

TEST(TestHp1350aSerial, pacesStartupAtTheMemoryCommands)
{
    std::vector<std::string> transfers;
    std::unique_ptr<Hp1350aSerialCapture> sink = std::make_unique<Hp1350aSerialCapture>(transfers);

    const std::unique_ptr<gks::Workstation> display =
        gks::openHp1350aWithSink(std::move(sink));

    ASSERT_TRUE(display);
    EXPECT_EQ((std::vector<std::string>{"\x03\x14:EM:", "drain", "EN:", "drain",
        "EX:", "drain", "SN:SX:UM:", "drain"}), transfers);
}

TEST(TestHp1350aSerial, stopsSendingAtAMemoryCommandTimeout)
{
    std::vector<std::string> transfers;
    Hp1350aSerialCapture sink(transfers);
    sink.ready = false;

    EXPECT_FALSE(gks::writeHp1350aSerialCommands(sink, "BM:EM:UM:"));

    EXPECT_EQ((std::vector<std::string>{"BM:", "drain"}), transfers);
}

TEST(TestHp1350aSerial, drainsResidentFileEditsBeforeSendingSubsequentCommands)
{
    std::vector<std::string> transfers;
    Hp1350aSerialCapture sink(transfers);

    ASSERT_TRUE(gks::writeHp1350aSerialCommands(sink, "BF1,:UF1,:EF1,:FL4,:"));

    EXPECT_EQ((std::vector<std::string>{"BF1,:", "drain", "UF1,:", "drain",
        "EF1,:", "drain", "FL4,:"}), transfers);
}

TEST(TestHp1350aSerial, leavesTextAndControlBytesIntact)
{
    std::vector<std::string> transfers;
    Hp1350aSerialCapture sink(transfers);

    ASSERT_TRUE(gks::writeHp1350aSerialCommands(sink, "TXabc:EM:\x03:UM:"));

    EXPECT_EQ((std::vector<std::string>{"TXabc:EM:\x03:UM:", "drain"}), transfers);
}

TEST_F(TestHp1350a, rejectsSerialWithoutAPort)
{
    const std::string address = "serial:";

    const Gint status = gopenws(wsId, address.c_str(), GWSTYPE_HP1350A);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
TEST_F(TestHp1350a, realizesTheFixedUnlitBackground)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay());
    Gcobundl requested{1, 1, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &requested));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 0, GREALIZED, &realized));

    EXPECT_EQ(0, realized.red);
    EXPECT_EQ(0, realized.green);
    EXPECT_EQ(0, realized.blue);
}

TEST_F(TestHp1350a, encodesAMixedDisplayThroughPublicGks)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Glimit viewport{0, 1000, 0, 1000};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gtxfp nativeFont{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&nativeFont));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.048f));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    Gpoint triangle[]{{0, 0}, {0.5f, 0.5f}, {1, 0}, {0, 0}};
    Gpoint title{0.390f, 0.440f};
    Gpoint marker{0.700f, 0.300f};

    ASSERT_EQ(GERROR_NONE, gpolyline(4, triangle));
    ASSERT_EQ(GERROR_NONE, gtext(&title, "1350A"));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA0,0;:PE1,:PA500,500;1000,0;0,0;:"
        "PE0,:PA390,440;:PE1,:CS2,:TX1350A\x03:"
        "PE0,:PA700,300;:PE1,:CS0,:TX\x0b\x0c\x03:", capture());
}

TEST_F(TestHp1350a, defersOutputUntilTheWorkstationIsUpdated)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Gpoint line[]{{0.1f, 0.2f}, {0.3f, 0.4f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));

    EXPECT_EQ(startup, capture());
}

TEST_F(TestHp1350a, deliversDeferredOutputDuringAnExplicitUpdate)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Gpoint line[]{{0.1f, 0.2f}, {0.3f, 0.4f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ(std::string(startup) + "PE0,:PA10,20;:PE1,:PA30,40;:", capture());
}

TEST_F(TestHp1350a, replaysVisibleSegmentsInPriorityOrder)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint first[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    Gpoint second[]{{0.3f, 0.3f}, {0.4f, 0.4f}};
    Gpoint hidden[]{{0.5f, 0.5f}, {0.6f, 0.6f}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gcreateseg(2));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, second));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gcreateseg(3));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, hidden));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetsegpri(1, 1));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(2, 0));
    ASSERT_EQ(GERROR_NONE, gsetvis(3, GINVISIBLE));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    const std::string commands = capture();
    const std::size_t reload = commands.rfind("BM:EM:");
    ASSERT_NE(std::string::npos, reload);
    EXPECT_EQ("BM:EM:EN:SN:NF1,:PE0,:PA30,30;:PE1,:PA40,40;:SN:"
        "NF2,:PE0,:PA10,10;:PE1,:PA20,20;:SN:UM:", commands.substr(reload));
}
class TestHp135xResidentEdits : public TestHp1350a,
    public testing::WithParamInterface<Gwstype>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1350a::SetUp());
        ASSERT_NO_FATAL_FAILURE(beginDrawing(GetParam()));
    }

    void lineInSegment(Gint name, Gpoint first, Gpoint last)
    {
        Gpoint line[]{first, last};
        ASSERT_EQ(GERROR_NONE, gcreateseg(name));
        ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }

    Gint present(Gint blanked, Gint hide, Gint show)
    {
        const Ghp135xpicture request{blanked, hide, show};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_HP135X_SET_PICTURE, &input, 0, nullptr, nullptr);
    }

    void makeResident()
    {
        ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
        ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    }
};

TEST_P(TestHp135xResidentEdits, blanksThePictureWithoutErasingMemory)
{
    ASSERT_NO_FATAL_FAILURE(lineInSegment(101, {0.1f, 0.2f}, {0.3f, 0.4f}));
    ASSERT_NO_FATAL_FAILURE(makeResident());
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, present(1, -1, -1));

    EXPECT_EQ("BM:", capture().substr(before));
}

TEST_P(TestHp135xResidentEdits, unblanksWithTheOriginalFileVisibility)
{
    ASSERT_NO_FATAL_FAILURE(lineInSegment(101, {0.1f, 0.2f}, {0.3f, 0.4f}));
    ASSERT_NO_FATAL_FAILURE(makeResident());
    ASSERT_EQ(GERROR_NONE, present(1, -1, -1));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, present(0, -1, -1));

    EXPECT_EQ("UM:", capture().substr(before));
}

TEST_P(TestHp135xResidentEdits, switchesBetweenResidentFrames)
{
    ASSERT_NO_FATAL_FAILURE(lineInSegment(101, {0.1f, 0.2f}, {0.3f, 0.4f}));
    ASSERT_NO_FATAL_FAILURE(lineInSegment(202, {0.5f, 0.6f}, {0.7f, 0.8f}));
    ASSERT_NO_FATAL_FAILURE(makeResident());
    ASSERT_EQ(GERROR_NONE, present(-1, 202, -1));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, present(-1, 101, 202));

    EXPECT_EQ("BF1,:UF2,:", capture().substr(before));
}

TEST_P(TestHp135xResidentEdits, patchesOnlyTheTransformedResidentFile)
{
    ASSERT_NO_FATAL_FAILURE(lineInSegment(101, {0.1f, 0.2f}, {0.3f, 0.4f}));
    ASSERT_NO_FATAL_FAILURE(lineInSegment(202, {0.5f, 0.6f}, {0.7f, 0.8f}));
    ASSERT_NO_FATAL_FAILURE(makeResident());
    const std::size_t before = capture().size();
    const Gfloat translation[2][3]{{1, 0, 0.1f}, {0, 1, 0.1f}};

    const Gint status = gsetsegtran(101, translation);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("FL0,:NF1,:PE0,:PA20,30;:PE1,:PA40,50;:SN:FL4,:",
        capture().substr(before));
}

TEST_P(TestHp135xResidentEdits, appendsAtTheEndAfterPatchingAFile)
{
    ASSERT_NO_FATAL_FAILURE(lineInSegment(101, {0.1f, 0.2f}, {0.3f, 0.4f}));
    ASSERT_NO_FATAL_FAILURE(lineInSegment(202, {0.5f, 0.6f}, {0.7f, 0.8f}));
    ASSERT_NO_FATAL_FAILURE(makeResident());
    const Gfloat translation[2][3]{{1, 0, 0.1f}, {0, 1, 0.1f}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(101, translation));
    const std::size_t before = capture().size();
    Gpoint line[]{{0.4f, 0.5f}, {0.6f, 0.7f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));

    const std::string commands = capture().substr(before);
    EXPECT_NE(std::string::npos, commands.find("PE0,:PA40,50;:PE1,:PA60,70;:"));
    EXPECT_EQ(std::string::npos, commands.find("NF"));
}

TEST_P(TestHp135xResidentEdits, erasesTheObsoleteTailOfAClippedReplacement)
{
    Gpoint line[]{{0.1f, 0.2f}, {0.4f, 0.2f}, {0.8f, 0.2f}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(101));
    ASSERT_EQ(GERROR_NONE, gpolyline(3, line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_NO_FATAL_FAILURE(lineInSegment(202, {0.5f, 0.6f}, {0.7f, 0.8f}));
    ASSERT_NO_FATAL_FAILURE(makeResident());
    const std::size_t before = capture().size();
    const Gfloat translation[2][3]{{1, 0, 0.7f}, {0, 1, 0}};

    ASSERT_EQ(GERROR_NONE, gsetsegtran(101, translation));

    EXPECT_EQ("EF1,:FL0,:NF1,:PE0,:PA80,20;:PE1,:PA100,20;:SN:FL5,:",
        capture().substr(before));
}

TEST_P(TestHp135xResidentEdits, replaysThePictureWhenReplacementExceedsTheFile)
{
    Gpoint line[]{{0.1f, 0.1f}, {0.9f, 0.5f}, {0.1f, 0.9f}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(101));
    ASSERT_EQ(GERROR_NONE, gpolyline(3, line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_NO_FATAL_FAILURE(lineInSegment(202, {0.5f, 0.6f}, {0.7f, 0.8f}));
    ASSERT_NO_FATAL_FAILURE(makeResident());
    const std::size_t before = capture().size();
    const Gfloat translation[2][3]{{1, 0, 0.2f}, {0, 1, 0}};

    ASSERT_EQ(GERROR_NONE, gsetsegtran(101, translation));

    const std::string commands = capture().substr(before);
    EXPECT_EQ(0u, commands.find("BM:EM:"));
    EXPECT_NE(std::string::npos, commands.find("NF2,:"));
}

INSTANTIATE_TEST_SUITE_P(Hp135x, TestHp135xResidentEdits,
    testing::Values(GWSTYPE_HP1350A, GWSTYPE_HP1351A));

class TestHp1350aColor : public TestHp1350a
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1350a::SetUp());
        ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1350A, "color=1338a-file:"));
    }

    void drawLine(Gint index, Gfloat y)
    {
        Gpoint line[]{{0.1f, y}, {0.2f, y}};
        ASSERT_EQ(GERROR_NONE, gsetlinecolorind(index));
        ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    }
};

TEST_F(TestHp1350aColor, realizesColorsFromThe1338aPalette)
{
    Gcobundl requested{0.8f, 0.9f, 0.1f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &requested));
    Gcobundl actual{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 3, GREALIZED, &actual));

    EXPECT_EQ(1, actual.red);
    EXPECT_EQ(1, actual.green);
    EXPECT_EQ(0, actual.blue);
}

TEST_F(TestHp1350aColor, replaysRedAndGreenInDistinctPhysicalFiles)
{
    Gcobundl green{0, 1, 0};
    Gcobundl red{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &green));
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &red));
    ASSERT_EQ(GERROR_NONE, gcreateseg(100));
    ASSERT_NO_FATAL_FAILURE(drawLine(1, 0.1f));
    ASSERT_NO_FATAL_FAILURE(drawLine(2, 0.2f));
    ASSERT_NO_FATAL_FAILURE(drawLine(1, 0.3f));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = capture().substr(before);
    EXPECT_NE(std::string::npos, commands.find("NF1,:PE0,:PA10,10;:PE1,:PA20,10;:"
        "SN:NF41,:PE0,:PA10,20;:PE1,:PA20,20;:SN:NF1,:PE0,:PA10,30;:PE1,:PA20,30;:"));
}

TEST_F(TestHp1350aColor, hidesRedByItsPhysicalFileAlias)
{
    Gcobundl green{0, 1, 0};
    Gcobundl red{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &green));
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &red));
    ASSERT_EQ(GERROR_NONE, gcreateseg(100));
    ASSERT_NO_FATAL_FAILURE(drawLine(1, 0.1f));
    ASSERT_NO_FATAL_FAILURE(drawLine(2, 0.2f));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gsetvis(100, GINVISIBLE));

    EXPECT_EQ("BF1,:BF9,:", capture().substr(before));
}

TEST(TestHp1351aFileColorRecovery, restoresTheColorFilesAfterAShortWrite)
{
    std::string bytes;
    std::unique_ptr<Hp1350aSink> transport = std::make_unique<Hp1350aSink>(bytes);
    Hp1350aSink *const sink = transport.get();
    gks::Hp1351aOptions options;
    options.color = gks::Hp135xColorMode::File;
    std::unique_ptr<gks::Workstation> display = gks::openHp1351aWithSink(std::move(transport), options);
    ASSERT_NE(nullptr, display);
    Gsegattr segment{};
    segment.seg = 1;
    segment.vis = GVISIBLE;
    ASSERT_TRUE(display->beginResidentSegment(segment));
    display->setColor(1, {1, 0, 0});
    display->setColor(2, {0, 1, 0});
    const Gtran transform{{0, 100, 0, 100}, {0, 100, 0, 100}};
    display->polyline({{10, 10}, {20, 20}}, transform, GLN_SOLID, 1, 1, nullptr);
    display->polyline({{30, 30}, {40, 40}}, transform, GLN_SOLID, 2, 1, nullptr);
    ASSERT_TRUE(display->endResidentSegment());
    sink->limit = 4;
    sink->fail = true;
    ASSERT_FALSE(display->update());
    sink->limit = std::string_view::npos;
    sink->fail = false;
    bytes.clear();

    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("NF49,:PE0,:PA10,10;:PE1,:PA20,20;:"
        "SN:NF1,:PE0,:PA30,30;:PE1,:PA40,40;:SN:UM:"));
}

class TestHp1351aFileColor : public TestHp1350a
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1350a::SetUp());
        ASSERT_NO_FATAL_FAILURE(beginColorDrawing("color=1338a-file:"));
    }

    void beginColorDrawing(std::string_view options)
    {
        ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A, options));
        Gcobundl green{0, 1, 0};
        Gcobundl yellow{1, 1, 0};
        Gcobundl red{1, 0, 0};
        ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &green));
        ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &yellow));
        ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &red));
    }

    void drawPicture()
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(100));
        for (Gint color = 1; color <= 3; ++color)
        {
            const Gfloat y = color / 10.0f;
            Gpoint line[]{{0.1f, y}, {0.2f, y}};
            ASSERT_EQ(GERROR_NONE, gsetlinecolorind(color));
            ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
        }
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_F(TestHp1351aFileColor, writesTheDocumentedColorGroups)
{
    ASSERT_NO_FATAL_FAILURE(drawPicture());
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = capture().substr(before);
    EXPECT_NE(std::string::npos, commands.find("NF1,:PE0,:PA10,10;:PE1,:PA20,10;:"
        "SN:NF33,:PE0,:PA10,20;:PE1,:PA20,20;:SN:NF49,:PE0,:PA10,30;:PE1,:PA20,30;:"));
}

TEST_F(TestHp1351aFileColor, hidesAllTheResidentColorFilesTogether)
{
    ASSERT_NO_FATAL_FAILURE(drawPicture());
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gsetvis(100, GINVISIBLE));

    EXPECT_EQ("BF1,:BF33,:BF49,:", capture().substr(before));
}

TEST_F(TestHp1351aFileColor, reallocatesTheFileWhenAColorRepresentationChanges)
{
    ASSERT_NO_FATAL_FAILURE(drawPicture());
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = capture().size();
    Gcobundl red{1, 0, 0};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &red));

    const std::string commands = capture().substr(before);
    EXPECT_NE(std::string::npos, commands.find("NF49,:PE0,:PA10,10;:PE1,:PA20,10;:"));
}

class TestHp1351aAuxColor : public TestHp1351aFileColor
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1350a::SetUp());
        ASSERT_NO_FATAL_FAILURE(beginColorDrawing("color=1338a-aux:"));
    }
};

TEST_F(TestHp1351aAuxColor, selectsTheAuxiliaryColorForEachRun)
{
    ASSERT_NO_FATAL_FAILURE(drawPicture());
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = capture().substr(before);
    EXPECT_NE(std::string::npos, commands.find("NF1,:WX0,:PE0,:PA10,10;:PE1,:PA20,10;:"
        "WX4,:PE0,:PA10,20;:PE1,:PA20,20;:WX8,:PE0,:PA10,30;:PE1,:PA20,30;:"));
}

TEST_F(TestHp1351aAuxColor, reusesTheAuxiliarySettingForAnotherLineOfTheSameColor)
{
    Gpoint first[]{{0.1f, 0.1f}, {0.2f, 0.1f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t before = capture().size();
    Gpoint second[]{{0.1f, 0.2f}, {0.2f, 0.2f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, second));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ("PE0,:PA10,20;:PE1,:PA20,20;:", capture().substr(before));
}

TEST_F(TestHp1351aAuxColor, hidesAnAuxiliaryColoredSegmentWithOneResidentFile)
{
    ASSERT_NO_FATAL_FAILURE(drawPicture());
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gsetvis(100, GINVISIBLE));

    EXPECT_EQ("BF1,:", capture().substr(before));
}

class TestHp135xRouting : public TestHp1350a, public testing::WithParamInterface<Gwstype>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1350a::SetUp());
        ASSERT_NO_FATAL_FAILURE(beginDrawing(GetParam()));
    }

    Gint route(Gint mask, Gint blink = 0)
    {
        const Ghp135xpresentation presentation{mask, blink};
        Gescin input{};
        input.workstation = {wsId, &presentation, sizeof(presentation)};
        return gescape(GESC_HP135X_SET_PRESENTATION, &input, 0, nullptr, nullptr);
    }

    void drawLine(Gfloat y)
    {
        Gpoint line[]{{0.1f, y}, {0.2f, y}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    }

    void placeSegment(Gint id, Gint mask, Gfloat y)
    {
        ASSERT_EQ(GERROR_NONE, route(mask));
        ASSERT_EQ(GERROR_NONE, gcreateseg(id));
        ASSERT_NO_FATAL_FAILURE(drawLine(y));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_P(TestHp135xRouting, stopsAuxiliaryRoutingWhenRestoringAllDisplays)
{
    ASSERT_EQ(GERROR_NONE, route(1));
    ASSERT_NO_FATAL_FAILURE(drawLine(0.1f));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, route(15));

    ASSERT_NO_FATAL_FAILURE(drawLine(0.2f));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, capture().find(
        "WX14,:PE0,:PA10,10;:PE1,:PA20,10;:SX:PE0,:PA10,20;:PE1,:PA20,20;:"));
}

TEST_P(TestHp135xRouting, restoresTheDisplayMaskOfEachResidentSegment)
{
    ASSERT_NO_FATAL_FAILURE(placeSegment(101, 1, 0.1f));
    ASSERT_NO_FATAL_FAILURE(placeSegment(202, 2, 0.2f));
    ASSERT_EQ(GERROR_NONE, route(15));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = capture().substr(before);
    EXPECT_NE(std::string::npos, commands.find("NF1,:WX14,:PE0,:PA10,10;:PE1,:PA20,10;:SN:"));
    EXPECT_NE(std::string::npos, commands.find("NF2,:WX13,:PE0,:PA10,20;:PE1,:PA20,20;:SN:"));
}

TEST_P(TestHp135xRouting, rewritesAResidentFileWithItsOriginalDisplayMask)
{
    ASSERT_NO_FATAL_FAILURE(placeSegment(101, 1, 0.1f));
    ASSERT_NO_FATAL_FAILURE(placeSegment(202, 2, 0.2f));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, route(15));
    const std::size_t before = capture().size();
    const Gfloat move[2][3]{{1, 0, 0.1f}, {0, 1, 0}};

    ASSERT_EQ(GERROR_NONE, gsetsegtran(101, move));

    EXPECT_EQ("FL0,:NF1,:WX14,:PE0,:PA20,10;:PE1,:PA30,10;:SN:FL4,:",
        capture().substr(before));
}

TEST_P(TestHp135xRouting, unblanksAFileWithoutApplyingAnotherOutputsMask)
{
    ASSERT_NO_FATAL_FAILURE(placeSegment(101, 1, 0.1f));
    ASSERT_NO_FATAL_FAILURE(placeSegment(202, 2, 0.2f));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gsetvis(101, GINVISIBLE));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gsetvis(101, GVISIBLE));

    EXPECT_EQ("SX:UF1,:WX13,:", capture().substr(before));
}

TEST_P(TestHp135xRouting, rejectsBitsOutsideTheFourOutputs)
{
    const Gint result = route(16);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, result);
}

INSTANTIATE_TEST_SUITE_P(Hp135x, TestHp135xRouting,
    testing::Values(GWSTYPE_HP1350A, GWSTYPE_HP1351A));

class TestHp135xBlink : public TestHp135xRouting
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1350a::SetUp());
        ASSERT_NO_FATAL_FAILURE(beginDrawing(GetParam(), "blink=1:"));
    }
};

TEST_P(TestHp135xBlink, retainsBlinkAndSteadyOutputAcrossReplay)
{
    ASSERT_EQ(GERROR_NONE, route(1, 1));
    ASSERT_NO_FATAL_FAILURE(drawLine(0.1f));
    ASSERT_EQ(GERROR_NONE, route(15));
    ASSERT_NO_FATAL_FAILURE(drawLine(0.2f));
    const std::size_t before = capture().size();
    Glimit viewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, capture().substr(before).find(
        "WX14,:PE0,:PA20,20;:PE1,:PA40,20;:SX:PE0,:PA20,40;:PE1,:PA40,40;:"));
}

TEST_P(TestHp135xBlink, rejectsBlinkOnDisplayFour)
{
    const Gint status = route(8, 1);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

INSTANTIATE_TEST_SUITE_P(Hp135x, TestHp135xBlink,
    testing::Values(GWSTYPE_HP1350A, GWSTYPE_HP1351A));

TEST_F(TestHp1350a, rejectsAnHp1351aBlinkProfileWithAuxiliaryColor)
{
    const std::string connection = "blink=1:color=1338a-aux:" + path;

    const Gint result = gopenws(wsId, connection.c_str(), GWSTYPE_HP1351A);
    opened = result == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}

TEST_F(TestHp1350a, combinesHp1351aBlinkWithBinaryZIntensity)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A, "blink=1:intensity=binary-z:"));
    Gcobundl gray{0.5f, 0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &gray));
    const Ghp135xpresentation presentation{1, 1};
    Gescin input{};
    input.workstation = {wsId, &presentation, sizeof(presentation)};
    ASSERT_EQ(GERROR_NONE, gescape(GESC_HP135X_SET_PRESENTATION, &input, 0, nullptr, nullptr));
    Gpoint line[]{{0.1f, 0.1f}, {0.2f, 0.1f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, capture().find("WX11,:PE0,:PA10,10;:PE1,:PA20,10;:"));
}

class TestHp135xMarker : public TestHp1350a, public testing::WithParamInterface<Gwstype>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1350a::SetUp());
        ASSERT_NO_FATAL_FAILURE(beginDrawing(GetParam()));
    }

    void mark(Gint type, Gpoint center)
    {
        ASSERT_EQ(GERROR_NONE, gsetmarkertype(type));
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    }

    void prepareTickRotation(const Gfloat matrix[2][3])
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(101));
        ASSERT_NO_FATAL_FAILURE(mark(GMK_HP135X_HORIZONTAL_TICK, {0.5f, 0.5f}));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gsetsegtran(101, matrix));
    }

    bool advertises(Gint type) const
    {
        Gint types[10]{};
        Gmkfac facilities{};
        facilities.types = {0, types};
        Gint total = 0;
        EXPECT_EQ(GERROR_NONE, ginqmarkerfacil(GetParam(), 10, &total, &facilities));
        Gint *end = types + facilities.types.number;
        return std::find(types, end, type) != end;
    }
};

TEST_P(TestHp135xMarker, advertisesBothNativeTicks)
{
    EXPECT_TRUE(advertises(GMK_HP135X_HORIZONTAL_TICK));
    EXPECT_TRUE(advertises(GMK_HP135X_VERTICAL_TICK));
}

TEST_P(TestHp135xMarker, drawsACenteredHorizontalTickWithTheRom)
{
    ASSERT_NO_FATAL_FAILURE(mark(GMK_HP135X_HORIZONTAL_TICK, {0.5f, 0.5f}));

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA50,50;:PE1,:CS0,:TX\x0c\x03:", capture());
}

TEST_P(TestHp135xMarker, drawsTheLargerVerticalTickWithTheRom)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));

    ASSERT_NO_FATAL_FAILURE(mark(GMK_HP135X_VERTICAL_TICK, {0.5f, 0.5f}));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA50,50;:PE1,:CS1,:TX\x0b\x03:", capture());
}

TEST_P(TestHp135xMarker, rotatesATickNativelyByAQuarterTurn)
{
    const Gfloat turn[2][3]{{0, 1, 1}, {-1, 0, 0}};
    ASSERT_NO_FATAL_FAILURE(prepareTickRotation(turn));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = capture().substr(before);
    EXPECT_NE(std::string::npos, commands.find("PE0,:PA50,50;:PE1,:CS4,:TX\x0c\x03:")) << commands;
}

TEST_P(TestHp135xMarker, rotatesATickWhenNativeOrientationCannotMatch)
{
    constexpr Gfloat cosine = 0.70710678f;
    const Gfloat turn[2][3]{{cosine, cosine, 0.5f}, {-cosine, cosine, 0.5f - cosine}};
    ASSERT_NO_FATAL_FAILURE(prepareTickRotation(turn));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = capture().substr(before);
    EXPECT_NE(std::string::npos, commands.find("PE0,:PA48,48;:PE1,:PA52,52;:")) << commands;
}

TEST_P(TestHp135xMarker, advertisesTheRectangleAndDiamond)
{
    EXPECT_TRUE(advertises(GMK_HP135X_RECTANGLE));
    EXPECT_TRUE(advertises(GMK_HP135X_DIAMOND));
}

TEST_P(TestHp135xMarker, drawsTheCenteredRomRectangle)
{
    ASSERT_NO_FATAL_FAILURE(mark(GMK_HP135X_RECTANGLE, {0.5f, 0.5f}));

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA50,50;:PE1,:CS0,:TX\x0f\x03:", capture());
}

TEST_P(TestHp135xMarker, drawsTheCenteredRomDiamond)
{
    ASSERT_NO_FATAL_FAILURE(mark(GMK_HP135X_DIAMOND, {0.5f, 0.5f}));

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA50,50;:PE1,:CS0,:TX\x1e\x03:", capture());
}

TEST_P(TestHp135xMarker, clipsTheRectangleWithSharedGeometry)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));

    ASSERT_NO_FATAL_FAILURE(mark(GMK_HP135X_RECTANGLE, {1, 0.5f}));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA94,47;:PE1,:PA100,47;:"
        "PE0,:PA100,53;:PE1,:PA94,53;94,47;:", capture());
}

TEST_P(TestHp135xMarker, offersThePointerOnlyOnThe1351a)
{
    const bool expected = GetParam() == GWSTYPE_HP1351A;

    EXPECT_EQ(expected, advertises(GMK_HP135X_LEFT_POINTER));
}

TEST_F(TestHp1350a, drawsTheHp1351aLeftPointerAtItsCenter)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_HP135X_LEFT_POINTER));
    Gpoint center{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA50,50;:PE1,:CS0,:TX\x13\x03:", capture());
}

TEST_F(TestHp1350a, clipsTheHp1351aPointerWithSharedGeometry)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_HP135X_LEFT_POINTER));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));
    Gpoint center{1, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_NE(std::string::npos, capture().find("PA94,50;:PE1,:PA100,50;:"));
}

TEST_F(TestHp1350a, reflectsTheHp1351aPointerThroughSharedGeometry)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A));
    ASSERT_EQ(GERROR_NONE, gcreateseg(101));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_HP135X_LEFT_POINTER));
    Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Gfloat reflection[2][3]{{-1, 0, 1}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(101, reflection));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_NE(std::string::npos, capture().substr(before).find("PA53,50;:PE1,:PA47,50;:"));
}

INSTANTIATE_TEST_SUITE_P(Hp135x, TestHp135xMarker,
    testing::Values(GWSTYPE_HP1350A, GWSTYPE_HP1351A));

class TestHp1351a : public TestHp1350a {};

TEST_F(TestHp1351a, blanksAResidentFileWithoutReplayingTheDisplay)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1000000));
    Gpoint line[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = capture().size();

    ASSERT_EQ(GERROR_NONE, gsetvis(1000000, GINVISIBLE));

    EXPECT_EQ("BF1,:", capture().substr(before));
}

TEST_F(TestHp1351a, isOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_HP1351A, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestHp1351a, isVector)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_HP1351A, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestHp1351a, hasNoInputDevices)
{
    Gnumdev input{};

    const Gint status = ginqnumavailinput(GWSTYPE_HP1351A, &input);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

TEST_F(TestHp1351a, hasNoPixelReadback)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay(GWSTYPE_HP1351A));
    const Gpoint point{0.5f, 0.5f};
    Gint color = 0;

    const Gint status = ginqpixel(wsId, &point, &color);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, status);
}

TEST_F(TestHp1351a, usesTheProgrammingManualDrawingArea)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay(GWSTYPE_HP1351A));
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_EQ(0, transform.current.v.xmin);
    EXPECT_EQ(1020, transform.current.v.xmax);
    EXPECT_EQ(0, transform.current.v.ymin);
    EXPECT_EQ(1020, transform.current.v.ymax);
}

TEST_F(TestHp1351a, opensAndClosesABinaryCapture)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay(GWSTYPE_HP1351A));

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_TRUE(std::ifstream(path, std::ios::binary).is_open());
}
TEST_F(TestHp1351a, writesTheDocumentedStartup)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay(GWSTYPE_HP1351A));

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(startup, capture());
}

TEST(TestHp1351aStream, rejectsFailedStartup)
{
    std::string bytes;
    std::unique_ptr<Hp1350aSink> sink = std::make_unique<Hp1350aSink>(bytes);
    sink->fail = true;
    sink->limit = 2;

    const std::unique_ptr<gks::Workstation> display = gks::openHp1351aWithSink(std::move(sink));

    EXPECT_FALSE(display);
}

class TestHp1351aVectors : public testing::Test
{
protected:
    void SetUp() override { open(); }

    void open(gks::Hp1351aOptions options = {})
    {
        std::unique_ptr<Hp1350aSink> transport = std::make_unique<Hp1350aSink>(bytes);
        sink = transport.get();
        display = gks::openHp1351aWithSink(std::move(transport), options);
        ASSERT_TRUE(display);
        bytes.clear();
    }

    void path(const std::vector<Gpoint> &points, const Glimit *clip = nullptr)
    {
        display->polyline(points, coordinates, GLN_SOLID, 1, 1, clip);
    }

    const Gtran coordinates{{0, 1023, 0, 1023}, {0, 1023, 0, 1023}};
    std::string bytes;
    Hp1350aSink *sink = nullptr;
    std::unique_ptr<gks::Workstation> display;
};

class TestHp1351aRefreshBudget : public TestHp1351aVectors
{
protected:
    void SetUp() override
    {
        gks::Hp1351aOptions options;
        options.refreshLimitUs = 3850;
        ASSERT_NO_FATAL_FAILURE(open(options));
    }
};

TEST_F(TestHp1351aRefreshBudget, keepsShortPathsWithinTheRefreshBudget)
{
    path({{1, 1}, {2, 2}});

    EXPECT_TRUE(display->update());
}

TEST_F(TestHp1351aRefreshBudget, rejectsALongVectorBeforeWritingAnyWords)
{
    path({{1, 1}, {800, 1}});

    EXPECT_FALSE(display->update());
    EXPECT_TRUE(bytes.empty());
}

TEST_F(TestHp1351aRefreshBudget, doesNotOpenAnExtraPageForARejectedFrame)
{
    const std::vector<Gpoint> shortLine{{1, 1}, {2, 2}};
    for (std::size_t i = 0; i < 1280; ++i)
    {
        path(shortLine);
    }
    ASSERT_TRUE(display->update());
    bytes.clear();
    path(shortLine);

    EXPECT_FALSE(display->update());
    EXPECT_TRUE(bytes.empty());
}

TEST(TestHp1350aLineSync, leavesTheLastWordAvailableForLineSync)
{
    std::string bytes;
    gks::Hp1351aOptions options;
    options.lineSync = true;
    const std::unique_ptr<gks::Workstation> display =
        gks::openHp1350aWithSink(std::make_unique<Hp1350aSink>(bytes), options);
    ASSERT_TRUE(display);
    bytes.clear();
    const Gtran transform{{0, 100, 0, 100}, {0, 100, 0, 100}};
    for (std::size_t i = 0; i < 1024; ++i)
    {
        display->polyline({{1, 1}, {2, 2}}, transform, GLN_SOLID, 1, 1, nullptr);
    }

    EXPECT_FALSE(display->update());
    EXPECT_TRUE(bytes.empty());
}

TEST_F(TestHp1351aVectors, terminatesTextAfterTheEtxByte)
{
    const gks::Text label{{10, 10}, {12, 0}, {0, 12}, "A:B", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    display->drawText(label, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA10,10;:PE1,:CS0,:TXA:B\x03:", bytes);
}
TEST_F(TestHp1351aVectors, clipsVectorsAtThe1351aHardwareLimits)
{
    path({{1000, 1000}, {1030, 1030}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA1000,1000;:PE1,:PA1020,1020;:", bytes);
}

TEST_F(TestHp1351aVectors, clipsConnectedEndpointsToThePrimitiveRectangle)
{
    const Glimit clip{10, 20, 10, 20};

    path({{0, 15}, {15, 15}, {25, 15}}, &clip);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA10,15;:PE1,:PA15,15;20,15;:", bytes);
}

TEST_F(TestHp1351aVectors, retainsTheBeamSettingAtAConnectedEndpoint)
{
    path({{1, 2}, {3, 4}});
    path({{3, 4}, {5, 6}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA1,2;:PE1,:PA3,4;:PA5,6;:", bytes);
}

TEST_F(TestHp1351aVectors, clipsTheWideStrokeToThe1351aRaster)
{
    display->polyline({{1018, 1019}, {1023, 1019}}, coordinates, GLN_SOLID, 1, 4, nullptr);

    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("1020,1020"));
    EXPECT_EQ(std::string::npos, bytes.find("1021"));
    EXPECT_EQ(std::string::npos, bytes.find("1022"));
    EXPECT_EQ(std::string::npos, bytes.find("1023"));
}
std::vector<Gpoint> frameEndpoints(std::size_t count)
{
    std::vector<Gpoint> points;
    for (std::size_t index = 0; index < count; ++index)
    {
        points.push_back({static_cast<Gfloat>(index % 1000), static_cast<Gfloat>(index / 1000)});
    }
    return points;
}

class TestHp1351aResidentFile : public TestHp1351aVectors,
    public testing::WithParamInterface<std::size_t>
{
protected:
    void openFile(Gint id)
    {
        Gsegattr attributes{};
        attributes.seg = id;
        attributes.vis = GVISIBLE;
        ASSERT_TRUE(display->beginResidentSegment(attributes));
    }

};

TEST_P(TestHp1351aResidentFile, respectsAutomaticRefreshPagesAndTheMemoryLimit)
{
    ASSERT_NO_FATAL_FAILURE(openFile(63));
    path(frameEndpoints(GetParam()));

    const bool closed = display->endResidentSegment();

    ASSERT_EQ(GetParam() <= 8192, closed);
    if (!closed)
    {
        EXPECT_TRUE(bytes.empty());
        return;
    }
    ASSERT_TRUE(display->update());

    EXPECT_EQ(0u, bytes.find("NF63,:PE0,:"));
    EXPECT_EQ(std::string::npos, bytes.find("FL"));
    ASSERT_GE(bytes.size(), 3u);
    EXPECT_EQ("SN:", bytes.substr(bytes.size() - 3));
}

INSTANTIATE_TEST_SUITE_P(RefreshPages, TestHp1351aResidentFile,
    testing::Values(2560u, 2561u, 3073u, 8192u, 8193u));

class TestHp1351aMemory : public TestHp1351aVectors,
    public testing::WithParamInterface<std::size_t>
{};

TEST_P(TestHp1351aMemory, acceptsOnlyAFrameThatFits)
{
    const std::size_t count = GetParam();

    path(frameEndpoints(count));
    const bool updated = display->update();

    EXPECT_EQ(count <= 8192, updated);
    EXPECT_EQ(count <= 8192 ? count : 0, std::count(bytes.begin(), bytes.end(), ';'));
}

INSTANTIATE_TEST_SUITE_P(DisplayWords, TestHp1351aMemory,
    testing::Values(8191u, 8192u, 8193u));

TEST_F(TestHp1351aVectors, retainsTheLastWordWhenAnAppendWouldOverflow)
{
    const std::vector<Gpoint> points = frameEndpoints(8191);
    path(points);
    ASSERT_TRUE(display->update());
    bytes.clear();
    path({points.back(), {200, 20}, {201, 20}});
    ASSERT_FALSE(display->update());

    path({points.back(), {200, 20}});
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PA200,20;:", bytes);
}
class TestHp1351aLabel : public TestHp1351aVectors,
    public testing::WithParamInterface<Gint>
{};

TEST_P(TestHp1351aLabel, selectsTheDocumentedSizeAndRotation)
{
    const Gint size = GetParam();
    const Gfloat height = 12.0f * (1 << (size % 4));
    const Gpoint base = size < 4 ? Gpoint{height, 0} : Gpoint{0, height};
    const Gpoint up = size < 4 ? Gpoint{0, height} : Gpoint{-height, 0};
    const gks::Text label{{390, 175}, base, up, "1351A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    display->drawText(label, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA390,175;:PE1,:CS" + std::to_string(size) + ",:TX1351A\x03:", bytes);
}

INSTANTIATE_TEST_SUITE_P(StandardSizes, TestHp1351aLabel, testing::Range(0, 8));

TEST_F(TestHp1351aVectors, usesStrokeTextWhenTheNativeAdvanceExceedsTheDrawingArea)
{
    const gks::Text label{{1010, 30}, {12, 0}, {0, 12}, "A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    display->drawText(label, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("PA"));
    EXPECT_EQ(std::string::npos, bytes.find("TX"));
}

TEST_F(TestHp1351aVectors, reportsTheExtentOfTheSelectedNativeLabel)
{
    const gks::Text label{{390, 175}, {48, 0}, {0, 48}, "1351A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(display->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(630, extent.concat.x);
    EXPECT_FLOAT_EQ(175, extent.concat.y);
}
TEST_P(TestHp1351aLabel, selectsTheConfiguredAlternateRom)
{
    ASSERT_NO_FATAL_FAILURE(open({gks::Hp1351aRom::AlternateAscii}));
    const Gint size = GetParam();
    const Gfloat height = 12.0f * (1 << (size % 4));
    const Gpoint base = size < 4 ? Gpoint{height, 0} : Gpoint{0, height};
    const Gpoint up = size < 4 ? Gpoint{0, height} : Gpoint{-height, 0};
    const gks::Text label{{390, 175}, base, up, "HP", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    display->drawText(label, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA390,175;:PE1,:CS" + std::to_string(size + 8) + ",:TXHP\x03:", bytes);
}

class TestHp1351aModifiedAscii : public TestHp1351aVectors
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(open({gks::Hp1351aRom::AlternateAscii}));
    }

    const gks::Text label{{20, 30}, {12, 0}, {0, 12}, "\\{~", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {GTX_HP1351A_MODIFIED_ASCII, GP_STRING}, 1, 1, 0};
};

TEST_F(TestHp1351aModifiedAscii, sendsTheSquareRootPiAndSigmaRomIndices)
{
    display->drawText(label, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA20,30;:PE1,:CS8,:TX\\{~\x03:", bytes);
}

TEST_F(TestHp1351aModifiedAscii, advancesByThreeNativeCells)
{
    Gextent extent{};

    ASSERT_TRUE(display->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(56, extent.concat.x);
}

TEST_F(TestHp1351aVectors, fallsBackToStrokesForAnUnknownRom)
{
    ASSERT_NO_FATAL_FAILURE(open({gks::Hp1351aRom::Unknown}));
    const gks::Text label{{20, 30}, {12, 0}, {0, 12}, "HP", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    display->drawText(label, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("PA"));
    EXPECT_EQ(std::string::npos, bytes.find("TX"));
}

TEST_F(TestHp1351aVectors, cachesTheAlternateCharacterSize)
{
    ASSERT_NO_FATAL_FAILURE(open({gks::Hp1351aRom::AlternateAscii}));
    gks::Text label{{20, 30}, {12, 0}, {0, 12}, "HP", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    display->drawText(label, coordinates);
    label.anchor.x = 80;
    display->drawText(label, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA20,30;:PE1,:CS8,:TXHP\x03:PE0,:PA80,30;:PE1,:TXHP\x03:", bytes);
}
TEST_F(TestHp1351aVectors, declinesAnUnclippableSymbolAtItsDrawingBoundary)
{
    const Gpoint center{1014, 50};

    const bool native = display->drawOrientedMarker(center, coordinates, nullptr,
        GMK_PLUS, 1, 1, 3, {0, 1});

    EXPECT_FALSE(native);
}

TEST_F(TestHp1351aVectors, combinesTickCodesForTheNativePlusSymbol)
{
    const Gpoint center{100, 50};

    ASSERT_TRUE(display->drawOrientedMarker(center, coordinates, nullptr,
        GMK_PLUS, 1, 1, 3, {0, 1}));
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA100,50;:PE1,:CS0,:TX\x0b\x0c\x03:", bytes);
}

TEST_F(TestHp1351aVectors, cachesNativeMarkerSizeAfterBeamTravel)
{
    ASSERT_TRUE(display->drawOrientedMarker({100, 50}, coordinates, nullptr,
        GMK_DIAGONAL_CROSS, 1, 1, 3, {0, 1}));

    ASSERT_TRUE(display->drawOrientedMarker({120, 50}, coordinates, nullptr,
        GMK_DIAGONAL_CROSS, 1, 1, 3, {0, 1}));
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA100,50;:PE1,:CS0,:TX\x0e\x03:PE0,:PA120,50;:PE1,:TX\x0e\x03:", bytes);
}
TEST_F(TestHp1351aVectors, clipsSolidFillSpansToThe1351aDrawingArea)
{
    const gks::FillArea area{{{1017, 1017}, {1023, 1017}, {1023, 1023}, {1017, 1023}},
        {}, GSOLID, 1, 1, {}, {}, {}, {}};

    display->fillArea(area, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("1020,1020;"));
    EXPECT_EQ(std::string::npos, bytes.find("1021"));
    EXPECT_EQ(std::string::npos, bytes.find("1022"));
    EXPECT_EQ(std::string::npos, bytes.find("1023"));
}

TEST_F(TestHp1351aVectors, clipsCellRunsToItsOwnRaster)
{
    const gks::CellArray array{{{1017, 1023}, {1023, 1019}}, {1, 1}, 1, {1}, {}};

    display->cellArray(array, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("1020,1020;"));
    EXPECT_EQ(std::string::npos, bytes.find("1021"));
    EXPECT_EQ(std::string::npos, bytes.find("1022"));
    EXPECT_EQ(std::string::npos, bytes.find("1023"));
}

TEST_F(TestHp1351aVectors, clipsIndexedPatternRunsToItsOwnRaster)
{
    const std::shared_ptr<gks::IndexedPattern> pattern =
        std::make_shared<gks::IndexedPattern>(gks::IndexedPattern{{1, 1}, {1}});
    const gks::FillArea area{{{1017, 1017}, {1023, 1017}, {1023, 1023}, {1017, 1023}},
        {}, GPATTERN, 1, 1, {4, 0}, {0, 1}, {1017, 1017}, pattern};

    display->fillArea(area, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_NE(std::string::npos, bytes.find("1020,1020;"));
    EXPECT_EQ(std::string::npos, bytes.find("1021"));
    EXPECT_EQ(std::string::npos, bytes.find("1022"));
    EXPECT_EQ(std::string::npos, bytes.find("1023"));
}

TEST_F(TestHp1351aVectors, rejectsAFrameWhoseFillSpansExceedMemory)
{
    path(frameEndpoints(8191));
    const gks::FillArea area{{{10, 10}, {14, 10}, {14, 12}, {10, 12}},
        {}, GHOLLOW, 1, 1, {}, {}, {}, {}};
    display->fillArea(area, coordinates);

    EXPECT_FALSE(display->update());

    EXPECT_TRUE(bytes.empty());
}
TEST_F(TestHp1351aVectors, keepsRecoveryBlankUntilTheDisplayIsReplaced)
{
    path({{1, 2}, {3, 4}});
    ASSERT_TRUE(display->update());
    path({{5, 6}, {7, 8}});
    sink->limit = 8;
    sink->fail = true;
    ASSERT_FALSE(display->update());
    sink->limit = std::string_view::npos;
    sink->fail = false;
    bytes.clear();

    ASSERT_TRUE(display->update());

    EXPECT_EQ("\x03\x14:BM:EM:EN:EX:SN:SX:PE0,:PA1,2;:PE1,:PA3,4;:"
        "PE0,:PA5,6;:PE1,:PA7,8;:UM:", bytes);
}

TEST_F(TestHp1351aVectors, discardsAnOversizeRegenerationBeforeBlanking)
{
    path({{1, 2}, {3, 4}});
    ASSERT_TRUE(display->update());
    bytes.clear();
    ASSERT_TRUE(display->clearForRegeneration());
    path(frameEndpoints(8193));

    EXPECT_FALSE(display->update());

    EXPECT_TRUE(bytes.empty());
}

TEST_F(TestHp1351aVectors, reclaimsFullMemoryForAReplacementFrame)
{
    path(frameEndpoints(8192));
    ASSERT_TRUE(display->update());
    bytes.clear();

    ASSERT_TRUE(display->clearForRegeneration());
    path({{10, 12}, {13, 14}});
    ASSERT_TRUE(display->update());

    EXPECT_EQ("BM:EM:PE0,:PA10,12;:PE1,:PA13,14;:UM:", bytes);
}
class TestHp1351aBinaryZ : public TestHp1351aVectors
{
protected:
    void SetUp() override
    {
        gks::Hp1351aOptions options;
        options.intensity = gks::Hp1351aIntensity::BinaryZ;
        open(options);
    }
};

TEST_F(TestHp1351aBinaryZ, reportsTheQuantizedBrightness)
{
    const Gcobundl requested{0.5f, 0.5f, 0.5f};
    Gcobundl realized{};

    display->setColor(2, requested);
    ASSERT_EQ(gks::ColorRead::Complete, display->readColors(2, 1, &realized));

    EXPECT_FLOAT_EQ(4.0f / 7.0f, realized.red);
    EXPECT_FLOAT_EQ(4.0f / 7.0f, realized.green);
    EXPECT_FLOAT_EQ(4.0f / 7.0f, realized.blue);
}

TEST_F(TestHp1351aBinaryZ, cachesTheAuxiliaryCodeAcrossEquivalentColors)
{
    display->setColor(1, {0.5f, 0.5f, 0.5f});
    display->setColor(2, {0.55f, 0.55f, 0.55f});

    path({{1, 2}, {3, 4}});
    display->polyline({{3, 4}, {5, 6}}, coordinates, GLN_SOLID, 2, 1, nullptr);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("WX3,:PE0,:PA1,2;:PE1,:PA3,4;:PA5,6;:", bytes);
}

TEST_F(TestHp1351aBinaryZ, changesAuxiliaryIntensityForNativeText)
{
    display->setColor(2, {0.5f, 0.5f, 0.5f});
    const gks::Text label{{20, 30}, {12, 0}, {0, 12}, "A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 2, 1, 0};
    path({{1, 2}, {3, 4}});

    display->drawText(label, coordinates);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("WX0,:PE0,:PA1,2;:PE1,:PA3,4;:WX3,:PE0,:PA20,30;:PE1,:CS0,:TXA\x03:", bytes);
}

TEST_F(TestHp1351aBinaryZ, leavesBlankedGeometryOutOfTheDisplayMemory)
{
    display->setColor(1, {0, 0, 0});

    path({{1, 2}, {3, 4}});
    ASSERT_TRUE(display->update());

    EXPECT_TRUE(bytes.empty());
}

TEST_F(TestHp1351aBinaryZ, restoresAuxiliaryIntensityOnReplacement)
{
    display->setColor(1, {0.5f, 0.5f, 0.5f});
    path({{1, 2}, {3, 4}});
    ASSERT_TRUE(display->update());
    bytes.clear();

    ASSERT_TRUE(display->clearForRegeneration());
    path({{5, 6}, {7, 8}});
    ASSERT_TRUE(display->update());

    EXPECT_EQ("BM:EM:EX:SX:WX3,:PE0,:PA5,6;:PE1,:PA7,8;:UM:", bytes);
}
class TestHp1351aAuxiliarySpeed : public TestHp1351aVectors
{
protected:
    void SetUp() override
    {
        gks::Hp1351aOptions options;
        options.intensity = gks::Hp1351aIntensity::AuxiliarySpeed;
        open(options);
    }
};

TEST_F(TestHp1351aAuxiliarySpeed, assignsTheThreeDocumentedWxGroups)
{
    display->setColor(1, {0.34f, 0.34f, 0.34f});
    display->setColor(2, {0.67f, 0.67f, 0.67f});
    display->setColor(3, {1, 1, 1});

    path({{1, 2}, {3, 4}});
    display->polyline({{3, 4}, {5, 6}}, coordinates, GLN_SOLID, 2, 1, nullptr);
    display->polyline({{5, 6}, {7, 8}}, coordinates, GLN_SOLID, 3, 1, nullptr);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("WX0,:PE0,:PA1,2;:PE1,:PA3,4;:WX4,:PA5,6;:WX8,:PA7,8;:", bytes);
}

TEST_F(TestHp1351aAuxiliarySpeed, cachesTheSelectedSpeedAcrossPrimitives)
{
    display->setColor(1, {0.63f, 0.63f, 0.63f});
    display->setColor(2, {0.67f, 0.67f, 0.67f});

    path({{1, 2}, {3, 4}});
    display->polyline({{3, 4}, {5, 6}}, coordinates, GLN_SOLID, 2, 1, nullptr);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("WX4,:PE0,:PA1,2;:PE1,:PA3,4;:PA5,6;:", bytes);
}

TEST_F(TestHp1351aAuxiliarySpeed, reportsTheMiddleSteadyLevel)
{
    Gcobundl color{};

    display->setColor(2, {0.67f, 0.67f, 0.67f});
    ASSERT_EQ(gks::ColorRead::Complete, display->readColors(2, 1, &color));

    EXPECT_FLOAT_EQ(2.0f / 3.0f, color.red);
}
class TestHp1351aFileSpeed : public TestHp1351aVectors
{
protected:
    void SetUp() override
    {
        gks::Hp1351aOptions options;
        options.intensity = gks::Hp1351aIntensity::FileSpeed;
        open(options);
        display->setColor(1, {0.34f, 0.34f, 0.34f});
        display->setColor(2, {0.67f, 0.67f, 0.67f});
        display->setColor(3, {1, 1, 1});
    }
};

TEST_F(TestHp1351aFileSpeed, reservesStandaloneNamesWhenAllocatingResidentFiles)
{
    const gks::ResidentSegmentIdRange range = display->residentSegmentIdRange();

    EXPECT_EQ(1, range.first);
    EXPECT_EQ(15, range.last);
}

class TestHp1351aResidentSpeed : public TestHp1351aFileSpeed
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp1351aFileSpeed::SetUp());
        Gsegattr attributes{};
        attributes.seg = 2;
        attributes.vis = GVISIBLE;
        ASSERT_TRUE(display->beginResidentSegment(attributes));
        path({{1, 2}, {3, 4}});
        display->polyline({{3, 4}, {5, 6}}, coordinates, GLN_SOLID, 2, 1, nullptr);
        display->polyline({{5, 6}, {7, 8}}, coordinates, GLN_SOLID, 3, 1, nullptr);
        ASSERT_TRUE(display->endResidentSegment());
        ASSERT_TRUE(display->update());
    }
};

TEST_F(TestHp1351aResidentSpeed, assignsEachRunToACompatibleSpeedGroup)
{
    EXPECT_NE(std::string::npos, bytes.find("NF2,:PE0,:PA1,2;:PE1,:PA3,4;:"));
    EXPECT_NE(std::string::npos, bytes.find("SN:NF18,:PE0,:PA3,4;:PE1,:PA5,6;:"));
    EXPECT_NE(std::string::npos, bytes.find("SN:NF34,:PE0,:PA5,6;:PE1,:PA7,8;:SN:"));
}

TEST_F(TestHp1351aResidentSpeed, blanksAllRunsOfTheResidentSegmentTogether)
{
    bytes.clear();

    ASSERT_TRUE(display->editResidentSegment(
        {gks::ResidentSegmentEditKind::Visibility, 2, GINVISIBLE, GUNDETECTABLE, {}}));
    ASSERT_TRUE(display->update());

    EXPECT_EQ("BF2,:BF18,:BF34,:", bytes);
}

TEST_F(TestHp1351aResidentSpeed, erasesAllRunsAndReclaimsTheTrailingAllocation)
{
    bytes.clear();

    ASSERT_TRUE(display->editResidentSegment(
        {gks::ResidentSegmentEditKind::Delete, 2, GVISIBLE, GUNDETECTABLE, {}}));
    ASSERT_TRUE(display->update());

    EXPECT_EQ("EF2,:EF18,:EF34,:FL0,:", bytes);
}

TEST_F(TestHp1351aFileSpeed, assignsTheDocumentedFileSpeedGroups)
{
    path({{1, 2}, {3, 4}});
    display->polyline({{3, 4}, {5, 6}}, coordinates, GLN_SOLID, 2, 1, nullptr);
    display->polyline({{5, 6}, {7, 8}}, coordinates, GLN_SOLID, 3, 1, nullptr);

    ASSERT_TRUE(display->close());

    EXPECT_EQ("NF0,:PE0,:PA1,2;:PE1,:PA3,4;:SN:NF63,:PA5,6;:SN:NF32,:PA7,8;:SN:", bytes);
}

TEST_F(TestHp1351aFileSpeed, retainsActiveNamingAcrossSuccessfulUpdates)
{
    path({{1, 2}, {3, 4}});
    ASSERT_TRUE(display->update());
    bytes.clear();

    path({{3, 4}, {5, 6}});
    ASSERT_TRUE(display->update());

    EXPECT_EQ("PA5,6;:", bytes);
}

TEST_F(TestHp1351aFileSpeed, clearsFileTagsBeforeReplacingTheDisplay)
{
    path({{1, 2}, {3, 4}});
    ASSERT_TRUE(display->update());
    bytes.clear();

    ASSERT_TRUE(display->clearForRegeneration());
    display->polyline({{5, 6}, {7, 8}}, coordinates, GLN_SOLID, 2, 1, nullptr);
    ASSERT_TRUE(display->update());

    EXPECT_EQ("BM:EM:EN:SN:NF63,:PE0,:PA5,6;:PE1,:PA7,8;:UM:", bytes);
}
class Hp1351aSerialCapture : public gks::Hp1351aSerialSink
{
public:
    bool resetInterface() override
    {
        events.emplace_back("reset");
        return true;
    }

    bool waitForCts() override
    {
        events.emplace_back("CTS");
        return writes != stopAfter;
    }

    bool waitForMemoryCommand() override
    {
        events.emplace_back("drain");
        return true;
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        ++writes;
        const std::size_t count = std::min(bytes.size(), limit);
        events.emplace_back(bytes.substr(0, count));
        output.append(bytes.substr(0, count));
        return {count, false};
    }

    std::vector<std::string> events;
    std::string output;
    std::size_t writes = 0;
    std::size_t limit = std::string_view::npos;
    std::size_t stopAfter = std::string_view::npos;
};

TEST(TestHp1351aSerial, resetsBeforeSendingTheNativeStartup)
{
    std::unique_ptr<Hp1351aSerialCapture> owner = std::make_unique<Hp1351aSerialCapture>();
    Hp1351aSerialCapture &sink = *owner;

    const std::unique_ptr<gks::Workstation> display = gks::openHp1351aWithSink(std::move(owner));

    ASSERT_TRUE(display);
    EXPECT_EQ((std::vector<std::string>{"reset", "CTS", "\x03\x14:EM:", "drain",
        "CTS", "EN:", "drain", "CTS", "EX:", "drain", "CTS", "SN:SX:UM:", "drain"}),
        sink.events);
}

TEST(TestHp1351aSerial, checksCtsAgainAfterAShortWrite)
{
    Hp1351aSerialCapture sink;
    sink.limit = 3;
    sink.stopAfter = 1;

    EXPECT_FALSE(gks::writeHp1351aSerialCommands(sink, "PA1,2;:"));

    EXPECT_EQ((std::vector<std::string>{"CTS", "PA1", "CTS"}), sink.events);
}

TEST(TestHp1351aSerial, resetsBeforeReplayingAfterACtsTimeout)
{
    std::unique_ptr<Hp1351aSerialCapture> owner = std::make_unique<Hp1351aSerialCapture>();
    Hp1351aSerialCapture &sink = *owner;
    const std::unique_ptr<gks::Workstation> display = gks::openHp1351aWithSink(std::move(owner));
    ASSERT_TRUE(display);
    const Gtran coordinates{{0, 1023, 0, 1023}, {0, 1023, 0, 1023}};
    display->polyline({{1, 2}, {3, 4}}, coordinates, GLN_SOLID, 1, 1, nullptr);
    sink.stopAfter = sink.writes;
    ASSERT_FALSE(display->update());
    sink.stopAfter = std::string_view::npos;
    sink.events.clear();

    ASSERT_TRUE(display->update());

    ASSERT_FALSE(sink.events.empty());
    EXPECT_EQ("reset", sink.events.front());
}

TEST(TestHp1351aSerial, preservesEmbeddedTextDelimitersAndEtx)
{
    Hp1351aSerialCapture sink;
    sink.limit = 4;

    ASSERT_TRUE(gks::writeHp1351aSerialCommands(sink, "TXA:BM:Z\x03:UM:"));

    EXPECT_EQ("TXA:BM:Z\x03:UM:", sink.output);
    EXPECT_EQ(1, std::count(sink.events.begin(), sink.events.end(), "drain"));
}
TEST_F(TestHp1351a, drawsTheServiceExampleWithTheExplicitStandardRom)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A, "rom=standard:"));
    Glimit viewport{0, 1000, 0, 1000};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.048f));
    Gpoint points[]{{0.3f, 0.3f}, {0.5f, 0.7f}, {0.7f, 0.3f}, {0.3f, 0.3f}};
    Gpoint origin{0.390f, 0.175f};

    ASSERT_EQ(GERROR_NONE, gpolyline(4, points));
    ASSERT_EQ(GERROR_NONE, gtext(&origin, "1351A"));
    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_EQ(std::string(startup) + "PE0,:PA300,300;:PE1,:PA500,700;700,300;300,300;:"
        "PE0,:PA390,175;:PE1,:CS2,:TX1351A\x03:", capture());
}

TEST_F(TestHp1351a, deliversDeferredVectorsOnExplicitUpdate)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Gpoint line[]{{0.1f, 0.2f}, {0.3f, 0.4f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(startup, capture());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ(std::string(startup) + "PE0,:PA10,20;:PE1,:PA30,40;:", capture());
}

TEST_F(TestHp1351a, regeneratesWhenTheRealizedGrayLevelChanges)
{
    ASSERT_NO_FATAL_FAILURE(beginDrawing(GWSTYPE_HP1351A, "intensity=binary-z:"));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    Gpoint line[]{{0.1f, 0.2f}, {0.3f, 0.4f}};
    Gcobundl initial{0.55f, 0.55f, 0.55f};
    Gcobundl brighter{0.80f, 0.80f, 0.80f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &initial));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &brighter));

    EXPECT_EQ(std::string(startup) + "WX3,:PE0,:PA10,20;:PE1,:PA30,40;:"
        "BM:EM:EX:SX:WX1,:PE0,:PA10,20;:PE1,:PA30,40;:UM:", capture());
}

TEST_F(TestHp1351a, keepsOpenedHpModelsOnIndependentColorScales)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay(GWSTYPE_HP1351A, "intensity=binary-z:"));
    struct OtherDisplay
    {
        Gint id;
        std::string path;
        bool opened = false;
        ~OtherDisplay()
        {
            if (opened)
            {
                gclosews(id);
            }
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } other{43, path + ".other"};
    ASSERT_EQ(GERROR_NONE, gopenws(other.id, other.path.c_str(), GWSTYPE_HP1350A));
    other.opened = true;
    Gcobundl gray{0.6f, 0.6f, 0.6f};
    Gcobundl realized1351{};
    Gcobundl realized1350{};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &gray));
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(other.id, 1, &gray));
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 1, GREALIZED, &realized1351));
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(other.id, 1, GREALIZED, &realized1350));

    EXPECT_FLOAT_EQ(4.0f / 7.0f, realized1351.red);
    EXPECT_FLOAT_EQ(1, realized1350.red);
}
} // namespace

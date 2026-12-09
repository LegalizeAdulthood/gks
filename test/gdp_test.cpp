#include <TestGKSOpen.h>

#include <gks/gdp.h>
#include <gks/gdp_extensions.h>
#include <gks/request_input.h>
#include <gks/metafile.h>
#include <gks/workstation.h>
#include <error.h>
#include <terminal_capture.h>

#include <algorithm>
#include <cmath>

namespace
{
class CurveRecorder : public gks::Workstation
{
public:
    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        paths.push_back(points);
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        regions.push_back(area);
    }

    bool drawGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip) override
    {
        if (!acceptCurves)
        {
            return false;
        }
        curves.push_back(curve);
        return true;
    }

    bool writeMetafileItem(Gint type, std::string_view payload) override
    {
        items.push_back({static_cast<gks::MetafileItem>(type), std::string(payload)});
        return true;
    }

    std::vector<gks::MetafileItemData> items;
    bool acceptCurves = false;
    std::vector<gks::GdpPath> curves;
    std::vector<std::vector<Gpoint>> paths;
    std::vector<gks::FillArea> regions;
};

class TestCurveGdp : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this](const Gconn *connection)
        {
            std::unique_ptr<CurveRecorder> recorder = std::make_unique<CurveRecorder>();
            output = recorder.get();
            return recorder;
        });
        const Gint status = gopenws(ws, "recording", GWSTYPE_TEK4205);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        ASSERT_EQ(GERROR_NONE, gactivatews(ws));
    }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(ws));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(ws));
        }
        TestGKSOpen::TearDown();
    }

    static constexpr Gint ws = 17;
    CurveRecorder *output = nullptr;
    Gpoint start{0.75f, 0.5f};
    Gpoint top{0.5f, 0.75f};
    Gpoint left{0.25f, 0.5f};
    Gpoint bottom{0.5f, 0.25f};
};

TEST_F(TestCurveGdp, submitsTheArcAsAChordBoundary)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));

    ASSERT_EQ(GERROR_NONE, gchord(&start, &top, &left));

    ASSERT_EQ(1u, output->regions.size());
    const gks::FillArea &region = output->regions[0];
    ASSERT_GT(region.points.size(), 3u);
    EXPECT_FLOAT_EQ(start.x, region.points.front().x);
    EXPECT_FLOAT_EQ(left.x, region.points.back().x);
    EXPECT_TRUE(std::all_of(region.points.begin(), region.points.end(), [](Gpoint point) {
        return point.y >= 0.5f;
    }));
    EXPECT_EQ(GHOLLOW, region.interior);
}

TEST_F(TestCurveGdp, usesTheCurrentFillColorForAChord)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));

    ASSERT_EQ(GERROR_NONE, gchord(&start, &top, &left));

    ASSERT_EQ(1u, output->regions.size());
    EXPECT_EQ(2, output->regions[0].colorIndex);
}

class TestSectorSweep : public TestCurveGdp, public testing::WithParamInterface<bool> {};

TEST_P(TestSectorSweep, joinsTheArcEndpointsThroughTheCenter)
{
    const bool major = GetParam();
    const Gpoint &through = major ? bottom : top;
    const Gpoint &end = major ? top : left;
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    ASSERT_EQ(GERROR_NONE, gsector(&start, &through, &end));

    ASSERT_EQ(1u, output->regions.size());
    const std::vector<Gpoint> &boundary = output->regions[0].points;
    ASSERT_GT(boundary.size(), 3u);
    EXPECT_FLOAT_EQ(start.x, boundary.front().x);
    EXPECT_FLOAT_EQ(end.x, boundary[boundary.size() - 2].x);
    EXPECT_FLOAT_EQ(end.y, boundary[boundary.size() - 2].y);
    EXPECT_FLOAT_EQ(0.5f, boundary.back().x);
    EXPECT_FLOAT_EQ(0.5f, boundary.back().y);
    EXPECT_TRUE(std::any_of(boundary.begin(), boundary.end(), [&](Gpoint point) {
        return point.x == through.x && point.y == through.y;
    }));
}

INSTANTIATE_TEST_SUITE_P(SectorSweeps, TestSectorSweep, testing::Bool());

TEST_F(TestCurveGdp, submitsACompleteCircle)
{
    const Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &start));

    ASSERT_EQ(1u, output->regions.size());
    const std::vector<Gpoint> &boundary = output->regions[0].points;
    EXPECT_FLOAT_EQ(start.x, boundary.front().x);
    EXPECT_FLOAT_EQ(start.x, boundary.back().x);
    EXPECT_LT(std::min_element(boundary.begin(), boundary.end(), [](Gpoint a, Gpoint b) {
        return a.y < b.y;
    })->y, 0.251f);
}

TEST_F(TestCurveGdp, replaysACircleWithNonuniformSegmentScaling)
{
    const Gpoint center{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gcreateseg(15));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gcircle(&center, &start));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Gfloat matrix[2][3]{{0.5f, 0, 0}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(15, matrix));
    output->regions.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(ws));

    ASSERT_EQ(1u, output->regions.size());
    const gks::FillArea &region = output->regions[0];
    EXPECT_EQ(GSOLID, region.interior);
    EXPECT_FLOAT_EQ(0.375f, region.points.front().x);
    EXPECT_FLOAT_EQ(0.5f, region.points.front().y);
    EXPECT_TRUE(std::all_of(region.points.begin(), region.points.end(), [](Gpoint point) {
        return std::abs(std::hypot(2 * point.x - 0.5, point.y - 0.5) - 0.25) < 1e-6;
    }));
}

TEST_F(TestCurveGdp, mapsRotatedUnequalEllipseAxesAsVectorsDuringReplay)
{
    const Gpoint center{0.5f, 0.5f};
    const Gpoint axisX{0.7f, 0.6f};
    const Gpoint axisY{0.45f, 0.6f};
    ASSERT_EQ(GERROR_NONE, gcreateseg(17));
    ASSERT_EQ(GERROR_NONE, gellipse(&center, &axisX, &axisY));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Gfloat shear[2][3]{{1, 0, 0}, {0.25f, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(17, shear));
    output->regions.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(ws));

    ASSERT_EQ(1u, output->regions.size());
    const std::vector<Gpoint> &boundary = output->regions[0].points;
    EXPECT_NEAR(0.85f, boundary.front().x, 1e-6f);
    EXPECT_TRUE(std::all_of(boundary.begin(), boundary.end(), [](Gpoint point) {
        const double x = point.x - 0.25 * point.y - 0.5;
        const double y = point.y - 0.5;
        return std::abs(std::hypot(4 * x + 2 * y, -4 * x + 8 * y) - 1) < 1e-5;
    }));
}

TEST_F(TestCurveGdp, rejectsNonperpendicularEllipseAxes)
{
    const Gpoint center{0.5f, 0.5f};

    const Gint status = gellipse(&center, &start, &left);

    EXPECT_EQ(GERROR_INVALID_GDP_DATA, status);
}

TEST_F(TestCurveGdp, interpolatesThroughTheKnotsDespiteARepeatedPoint)
{
    const Gpoint points[]{start, top, top, left, bottom};

    ASSERT_EQ(GERROR_NONE, gopencurve(5, points));

    ASSERT_EQ(1u, output->paths.size());
    const std::vector<Gpoint> &path = output->paths[0];
    for (const Gpoint knot : points)
    {
        EXPECT_EQ(1, std::count_if(path.begin(), path.end(), [&](Gpoint point) {
            return point.x == knot.x && point.y == knot.y;
        }));
    }
}

TEST_F(TestCurveGdp, reversesAnOpenCurveWithoutChangingItsShape)
{
    const Gpoint forward[]{start, top, left, bottom};
    const Gpoint reverse[]{bottom, left, top, start};
    ASSERT_EQ(GERROR_NONE, gopencurve(4, forward));

    ASSERT_EQ(GERROR_NONE, gopencurve(4, reverse));

    ASSERT_EQ(2u, output->paths.size());
    EXPECT_TRUE(std::equal(output->paths[0].begin(), output->paths[0].end(),
        output->paths[1].rbegin(), output->paths[1].rend(),
        [](Gpoint a, Gpoint b) { return a.x == b.x && a.y == b.y; }));
}

TEST_F(TestCurveGdp, clipsTheEndOfAnOpenCurve)
{
    const Gpoint points[]{start, top, left, {-0.25f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_EQ(GERROR_NONE, gopencurve(4, points));

    ASSERT_EQ(1u, output->paths.size());
    EXPECT_NEAR(0.0f, output->paths[0].back().x, 1e-6f);
}

class TestClosedCurveInterior : public TestCurveGdp, public testing::WithParamInterface<Gflinter> {};

TEST_P(TestClosedCurveInterior, closesTheInterpolatedBoundaryWithTheRequestedInterior)
{
    const Gpoint points[]{start, top, left};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GetParam()));

    ASSERT_EQ(GERROR_NONE, gclosedcurve(3, points));

    ASSERT_EQ(1u, output->regions.size());
    const gks::FillArea &region = output->regions[0];
    EXPECT_EQ(GetParam(), region.interior);
    ASSERT_GT(region.points.size(), 3u);
    EXPECT_FLOAT_EQ(start.x, region.points.back().x);
    EXPECT_FLOAT_EQ(start.y, region.points.back().y);
}

INSTANTIATE_TEST_SUITE_P(ClosedCurveInteriors, TestClosedCurveInterior, testing::Values(GHOLLOW, GSOLID));

TEST_F(TestCurveGdp, requiresThreeKnotsToCloseAnInterpolant)
{
    const Gpoint points[]{start, top};

    const Gint status = gclosedcurve(2, points);

    EXPECT_EQ(GERROR_INVALID_NUM_POINTS, status);
}

TEST(ClosedCurveGeometry, matchesTangentsAcrossTheClosingJoin)
{
    const Gpoint points[]{{0.75f, 0.5f}, {0.5f, 0.75f}, {0.25f, 0.5f}, {0.5f, 0.25f}};

    const std::optional<gks::GdpPath> path = gks::interpolatingGdp(GGDP_CLOSED_CURVE, 4, points);

    ASSERT_TRUE(path);
    ASSERT_EQ(4u, path->cubics.size());
    const std::array<Gpoint, 4> &first = path->cubics.front();
    const std::array<Gpoint, 4> &last = path->cubics.back();
    EXPECT_FLOAT_EQ(first[1].x - first[0].x, last[3].x - last[2].x);
    EXPECT_FLOAT_EQ(first[1].y - first[0].y, last[3].y - last[2].y);
}

class TestCurveRetention : public TestCurveGdp
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestCurveGdp::SetUp());
        output->acceptCurves = true;
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(ws, &viewport));
        ASSERT_EQ(GERROR_NONE, gopenws(wiss, nullptr, GWSTYPE_WISS));
        ASSERT_EQ(GERROR_NONE, gactivatews(wiss));
        ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
        ASSERT_EQ(GERROR_NONE, gsetpickid(43));
        ASSERT_EQ(GERROR_NONE, garc(&start, &top, &left));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gsetdet(segment, GDETECTABLE));
        output->curves.clear();
    }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wiss));
            EXPECT_EQ(GERROR_NONE, gclosews(wiss));
        }
        TestCurveGdp::TearDown();
    }

    static constexpr Gint wiss = 18;
    static constexpr Gint segment = 8;
};

TEST_F(TestCurveRetention, redrawsTheOriginalConicWithTheCurrentSegmentTransform)
{
    const Gfloat matrix[2][3]{{0.5f, 0, 0.125f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, matrix));
    output->curves.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(ws));

    ASSERT_EQ(1u, output->curves.size());
    EXPECT_FLOAT_EQ(0.125f, output->curves[0].axisX.x);
    EXPECT_FLOAT_EQ(0.375f, output->curves[0].center.x);
}

TEST_F(TestCurveRetention, copiesTheConicFromWissToTheNativeRenderer)
{
    const Gfloat matrix[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, matrix));
    output->curves.clear();

    ASSERT_EQ(GERROR_NONE, gcopysegws(ws, segment));

    ASSERT_EQ(1u, output->curves.size());
    EXPECT_FLOAT_EQ(0.625f, output->curves[0].center.x);
}

TEST_F(TestCurveRetention, insertsTheConicWithTheRequestedTransform)
{
    const Gfloat matrix[2][3]{{1, 0, 0}, {0, 0.5f, 0}};

    ASSERT_EQ(GERROR_NONE, ginsertseg(segment, matrix));

    ASSERT_EQ(1u, output->curves.size());
    EXPECT_FLOAT_EQ(0.125f, output->curves[0].axisY.y);
}

TEST_F(TestCurveRetention, picksTheTransformedArcWithItsOriginalIdentifier)
{
    const Gfloat matrix[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, matrix));

    const std::optional<Gpick> picked = gks::pickInputGeometry(ws, {62.5f, 75.0f});

    ASSERT_TRUE(picked);
    EXPECT_EQ(segment, picked->segment);
    EXPECT_EQ(43, picked->identifier);
}

class TestCurveMetafile : public TestCurveGdp
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestCurveGdp::SetUp());
        gks::setWorkstationFactoryForTest([this](const Gconn *connection)
        {
            std::unique_ptr<CurveRecorder> recorder = std::make_unique<CurveRecorder>();
            archive = recorder.get();
            return recorder;
        });
        const Gint status = gopenws(metafile, "gdp archive", GWSTYPE_GKSM_OUTPUT);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(metafile));
        active = true;
    }

    void TearDown() override
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(metafile));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(metafile));
        }
        TestCurveGdp::TearDown();
    }

    static constexpr Gint metafile = 19;
    CurveRecorder *archive = nullptr;
    bool opened = false;
    bool active = false;
};

TEST_F(TestCurveMetafile, replaysTheArcUsingAnExistingPolylineRecord)
{
    ASSERT_EQ(GERROR_NONE, garc(&start, &top, &left));
    const auto record = std::find_if(archive->items.begin(), archive->items.end(),
        [](const gks::MetafileItemData &item) { return item.type == gks::MetafileItem::Polyline; });
    ASSERT_NE(archive->items.end(), record);
    const gks::MetafileItemData item = *record;
    const Ggksmit info{static_cast<Gint>(item.type), static_cast<Gint>(item.payload.size())};
    output->paths.clear();

    ASSERT_EQ(GERROR_NONE, ginterpret(&info, item.payload.data()));

    ASSERT_EQ(1u, output->paths.size());
    const std::vector<Gpoint> &path = output->paths[0];
    EXPECT_TRUE(std::any_of(path.begin(), path.end(), [this](Gpoint point) {
        return point.x == top.x && point.y == top.y;
    }));
}

TEST(AxisAlignedGdp, preservesTheSignOfAClockwiseSweep)
{
    const Gpoint points[]{{0.75f, 0.5f}, {0.5f, 0.25f}, {0.25f, 0.5f}};
    const std::optional<gks::GdpPath> curve = gks::circularGdp(GGDP_ARC, points);
    ASSERT_TRUE(curve);

    const std::optional<gks::AxisAlignedGdp> geometry = gks::axisAlignedGdp(*curve);

    ASSERT_TRUE(geometry);
    EXPECT_NEAR(-3.141592653589793, geometry->sweep, 1e-9);
}

TEST(AxisAlignedGdp, rejectsARotatedUnequalEllipse)
{
    const Gpoint axisTips[]{{0.5f, 0.5f}, {0.7f, 0.6f}, {0.45f, 0.6f}};
    const std::optional<gks::GdpPath> curve = gks::ellipseGdp(axisTips);
    ASSERT_TRUE(curve);

    const std::optional<gks::AxisAlignedGdp> geometry = gks::axisAlignedGdp(*curve);

    EXPECT_FALSE(geometry);
}

class TestTekGdp : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTekGdp() : TestTerminalCapture(GetParam()) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    const Gpoint center{0.5f, 0.5f};
    const Gpoint start{0.75f, 0.5f};
    const Gpoint top{0.5f, 0.75f};
    const Gpoint left{0.25f, 0.5f};
};

TEST_P(TestTekGdp, encodesAThreePointCurveOnThisModel)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, garc(&start, &top, &left));

    const std::string commands = readOutput().bytes.substr(before);
    const std::size_t move = commands.find("\x1bLF");
    ASSERT_NE(std::string::npos, move);
    const std::size_t draw = commands.find("\x1bUC12", move);
    ASSERT_NE(std::string::npos, draw);
    EXPECT_EQ(15u, commands.size() - draw);
    Gdspsize device{};
    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GetParam(), &device));
    const Gfloat scale = static_cast<Gfloat>(std::min(device.raster.x, device.raster.y) - 1);
    const char *address = commands.data() + move + 3;
    const int x = ((address[3] & 31) << 7) | ((address[4] & 31) << 2) | (address[1] & 3);
    const int y = ((address[0] & 31) << 7) | ((address[2] & 31) << 2) | ((address[1] >> 2) & 3);
    EXPECT_EQ(std::lround(start.x * scale), x);
    EXPECT_EQ(std::lround(start.y * scale), y);
}

TEST_P(TestTekGdp, usesTheNativePanelClosureForASolidSector)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsector(&start, &top, &left));

    const std::string commands = readOutput().bytes.substr(before);
    const std::size_t pattern = commands.find("\x1bMP\"");
    ASSERT_NE(std::string::npos, pattern);
    const std::size_t panel = commands.find("\x1bLP", pattern);
    ASSERT_NE(std::string::npos, panel);
    const std::size_t curve = commands.find("\x1bUC32", panel);
    ASSERT_NE(std::string::npos, curve);
    EXPECT_NE(std::string::npos, commands.find("\x1bLE", curve));
}

TEST_P(TestTekGdp, usesTheNativeClosureForAHollowChord)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gchord(&start, &top, &left));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, commands.find("\x1bUC22"));
}

TEST_P(TestTekGdp, fallsBackWhenTheArcCrossesTheClipBoundary)
{
    Glimit window{0.35f, 0.8f, 0.1f, 0.9f};
    Glimit viewport{0, 1, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, garc(&start, &top, &left));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find("\x1bUC"));
    EXPECT_NE(std::string::npos, commands.find("\x1bLG"));
}

TEST_P(TestTekGdp, reusesTheCurveSmoothnessSetting)
{
    ASSERT_EQ(GERROR_NONE, garc(&start, &top, &left));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, garc(&start, &top, &left));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, commands.find("\x1bUC12"));
    EXPECT_EQ(std::string::npos, commands.find("\x1bUG"));
}

TEST_P(TestTekGdp, sendsACompleteCircleAsTwoSemicircles)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &start));

    const std::string commands = readOutput().bytes.substr(before);
    const std::size_t move = commands.find("\x1bLF");
    ASSERT_NE(std::string::npos, move);
    const std::size_t curve = commands.find("\x1bUC14", move);
    ASSERT_NE(std::string::npos, curve);
    ASSERT_EQ(25u, commands.size() - curve);
    EXPECT_EQ(commands.substr(move + 3, 5), commands.substr(curve + 20, 5));
}

TEST_P(TestTekGdp, fallsBackWhenTheCircleBecomesAnEllipse)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(9));
    ASSERT_EQ(GERROR_NONE, gcircle(&center, &start));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Gfloat stretch[2][3]{{0.5f, 0, 0.25f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(9, stretch));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find("\x1bUC"));
    EXPECT_NE(std::string::npos, commands.find("\x1bLG"));
}

INSTANTIATE_TEST_SUITE_P(Tek4107, TestTekGdp, testing::Values(GWSTYPE_TEK4107));

class TestTek4105Gdp : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4105Gdp() : TestTerminalCapture(GWSTYPE_TEK4105) {}
};

TEST_F(TestTek4105Gdp, usesTheSharedVectorPathForCircularCurves)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    const Gpoint start{0.75f, 0.5f};
    const Gpoint top{0.5f, 0.75f};
    const Gpoint end{0.25f, 0.5f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, garc(&start, &top, &end));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("\x1bUC"));
    EXPECT_NE(std::string::npos, output.find("\x1bLG"));
}

INSTANTIATE_TEST_SUITE_P(Tek4205, TestTekGdp, testing::Values(GWSTYPE_TEK4205));

class TestTek4205CurvedFill : public TestTekGdp {};

TEST_P(TestTek4205CurvedFill, usesTheTerminalPatternWithANativeChord)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gchord(&start, &top, &left));

    const std::string commands = readOutput().bytes.substr(before);
    const std::size_t pattern = commands.find("\x1bMP2");
    ASSERT_NE(std::string::npos, pattern);
    EXPECT_NE(std::string::npos, commands.find("\x1bUC22", pattern));
}

TEST_P(TestTek4205CurvedFill, realizesAnUnavailableColorThroughTheDefaultMapEntry)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(77));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gchord(&start, &top, &left));

    const std::string commands = readOutput().bytes.substr(before);
    const std::size_t pattern = commands.find("\x1bMP!");
    ASSERT_NE(std::string::npos, pattern);
    EXPECT_NE(std::string::npos, commands.find("\x1bUC22", pattern));
}

INSTANTIATE_TEST_SUITE_P(Tek4205, TestTek4205CurvedFill, testing::Values(GWSTYPE_TEK4205));

INSTANTIATE_TEST_SUITE_P(Tek4207, TestTekGdp, testing::Values(GWSTYPE_TEK4207));

INSTANTIATE_TEST_SUITE_P(Tek4208, TestTekGdp, testing::Values(GWSTYPE_TEK4208));

INSTANTIATE_TEST_SUITE_P(Tek4209, TestTekGdp, testing::Values(GWSTYPE_TEK4209));

INSTANTIATE_TEST_SUITE_P(Tek4224, TestTekGdp, testing::Values(GWSTYPE_TEK4224));

INSTANTIATE_TEST_SUITE_P(Tek4225, TestTekGdp, testing::Values(GWSTYPE_TEK4225));

INSTANTIATE_TEST_SUITE_P(Tek4235, TestTekGdp, testing::Values(GWSTYPE_TEK4235));

INSTANTIATE_TEST_SUITE_P(Tek4235EightPlane, TestTekGdp, testing::Values(GWSTYPE_TEK4235_8PLANE));

INSTANTIATE_TEST_SUITE_P(Tek4236, TestTekGdp, testing::Values(GWSTYPE_TEK4236));

INSTANTIATE_TEST_SUITE_P(Tek4237, TestTekGdp, testing::Values(GWSTYPE_TEK4237));

INSTANTIATE_TEST_SUITE_P(Tek4237EightPlane, TestTekGdp, testing::Values(GWSTYPE_TEK4237_8PLANE));

class TestRegisGdp : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestRegisGdp() : TestTerminalCapture(GetParam()) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        if (GetParam() != GWSTYPE_VT330 && GetParam() != GWSTYPE_VT340)
        {
            // Earlier devices address two scan lines per GKS raster row.
            Glimit window{0, 1, 0, 1};
            Glimit viewport{0, 1, 0.25f, 0.75f};
            ASSERT_EQ(GERROR_NONE, gsetwindow(1, &window));
            ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
            ASSERT_EQ(GERROR_NONE, gselntran(1));
        }
    }

    const Gpoint start{0.75f, 0.5f};
    const Gpoint top{0.5f, 0.75f};
    const Gpoint left{0.25f, 0.5f};
    const Gpoint bottom{0.5f, 0.25f};
    const Gpoint center{0.5f, 0.5f};
};

TEST_P(TestRegisGdp, encodesTheClockwiseArcAboutItsCenter)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, garc(&start, &bottom, &left));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("C(A-180C)["));
}

TEST_P(TestRegisGdp, addsTheOpenInterpolationEndpointPositions)
{
    const Gpoint knots[]{start, top, left, bottom};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gopencurve(4, knots));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("C(S)[]["));
    EXPECT_NE(std::string::npos, output.find("[](E)"));
}

TEST_P(TestRegisGdp, closesTheNativeInterpolant)
{
    const Gpoint knots[]{start, top, left, bottom};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclosedcurve(4, knots));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("C(B)["));
    EXPECT_NE(std::string::npos, output.find("(E)"));
}

TEST_P(TestRegisGdp, retainsTheSharedRendererForAnEllipse)
{
    const Gpoint firstAxis{0.75f, 0.5f};
    const Gpoint secondAxis{0.5f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &firstAxis, &secondAxis));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("C["));
    EXPECT_NE(std::string::npos, output.find("V["));
}

INSTANTIATE_TEST_SUITE_P(Vt125, TestRegisGdp, testing::Values(GWSTYPE_VT125));

class TestRegisCurvedFill : public TestRegisGdp {};

TEST_P(TestRegisCurvedFill, shadesACircleToItsCenterline)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &start));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("W(I2)"));
    EXPECT_NE(std::string::npos, output.find("C(W(S1,S[,"));
}

TEST_P(TestRegisCurvedFill, fillsAnInterpolatedBoundaryWithTheSelectedColor)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(3));
    const Gpoint knots[]{start, top, left, bottom};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclosedcurve(4, knots));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("W(I3)"));
    EXPECT_NE(std::string::npos, output.find("F(C(B)"));
}

INSTANTIATE_TEST_SUITE_P(Vt240, TestRegisGdp, testing::Values(GWSTYPE_VT240));

INSTANTIATE_TEST_SUITE_P(Vt241, TestRegisGdp, testing::Values(GWSTYPE_VT241));

class TestVT240ChordFill : public TestRegisGdp {};

TEST_P(TestVT240ChordFill, usesTheArcAndClosingVectorForAnEligibleChord)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gchord(&start, &top, &left));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("F(C(A180C)[50,378]V[75,378])"))
        << testing::PrintToString(bytes);
}

TEST_P(TestVT240ChordFill, keepsOversizedChordBoundariesOnTheSharedPath)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gchord(&start, &top, &left));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, bytes.find("F(C(A")) << testing::PrintToString(bytes);
    EXPECT_NE(std::string::npos, bytes.find("F(V(B)")) << testing::PrintToString(bytes);
}

TEST_P(TestVT240ChordFill, usesTheSharedBoundaryForAnUnsupportedSweep)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const Gpoint mid{0.7309699f, 0.5956709f};
    const Gpoint end{0.6767767f, 0.6767767f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gchord(&start, &mid, &end));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, bytes.find("F(C(A")) << testing::PrintToString(bytes);
    EXPECT_NE(std::string::npos, bytes.find("F(V(B)")) << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(Monochrome, TestVT240ChordFill, testing::Values(GWSTYPE_VT240));

class TestVT240CurvedFill : public TestRegisGdp {};

TEST_P(TestVT240CurvedFill, keepsACircleWithinTheVertexBudget)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const Gpoint radiusPoint{center.x + 42.25f / 239, center.y};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &radiusPoint));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("C(W(S1,S[,", before));
}

TEST_P(TestVT240CurvedFill, usesAFlattenedContourForACircleAboveTheVertexBudget)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const Gpoint radiusPoint{center.x + 43.25f / 239, center.y};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &radiusPoint));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("F(C["));
    EXPECT_NE(std::string::npos, output.find("F(V(B)"));
}

TEST_P(TestVT240CurvedFill, usesAFlattenedContourForAnInterpolantWithoutABound)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const Gpoint knots[]{start, top, left, bottom};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclosedcurve(4, knots));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("F(C(B)"));
    EXPECT_NE(std::string::npos, output.find("F(V(B)"));
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240CurvedFill,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVT241SectorFill : public TestRegisGdp {};

TEST_P(TestVT241SectorFill, fillsTheClosedNativeSectorWithTheSelectedColor)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint background[]{{0.20f, 0.20f}, {0.80f, 0.20f}, {0.80f, 0.80f}, {0.20f, 0.80f}};
    ASSERT_EQ(GERROR_NONE, gfillarea(4, background));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(3));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsector(&start, &top, &left));

    const std::string bytes = readOutput().bytes.substr(before);
    const std::size_t color = bytes.find("W(I3)");
    ASSERT_NE(std::string::npos, color) << testing::PrintToString(bytes);
    EXPECT_NE(std::string::npos, bytes.find("F(C(A180C)[50,378]V[50,378][75,378])", color))
        << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(Color, TestVT241SectorFill, testing::Values(GWSTYPE_VT241));

class TestVT240Sixel : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestVT240Sixel() : TestTerminalCapture(GetParam()) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Glimit viewport{0, 239, 0, 239};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    static Gpoint fromScan(Gfloat x, Gfloat scan)
    {
        return {(x - 0.25f) / 239, (239.25f - scan) / 239};
    }
};

TEST_P(TestVT240Sixel, emitsTwoIndexedColorsInTopDownBands)
{
    Grect area{fromScan(4, 6), fromScan(12, 18)};
    Gidim dimensions{2, 4};
    Gint indices[]{0, 1, 1, 1, 1, 0, 1, 1};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcellarray(&area, &dimensions, indices));

    const terminal_test::TerminalBytes image{readOutput().bytes.substr(before)};
    EXPECT_EQ((terminal_test::TerminalBytes{
        "\x1bP1;1q-#0!4?!4F$#1!4?!4w!4~-#0!8?!4F$#1!4?!4~!4w\x1b\\"}),
        image);
}

TEST_P(TestVT240Sixel, restoresReGISWriteAttributesAfterSixels)
{
    Grect area{fromScan(4, 6), fromScan(12, 12)};
    Gidim dimensions{1, 1};
    Gint index = 1;
    Gpoint line[]{fromScan(4, 18), fromScan(12, 18)};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gcellarray(&area, &dimensions, &index));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(
        "\x1bP1pW(I1)W(P11111111)P", before));
}

INSTANTIATE_TEST_SUITE_P(VT240, TestVT240Sixel, testing::Values(GWSTYPE_VT240));

class TestVT240SixelPalette : public TestVT240Sixel {};

TEST_P(TestVT240SixelPalette, selectsFourIndicesWithoutRewritingTheirPalette)
{
    Gcobundl colors[]{{0.34f, 0.34f, 0.34f}, {0.67f, 0.67f, 0.67f},
        {1, 1, 1}, {0, 0, 0}};
    for (Gint index = 0; index < 4; ++index)
    {
        ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, index, &colors[index]));
    }
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::string defined = readOutput().bytes;
    ASSERT_NE(std::string::npos, defined.rfind("S(M3("));
    Grect area{fromScan(1, 6), fromScan(5, 12)};
    Gidim dimensions{4, 1};
    Gint indices[]{3, 0, 2, 1};

    ASSERT_EQ(GERROR_NONE, gcellarray(&area, &dimensions, indices));

    EXPECT_EQ("\x1bP1;1q-#0??~$#1!4?~$#2???~$#3?~\x1b\\",
        readOutput().bytes.substr(defined.size()));
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240SixelPalette,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVT240ClippedSixel : public TestVT240Sixel
{
protected:
    static Grect imageArea() { return {fromScan(4, 6), fromScan(12, 18)}; }

    static void setClip()
    {
        const Gpoint upper = fromScan(6, 8);
        const Gpoint lower = fromScan(10, 14);
        Glimit clip{upper.x, lower.x, lower.y, upper.y};
        ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
        ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
        ASSERT_EQ(GERROR_NONE, gselntran(1));
    }

    static void sendImage(Gint color)
    {
        Grect area = imageArea();
        Gidim dimensions{1, 1};
        ASSERT_EQ(GERROR_NONE, gcellarray(&area, &dimensions, &color));
    }
};

TEST_P(TestVT240ClippedSixel, clipsSixelMasksAcrossPartialBands)
{
    ASSERT_NO_FATAL_FAILURE(setClip());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(sendImage(2));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bP1;1q-#2!6?!4{-#2!6?!4B\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestVT240ClippedSixel, remembersOnlyThePixelsWrittenAfterRetainedReplay)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    ASSERT_NO_FATAL_FAILURE(sendImage(1));
    ASSERT_NO_FATAL_FAILURE(setClip());
    ASSERT_NO_FATAL_FAILURE(sendImage(2));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gselntran(0));
    const Gpoint inside = fromScan(8, 10);
    const Gpoint outside = fromScan(5, 9);
    Gint interior = -1;
    Gint surrounding = -1;

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &inside, &interior));
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &outside, &surrounding));

    EXPECT_EQ(2, interior);
    EXPECT_EQ(1, surrounding);
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240ClippedSixel,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVT240GraphicsText : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    explicit TestVT240GraphicsText(bool preserve = false)
        : TestTerminalCapture(GetParam(), preserve) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Glimit viewport{0, 100, 0, 100};
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.15f));
    }

    Gpoint anchor{0.25f, 0.25f};
};

TEST_P(TestVT240GraphicsText, drawsTheFifteenRowCellWithTheDocumentedSize)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(
        "P[25,400]T(S2,D0,I0)\"AB\"", before));
}

TEST_P(TestVT240GraphicsText, reportsNumericMetricsForTheFifteenRowCell)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.25f, extent.corner_1.x);
    EXPECT_FLOAT_EQ(0.25f, extent.corner_1.y);
    EXPECT_FLOAT_EQ(0.61f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(0.40f, extent.corner_3.y);
    EXPECT_FLOAT_EQ(0.61f, extent.concat.x);
}

TEST_P(TestVT240GraphicsText, keepsStrokeTextForAnUnrepresentableSize)
{
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.13f));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("\"AB\""));
    EXPECT_NE(std::string::npos, output.find("V["));
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240GraphicsText,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVT240TextSpacing : public TestVT240GraphicsText
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestVT240GraphicsText::SetUp());
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.10f));
        ASSERT_EQ(GERROR_NONE, gsetcharexpan(2));
        ASSERT_EQ(GERROR_NONE, gsetcharspace(0.5f));
    }
};

TEST_P(TestVT240TextSpacing, encodesDistinctDisplayUnitAndAdvanceWidths)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(
        "T(S[17,20],U[16,20],D0,I0)[22,]\"AB\"", before));
}

TEST_P(TestVT240TextSpacing, keepsTheTrailingBearingSeparateFromConcatenation)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.25f, extent.corner_1.x);
    EXPECT_FLOAT_EQ(0.64f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(0.69f, extent.concat.x);
}

TEST_P(TestVT240TextSpacing, restoresStandardCellAndAdvanceForPlainText)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1));
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "CD"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("T(S1,D0,I0)\"CD\"", before));
}

TEST_P(TestVT240TextSpacing, fallsBackWhenTheExpandedDisplayCellCrossesTheClip)
{
    Glimit bounds{0, 0.62f, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &bounds));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &bounds));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("\"AB\""));
    EXPECT_NE(std::string::npos, output.find("V["));
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240TextSpacing,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVT240TextDirection : public TestVT240GraphicsText
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestVT240GraphicsText::SetUp());
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.10f));
    }
};

TEST_P(TestVT240TextDirection, rotatesTheGlyphsAndUsesPhysicalRowPitchForAdvance)
{
    Gpoint up{1, 0};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(
        "P[34,428]T(D0,S1,D90,I0)[,+18]\"AB\"", before));
}

TEST_P(TestVT240TextDirection, separatesAnUpwardStringFromUprightGlyphs)
{
    ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_UP));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(
        "P[25,410]T(D0,S1,D0,I0)[,-20]\"AB\"", before));
}

TEST_P(TestVT240TextDirection, reportsTheExtentAndAdvanceOfAnUpwardString)
{
    ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_UP));
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.34f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(0.45f, extent.corner_3.y);
    EXPECT_FLOAT_EQ(0.25f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.45f, extent.concat.y);
}

TEST_P(TestVT240TextDirection, retainsStrokeForADiagonalGlyphBasis)
{
    Gpoint up{1, 1};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("\"AB\""));
    EXPECT_NE(std::string::npos, output.find("V["));
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240TextDirection,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVT240ItalicText : public TestVT240GraphicsText
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestVT240GraphicsText::SetUp());
        Gtxfp italic{5, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&italic));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.10f));
    }
};

TEST_P(TestVT240ItalicText, selectsTheDocumentedNativeSlant)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("T(S1,D0,I-22)\"AB\"", before));
}

TEST_P(TestVT240ItalicText, reportsSlantOverhangWithoutChangingAdvance)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.17f, extent.corner_1.x);
    EXPECT_FLOAT_EQ(0.43f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(0.43f, extent.concat.x);
}

TEST_P(TestVT240ItalicText, usesStrokeWhenTheSlantWouldCrossTheClip)
{
    Glimit clip{0.20f, 1, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("I-22"));
    EXPECT_NE(std::string::npos, output.find("V["));
}

TEST_P(TestVT240ItalicText, restoresUprightRenderingAfterItalicText)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    Gtxfp upright{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&upright));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "CD"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("T(S1,D0,I0)\"CD\"", before));
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240ItalicText,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVT240BitmapText : public TestVT240GraphicsText
{
protected:
    explicit TestVT240BitmapText(bool preserve = false) : TestVT240GraphicsText(preserve) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestVT240GraphicsText::SetUp());
        Gtxfp numbers{10, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&numbers));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.10f));
    }
};

TEST_P(TestVT240BitmapText, advertisesTheNativeNumericAlphabet)
{
    Gtxfp fonts[16]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint available = 0;

    ASSERT_EQ(GERROR_NONE, ginqtextfacil(GetParam(), 16, &available, &facilities));

    EXPECT_NE(fonts + facilities.fps,
        std::find_if(fonts, fonts + facilities.fps, [](const Gtxfp &font) {
            return font.font == 10 && font.prec == GP_STRING;
        }));
}

TEST_P(TestVT240BitmapText, loadsTheUsedGlyphBeforeSelectingTheNumericAlphabet)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "1"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find(
        "L(A3\"GKSNum\")\"1\"00,18,38,18,18,18,18,7E,00,00;T(A3)"))
        << testing::PrintToString(output);
    EXPECT_NE(std::string::npos, output.find("T(S1,D0,I0)\"1\""));
}

TEST_P(TestVT240BitmapText, reusesTheLoadedGlyphDuringRetainedReplay)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "1"));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("L(A3"));
    EXPECT_NE(std::string::npos, output.find("T(S1,D0,I0)\"1\""));
}

TEST_P(TestVT240BitmapText, measuresTheSelectedBitmapCell)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "1", &extent));

    EXPECT_FLOAT_EQ(0.34f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.35f, extent.corner_3.y);
}

TEST_P(TestVT240BitmapText, restoresTheRomAlphabetForPlainText)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "1"));
    Gtxfp upright{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&upright));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "A"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("T(A0)", before));
}

TEST_P(TestVT240BitmapText, usesStrokeForCharactersOutsideTheNumericAlphabet)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "1A"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("L(A3"));
    EXPECT_NE(std::string::npos, output.find("V["));
}

class TestVT240PreservedBitmapText : public TestVT240BitmapText
{
protected:
    TestVT240PreservedBitmapText() : TestVT240BitmapText(true) {}
};

TEST_P(TestVT240PreservedBitmapText, leavesUnownedTerminalGlyphDefinitionsIntact)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "1"));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("L(A3"));
    EXPECT_NE(std::string::npos, output.find("V["));
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240BitmapText,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));
INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240PreservedBitmapText,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVT240PolygonLimit : public TestRegisGdp
{
protected:
    static std::vector<Gpoint> perimeter(Gint bottomCount)
    {
        constexpr Gfloat low = 0.1f;
        constexpr Gfloat length = 0.8f;
        std::vector<Gpoint> points;
        for (Gint i = 0; i < bottomCount; ++i)
        {
            points.push_back({low + length * i / bottomCount, low});
        }
        for (Gint i = 0; i < 64; ++i)
        {
            const Gfloat offset = length * i / 64;
            points.push_back({low + length, low + offset});
        }
        for (Gint i = 0; i < 64; ++i)
        {
            points.push_back({low + length - length * i / 64, low + length});
        }
        for (Gint i = 0; i < 64; ++i)
        {
            points.push_back({low, low + length - length * i / 64});
        }
        return points;
    }
};

TEST_P(TestVT240PolygonLimit, fallsBackAboveThePhysicalVertexLimit)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    std::vector<Gpoint> polygon = perimeter(65);
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(static_cast<Gint>(polygon.size()), polygon.data()));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, output.find("F(V"));
}

TEST_P(TestVT240PolygonLimit, ignoresDuplicatesAndExplicitClosureAtTheVertexLimit)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    std::vector<Gpoint> polygon = perimeter(64);
    polygon.insert(polygon.begin() + 1, polygon.front());
    polygon.push_back(polygon.front());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(static_cast<Gint>(polygon.size()), polygon.data()));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("F(V"));
}

INSTANTIATE_TEST_SUITE_P(VT240Series, TestVT240PolygonLimit,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestRegisSectorFill : public TestRegisGdp {};

TEST_P(TestRegisSectorFill, fillsTheArcAndItsTwoRadialEdges)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsector(&start, &top, &left));

    const std::string output = readOutput().bytes.substr(before);
    const std::size_t arc = output.find("F(C(A180C)[");
    ASSERT_NE(std::string::npos, arc);
    EXPECT_NE(std::string::npos, output.find("V[", arc));
}

INSTANTIATE_TEST_SUITE_P(Vt330, TestRegisGdp, testing::Values(GWSTYPE_VT330));
INSTANTIATE_TEST_SUITE_P(Vt330, TestRegisCurvedFill, testing::Values(GWSTYPE_VT330));
INSTANTIATE_TEST_SUITE_P(Vt330, TestRegisSectorFill, testing::Values(GWSTYPE_VT330));

INSTANTIATE_TEST_SUITE_P(Vt340, TestRegisGdp, testing::Values(GWSTYPE_VT340));
INSTANTIATE_TEST_SUITE_P(Vt340, TestRegisCurvedFill, testing::Values(GWSTYPE_VT340));
INSTANTIATE_TEST_SUITE_P(Vt340, TestRegisSectorFill, testing::Values(GWSTYPE_VT340));

INSTANTIATE_TEST_SUITE_P(Gigi, TestRegisGdp, testing::Values(GWSTYPE_GIGI));

class TestAedGdp : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestAedGdp() : TestTerminalCapture(GetParam()) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Glimit viewport{0, 400, 0, 400};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    const Gpoint center{0.5f, 0.5f};
    const Gpoint radius{0.75f, 0.5f};
};

TEST_P(TestAedGdp, drawsTheCircleAtTheCurrentAccessPosition)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &radius));

    const std::string commands = readOutput().bytes.substr(before);
    ASSERT_GE(commands.size(), 2u);
    EXPECT_EQ("Od", commands.substr(commands.size() - 2));
}

TEST_P(TestAedGdp, leavesFilledCirclesOnTheSharedPath)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &radius));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find("Od"));
    EXPECT_FALSE(commands.empty());
}

TEST_P(TestAedGdp, fillsACircleNativelyOnAKnownBackground)
{
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &radius));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, commands.find(std::string("OdB\x01", 4)));
}

TEST_P(TestAedGdp, keepsOutOfRangeRadiiOnTheSharedPath)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const Gpoint large{0.875f, 0.5f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &large));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find(std::string("O\x96", 2)));
    EXPECT_FALSE(commands.empty());
}

INSTANTIATE_TEST_SUITE_P(Aed512, TestAedGdp, testing::Values(GWSTYPE_AED512));
INSTANTIATE_TEST_SUITE_P(Aed767, TestAedGdp, testing::Values(GWSTYPE_AED767));
INSTANTIATE_TEST_SUITE_P(Aed1024, TestAedGdp, testing::Values(GWSTYPE_AED1024));

class TestAed767Ellipse : public TestAedGdp {};

TEST_P(TestAed767Ellipse, encodesTheManualsSixtyByThirtyPixelEllipse)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const Gpoint xAxis{0.575f, 0.5f};
    const Gpoint yAxis{0.5f, 0.5375f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &xAxis, &yAxis));

    const std::string bytes = readOutput().bytes.substr(before);
    ASSERT_GE(bytes.size(), 5u);
    EXPECT_EQ(std::string("+\"\x3c\x1e\x40"), bytes.substr(bytes.size() - 5));
}

INSTANTIATE_TEST_SUITE_P(Manual, TestAed767Ellipse, testing::Values(GWSTYPE_AED767));

class TestAed1024Ellipse : public TestAedGdp {};

TEST_P(TestAed1024Ellipse, sendsTheLargestDocumentedAxisSize)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const Gpoint xAxis{0.81875f, 0.5f};
    const Gpoint yAxis{0.5f, 0.66f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &xAxis, &yAxis));

    const std::string bytes = readOutput().bytes.substr(before);
    ASSERT_GE(bytes.size(), 5u);
    EXPECT_EQ(std::string("+\"\xff\x80\x40"), bytes.substr(bytes.size() - 5));
}

TEST_P(TestAed1024Ellipse, fallsBackOnePixelBeyondTheSizeOperand)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const Gpoint xAxis{0.82f, 0.5f};
    const Gpoint yAxis{0.5f, 0.66f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &xAxis, &yAxis));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, bytes.find("+\"")) << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(Manual, TestAed1024Ellipse, testing::Values(GWSTYPE_AED1024));

class TestAedEllipse : public TestAedGdp {};

TEST_P(TestAedEllipse, encodesTheAxisSizesAndTheCalculatedShapeConstant)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const Gpoint secondAxis{0.5f, 0.625f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &radius, &secondAxis));

    const std::string commands = readOutput().bytes.substr(before);
    ASSERT_GE(commands.size(), 5u);
    const std::string expected = "+\"\xc8\x64\x40";
    EXPECT_EQ(expected, commands.substr(commands.size() - 5));
}

TEST_P(TestAedEllipse, repositionsTheNextPrimitiveAfterAnEllipse)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const Gpoint secondAxis{0.5f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gellipse(&center, &radius, &secondAxis));
    const std::string initial = readOutput().bytes;
    ASSERT_NE(std::string::npos, initial.find("+\""));
    const std::size_t before = initial.size();

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &radius));

    const std::string commands = readOutput().bytes.substr(before);
    ASSERT_FALSE(commands.empty());
    EXPECT_EQ('Q', commands.front());
}

TEST_P(TestAedEllipse, rasterizesRotatedEllipsesThroughTheSharedPath)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const Gpoint firstAxis{0.7f, 0.6f};
    const Gpoint secondAxis{0.45f, 0.6f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &firstAxis, &secondAxis));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find("+\""));
    EXPECT_FALSE(commands.empty());
}

TEST_P(TestAedEllipse, rasterizesFilledEllipsesThroughTheSharedPath)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const Gpoint firstAxis{0.575f, 0.5f};
    const Gpoint secondAxis{0.5f, 0.5375f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &firstAxis, &secondAxis));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find("+\""));
    EXPECT_FALSE(commands.empty());
}

TEST_P(TestAedEllipse, clipsTheEllipseThroughTheSharedPath)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    const Gpoint adjacentCenter{0.05f, 0.5f};
    const Gpoint firstAxis{0.125f, 0.5f};
    const Gpoint secondAxis{0.05f, 0.5375f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&adjacentCenter, &firstAxis, &secondAxis));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find("+\""));
    EXPECT_FALSE(commands.empty());
}

TEST_P(TestAedEllipse, fallsBackWhenTheEllipseIsTooWideForTheCommand)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    Glimit window{0, 1, 0.25f, 0.75f};
    Glimit viewport{0, 700, 0, 400};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const Gpoint firstAxis{0.9f, 0.5f};
    const Gpoint secondAxis{0.5f, 0.7f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gellipse(&center, &firstAxis, &secondAxis));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, commands.find("+\""));
    EXPECT_FALSE(commands.empty());
}

INSTANTIATE_TEST_SUITE_P(Aed767, TestAedEllipse, testing::Values(GWSTYPE_AED767));
INSTANTIATE_TEST_SUITE_P(Aed1024, TestAedEllipse, testing::Values(GWSTYPE_AED1024));

class TestAed1024Ring : public TestAedGdp
{
protected:
    const Gpoint inner{0.65f, 0.5f};
    const Gpoint outer{0.6575f, 0.5f};
};

TEST_P(TestAed1024Ring, reproducesTheManualsFourContiguousRadii)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gring(&center, &inner, &outer));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("n?n>n=n<")) << testing::PrintToString(bytes);
}

TEST_P(TestAed1024Ring, retainsTheRingForReplay)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gcreateseg(25));
    ASSERT_EQ(GERROR_NONE, gring(&center, &inner, &outer));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("n?n>n=n<")) << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(Aed1024, TestAed1024Ring, testing::Values(GWSTYPE_AED1024));

TEST_F(TestCurveGdp, preservesTheHoleInTheSharedRingContour)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    const Gpoint inner{0.625f, 0.5f};
    const Gpoint center{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gring(&center, &inner, &start));

    ASSERT_EQ(2u, output->regions.size());
    for (const gks::FillArea &half : output->regions)
    {
        ASSERT_GT(half.points.size(), 4u);
        EXPECT_NE(half.points.end(), std::find_if(half.points.begin(), half.points.end(),
            [&](Gpoint point) { return point.x == inner.x && point.y == inner.y; }));
    }
}

TEST(TestRingGdpMetafile, preservesRingGeometryForReplay)
{
    const Gpoint points[]{{0.5f, 0.5f}, {0.625f, 0.5f}, {0.75f, 0.5f}};
    std::optional<gks::GdpPath> ring = gks::ringGdp(points);
    ASSERT_TRUE(ring);
    ring->axisY.y /= 2;
    gks::FillArea area{};
    area.interior = GHOLLOW;
    area.styleIndex = 1;
    area.colorIndex = 1;
    area.points = gks::flattenGdp(*ring, 4096);
    area.curve = std::make_shared<const gks::GdpPath>(*ring);

    const gks::MetafileItemData item = gks::encodeMetafilePrimitive(area, {}, {}, 0);
    const std::optional<gks::MetafilePrimitive> decoded =
        gks::decodeMetafilePrimitive(item.type, item.payload);

    ASSERT_TRUE(decoded);
    const gks::FillArea &restored = std::get<gks::FillArea>(decoded->value);
    ASSERT_TRUE(restored.curve);
    EXPECT_EQ(GGDP_RING, restored.curve->identifier);
    EXPECT_DOUBLE_EQ(ring->innerRadiusRatio, restored.curve->innerRadiusRatio);
    EXPECT_FLOAT_EQ(ring->axisX.x, restored.curve->axisX.x);
    EXPECT_FLOAT_EQ(ring->axisY.y, restored.curve->axisY.y);
}

class TestAedSeedFill : public TestAedGdp {};

TEST_P(TestAedSeedFill, sendsTheBoundaryColorAfterSelectingTheFillColor)
{
    ASSERT_EQ(GERROR_NONE, gsetclip(GNOCLIP));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gaedboundaryfill(&center, 3));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("C\x02" "B\x03"))
        << testing::PrintToString(bytes);
}

TEST_P(TestAedSeedFill, rejectsClippingBeforeSendingTheFill)
{
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gaedboundaryfill(&center, 3);

    ASSERT_EQ(GERROR_ACTIVE_WS_CANT_GENERATE_GDP_TRANS_CLIP, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

TEST_P(TestAedSeedFill, replaysTheSeedAfterTheEarlierSegmentMarks)
{
    ASSERT_EQ(GERROR_NONE, gsetclip(GNOCLIP));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));
    ASSERT_EQ(GERROR_NONE, gcreateseg(17));
    Gpoint outline[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f},
        {0.25f, 0.75f}, {0.25f, 0.25f}};
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));
    ASSERT_EQ(GERROR_NONE, gpolyline(5, outline));
    ASSERT_EQ(GERROR_NONE, gaedboundaryfill(&center, 3));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string bytes = readOutput().bytes.substr(before);
    const std::size_t outlineColor = bytes.find("C\x03");
    ASSERT_NE(std::string::npos, outlineColor) << testing::PrintToString(bytes);
    EXPECT_NE(std::string::npos, bytes.find("C\x02" "B\x03", outlineColor))
        << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(Aed, TestAedSeedFill,
    testing::Values(GWSTYPE_AED512, GWSTYPE_AED767, GWSTYPE_AED1024));


class TestTek4014IntensityGdp : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4014IntensityGdp() : TestTerminalCapture(GWSTYPE_TEK4014_ENHANCED) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    Gpoint position{0.5f, 0.5f};
};

TEST_F(TestTek4014IntensityGdp, sendsTheRequestedFocusedIntensityBeforeTheAddress)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtek4014intensitypoint(&position, 'r'));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("\x1b\x1c" "r jl L"))
        << testing::PrintToString(bytes);
}

TEST_F(TestTek4014IntensityGdp, restoresDefaultIntensityForOrdinaryMarkers)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtek4014intensitypoint(&position, '2'));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &position));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("\x1b\x1c" "2 jl L_\x1f\x1c jl L\x1f"))
        << testing::PrintToString(bytes);
}

TEST_F(TestTek4014IntensityGdp, rejectsTheReservedTildeCode)
{
    const std::size_t before = readOutput().bytes.size();

    const Gint result = gtek4014intensitypoint(&position, '~');

    EXPECT_EQ(GERROR_INVALID_GDP_DATA, result);
    EXPECT_EQ(before, readOutput().bytes.size());
}

TEST_F(TestTek4014IntensityGdp, dropsThePointOutsideTheGksClip)
{
    Glimit window{0, 1, 0, 1};
    Glimit viewport{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    const Gpoint outside{-0.25f, 0.5f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtek4014intensitypoint(&outside, 'w'));

    EXPECT_EQ(before, readOutput().bytes.size());
}

TEST_F(TestTek4014IntensityGdp, replaysTheRequestedIntensityFromASegment)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, gtek4014intensitypoint(&position, 'r'));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("\x1b\x1c" "r jl L"))
        << testing::PrintToString(bytes);
}

class TestArcDirection : public TestCurveGdp, public testing::WithParamInterface<bool> {};

TEST_P(TestArcDirection, followsTheThroughPointAlongTheMajorArc)
{
    const bool reverse = GetParam();
    Gpoint points[]{reverse ? top : start, bottom, reverse ? start : top};

    ASSERT_EQ(GERROR_NONE, ggdp(3, points, GGDP_ARC, nullptr));

    ASSERT_EQ(1u, output->paths.size());
    const std::vector<Gpoint> &path = output->paths[0];
    ASSERT_GT(path.size(), 3u);
    EXPECT_FLOAT_EQ(points[0].x, path.front().x);
    EXPECT_FLOAT_EQ(points[2].y, path.back().y);
    EXPECT_TRUE(std::any_of(path.begin(), path.end(), [this](Gpoint point) {
        return point.x == bottom.x && point.y == bottom.y;
    }));
    EXPECT_TRUE(std::all_of(path.begin(), path.end(), [](Gpoint point) {
        return std::abs(std::hypot(point.x - 0.5, point.y - 0.5) - 0.25) < 1e-6;
    }));
}

INSTANTIATE_TEST_SUITE_P(SignedSweep, TestArcDirection, testing::Bool());

TEST_F(TestCurveGdp, rejectsACollinearArc)
{
    const Gpoint middle{0.5f, 0.5f};

    const Gint status = garc(&start, &middle, &left);

    EXPECT_EQ(GERROR_INVALID_GDP_DATA, status);
}

TEST_F(TestCurveGdp, clipsAnArcAfterConstructingItInWorldCoordinates)
{
    Glimit window{0, 1, 0, 1};
    Glimit viewport{0.15f, 0.85f, 0.2f, 0.6f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &window));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    const Gpoint outside{-0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, garc(&start, &top, &outside));

    ASSERT_EQ(1u, output->paths.size());
    EXPECT_NEAR(viewport.xmin, output->paths[0].back().x, 1e-6f);
}
}

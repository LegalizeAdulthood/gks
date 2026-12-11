#include <TestGKSOpen.h>
#include <error.h>

#include <gks/gdp_extensions.h>
#include <gks/workstation.h>


namespace
{
class MotionRecordingWorkstation : public gks::Workstation
{
public:
    bool enabled = true;
    std::vector<std::size_t> runs;
    std::vector<Gint> colors;

    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] Gint type,
        Gint color, [[maybe_unused]] Gfloat width, [[maybe_unused]] const Glimit *clip) override
    {
        colors.push_back(color);
    }

    void fillArea(const gks::FillArea &area, [[maybe_unused]] const Gtran &transform) override
    {
        colors.push_back(area.colorIndex);
    }

    bool schedulesSegmentMotion() const override { return enabled; }

    void drawSegmentMotion(const std::vector<gks::SegmentMotionDraw> &draws) override
    {
        runs.push_back(draws.size());
        for (const gks::SegmentMotionDraw &draw : draws)
        {
            draw(*this);
        }
    }
};

class TestSegmentMotion : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 6;
    MotionRecordingWorkstation *recording = nullptr;
    Gpoint line[2]{{0.25f, 0.25f}, {0.5f, 0.25f}};
    Gpoint marker{0.75f, 0.75f};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<MotionRecordingWorkstation> backend =
                std::make_unique<MotionRecordingWorkstation>();
            recording = backend.get();
            return backend;
        });
        const Gint result = gopenws(wsId, "motion-test", GWSTYPE_HPGL);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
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

    void addSegment(Gint id)
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(id));
        ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_F(TestSegmentMotion, schedulesEachSegmentAsItsOwnRun)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(1));
    ASSERT_NO_FATAL_FAILURE(addSegment(2));

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((std::vector<std::size_t>{2, 2}), recording->runs);
}

TEST_F(TestSegmentMotion, preservesTheOrderOfOverlappingFillsAndTheirNeighbors)
{
    Gpoint first[]{{0.1f, 0.1f}, {0.7f, 0.1f}, {0.7f, 0.7f}};
    Gpoint second[]{{0.2f, 0.2f}, {0.8f, 0.2f}, {0.8f, 0.8f}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));
    ASSERT_EQ(GERROR_NONE, gfillarea(3, first));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(3));
    ASSERT_EQ(GERROR_NONE, gfillarea(3, second));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    recording->colors.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((std::vector<Gint>{1, 2, 3, 1}), recording->colors);
}

TEST_F(TestSegmentMotion, splitsRunsAtACurveStoredAsAPolyline)
{
    Gpoint arc[]{{0.15f, 0.25f}, {0.25f, 0.15f}, {0.35f, 0.25f}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, ggdp(3, arc, GGDP_ARC, nullptr));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((std::vector<std::size_t>{2, 2}), recording->runs);
}

TEST_F(TestSegmentMotion, skipsSchedulingOnAnUnsupportedBackend)
{
    recording->enabled = false;
    ASSERT_NO_FATAL_FAILURE(addSegment(1));

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_TRUE(recording->runs.empty());
}
}

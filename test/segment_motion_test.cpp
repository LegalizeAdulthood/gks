#include <TestGKSOpen.h>
#include <error.h>

#include <gks/workstation.h>


namespace
{
class MotionRecordingWorkstation : public gks::Workstation
{
public:
    bool enabled = true;
    std::vector<std::size_t> runs;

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
        gks::setWorkstationFactoryForTest([this](const Gconn *)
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

TEST_F(TestSegmentMotion, skipsSchedulingOnAnUnsupportedBackend)
{
    recording->enabled = false;
    ASSERT_NO_FATAL_FAILURE(addSegment(1));

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_TRUE(recording->runs.empty());
}
}

#include <TestGKSOpen.h>
#include <error.h>

#include <gks/gks.h>
#include <gks/workstation.h>

#include <memory>
#include <vector>

namespace
{
class SegmentIdWorkstation : public gks::Workstation
{
public:
    bool supportsResidentSegments() const override { return true; }
    gks::ResidentSegmentIdRange residentSegmentIdRange() const override { return {11, 12}; }

    bool beginResidentSegment(const Gsegattr &attributes) override
    {
        nativeIds.push_back(attributes.seg);
        return attributes.seg != rejectedId;
    }

    bool endResidentSegment() override { return true; }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] Gint type,
        Gint color, [[maybe_unused]] Gfloat width, [[maybe_unused]] const Glimit *clip) override
    {
        displayedColors.push_back(color);
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        displayedColors.clear();
        return true;
    }

    Gint rejectedId = 0;
    std::vector<Gint> nativeIds;
    std::vector<Gint> displayedColors;
};

class TestResidentSegmentIds : public TestGKSOpen
{
protected:
    static constexpr Gint workstationId = 17;
    SegmentIdWorkstation *backend = nullptr;
    bool opened = false;
    bool active = false;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<SegmentIdWorkstation> workstation =
                std::make_unique<SegmentIdWorkstation>();
            backend = workstation.get();
            return workstation;
        });
        ASSERT_EQ(GERROR_NONE, gopenws(workstationId, "recording", GWSTYPE_TEK4205));
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(workstationId));
        active = true;
    }

    void TearDown() override
    {
        gks::setWorkstationFactoryForTest({});
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(workstationId));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(workstationId));
        }
        TestGKSOpen::TearDown();
    }

    void addSegment(Gint name)
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(name));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_F(TestResidentSegmentIds, allocatesAboveTheReservedRangeForSparseNames)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(1000000));
    ASSERT_NO_FATAL_FAILURE(addSegment(7));

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{11, 12}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, preservesAnIdAcrossRenameAndReordering)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(9));
    ASSERT_NO_FATAL_FAILURE(addSegment(20));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    ASSERT_EQ(GERROR_NONE, grenameseg(9, 1000000));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(1000000, 0.75f));
    backend->nativeIds.clear();

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{12, 11}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, reachesCapacityWithoutWritingPartialDefinitions)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(2));
    ASSERT_NO_FATAL_FAILURE(addSegment(3));
    ASSERT_NO_FATAL_FAILURE(addSegment(4));

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(backend->nativeIds.empty());
}

TEST_F(TestResidentSegmentIds, reusesTheIdOfADeletedSegment)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(5));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    ASSERT_EQ(GERROR_NONE, gdelseg(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(6));
    backend->nativeIds.clear();

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{12, 11}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, rebuildsTheWholePictureWhenAResidentDefinitionIsRejected)
{
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));
    ASSERT_NO_FATAL_FAILURE(addSegment(8));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(9));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(8, 0.75f));
    backend->rejectedId = 12;

    const Gint status = gupdatews(workstationId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{2, 4, 3}), backend->displayedColors);
}

TEST_F(TestResidentSegmentIds, releasesAllIdsOnClear)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(5));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    ASSERT_EQ(GERROR_NONE, gclearws(workstationId, GALWAYS));
    ASSERT_NO_FATAL_FAILURE(addSegment(6));
    backend->nativeIds.clear();

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{11}), backend->nativeIds);
}
}

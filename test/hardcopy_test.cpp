#include <TestGKSOpen.h>
#include <error.h>

#include <gks/hardcopy.h>
#include <gks/workstation.h>

#include <algorithm>
#include <string>
#include <vector>

namespace
{
class HardcopyRecorder : public gks::Workstation, public gks::PhysicalHardcopy
{
public:
    GError validateHardcopy([[maybe_unused]] const Ghardcopy &request) const override
    {
        return supported ? GERROR_NONE : GERROR_ESCAPE_NOT_SUPPORTED;
    }

    bool update() override
    {
        events.push_back("update");
        return true;
    }

    GError hardcopy(const Ghardcopy &request, Ghardcopyresult &result) override
    {
        events.push_back("copy");
        last = request;
        result.completion = GHC_COMPLETED;
        return GERROR_NONE;
    }

    bool supported = true;
    Ghardcopy last{};
    std::vector<std::string> events;
};

class TestPhysicalHardcopy : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<HardcopyRecorder> recorder = std::make_unique<HardcopyRecorder>();
            backend = recorder.get();
            return recorder;
        });
        const Gint status = gopenws(wsId, "hardcopy-recorder", GWSTYPE_TEK4105);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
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

    Gint copy(Ghardcopyresult *result = nullptr, Gint *size = nullptr)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        Gescout output{};
        output.extension = result;
        return gescape(GESC_DISPLAY_HARDCOPY, &input, result ? sizeof(*result) : 0,
            result ? &output : nullptr, size);
    }

    static constexpr Gint wsId = 17;
    HardcopyRecorder *backend = nullptr;
    Ghardcopy request{{2, 5}, {4, 3}, GHC_PRINTER, 2};
};

TEST_F(TestPhysicalHardcopy, flushesPendingOutputBeforeCopying)
{
    backend->events.clear();

    ASSERT_EQ(GERROR_NONE, copy());

    EXPECT_EQ((std::vector<std::string>{"update", "copy"}), backend->events);
}

TEST_F(TestPhysicalHardcopy, forwardsTheQualifiedRegion)
{
    ASSERT_EQ(GERROR_NONE, copy());

    EXPECT_EQ(2, backend->last.upperLeft.x);
    EXPECT_EQ(5, backend->last.upperLeft.y);
    EXPECT_EQ(4, backend->last.dimensions.x);
    EXPECT_EQ(3, backend->last.dimensions.y);
}

TEST_F(TestPhysicalHardcopy, returnsTheBackendCompletion)
{
    Ghardcopyresult result{};
    Gint size = 0;

    ASSERT_EQ(GERROR_NONE, copy(&result, &size));

    EXPECT_EQ(GHC_COMPLETED, result.completion);
    EXPECT_EQ(sizeof(result), size);
}

TEST_F(TestPhysicalHardcopy, rejectsAnOutOfBoundsRegionBeforeCopying)
{
    request.upperLeft.y = 1;
    backend->events.clear();

    const Gint status = copy();

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_TRUE(backend->events.empty());
}

TEST_F(TestPhysicalHardcopy, skipsOutputWhenTheDestinationIsUnsupported)
{
    backend->supported = false;
    backend->events.clear();

    const Gint status = copy();

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);
    EXPECT_TRUE(backend->events.empty());
}

TEST_F(TestPhysicalHardcopy, doesNotRepeatTheCopyOnSegmentRedraw)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, copy());
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    backend->events.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ(0, std::count(backend->events.begin(), backend->events.end(), "copy"));
}
}

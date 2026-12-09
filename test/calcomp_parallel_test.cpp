#include <calcomp_parallel.h>

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

namespace
{
class FakePort : public calcomp_sample::ParallelPort
{
public:
    explicit FakePort(std::vector<std::string> &events) : events(events) {}

    bool claim(const char *address) override
    {
        events.push_back(std::string("claim ") + address);
        return true;
    }

    bool dataForward() override
    {
        events.push_back("output direction");
        return !rejectOutputDirection;
    }

    bool write(unsigned char bits) override
    {
        events.push_back("write " + std::to_string(bits));
        return !(bits == 32 && rejectPenDown);
    }

    bool wait(std::chrono::microseconds time) override
    {
        events.push_back("wait " + std::to_string(time.count()));
        return true;
    }

    void release() override
    {
        events.push_back("release");
    }

    bool rejectOutputDirection = false;
    bool rejectPenDown = false;

private:
    std::vector<std::string> &events;
};

class TestCalcompParallel : public testing::Test
{
protected:
    std::vector<std::string> events;
    std::unique_ptr<FakePort> port = std::make_unique<FakePort>(events);
    const GcalcompDeviceV1 drum{564, 127, 300};
    static constexpr const char *address = "/dev/parport0";
};

TEST_F(TestCalcompParallel, initializesTheIdleLatchBeforeEnablingDataOutputs)
{
    const std::vector<std::string> expected{"claim /dev/parport0", "write 0", "output direction"};

    const std::unique_ptr<calcomp_sample::ParallelPlotter> plotter =
        calcomp_sample::ParallelPlotter::open(std::move(port), drum, address);

    ASSERT_TRUE(plotter);
    EXPECT_EQ(expected, events);
}

TEST_F(TestCalcompParallel, releasesThePortWhenSettingDirectionFails)
{
    port->rejectOutputDirection = true;

    const std::unique_ptr<calcomp_sample::ParallelPlotter> plotter =
        calcomp_sample::ParallelPlotter::open(std::move(port), drum, address);

    EXPECT_FALSE(plotter);
    EXPECT_EQ((std::vector<std::string>{"claim /dev/parport0", "write 0",
        "output direction", "write 0", "release"}), events);
}

TEST_F(TestCalcompParallel, pacesDiagonalPulsesAtTheAmsterdamLimit)
{
    std::unique_ptr<calcomp_sample::ParallelPlotter> plotter =
        calcomp_sample::ParallelPlotter::open(std::move(port), drum, address);
    ASSERT_TRUE(plotter);
    events.clear();
    const GcalcompCommand commands[]{GKS_CALCOMP_X_POS_Y_POS};
    uint32_t completed = 0;

    const int32_t status = plotter->submit(commands, 1, completed);

    ASSERT_EQ(GKS_CALCOMP_OK, status);
    EXPECT_EQ(1u, completed);
    EXPECT_EQ((std::vector<std::string>{"write 9", "wait 1000", "write 0", "wait 3000"}), events);
}

TEST_F(TestCalcompParallel, reportsOnlyTheConfirmedPrefixWhenAWriteFails)
{
    port->rejectPenDown = true;
    std::unique_ptr<calcomp_sample::ParallelPlotter> plotter =
        calcomp_sample::ParallelPlotter::open(std::move(port), drum, address);
    ASSERT_TRUE(plotter);
    events.clear();
    const GcalcompCommand commands[]{GKS_CALCOMP_X_POS, GKS_CALCOMP_PEN_DOWN, GKS_CALCOMP_X_NEG};
    uint32_t completed = 0;

    const int32_t status = plotter->submit(commands, 3, completed);

    EXPECT_EQ(GKS_CALCOMP_ERROR, status);
    EXPECT_EQ(1u, completed);
    EXPECT_EQ((std::vector<std::string>{"write 1", "wait 1000", "write 0", "wait 3000",
        "write 32", "write 0", "write 0", "release"}), events);
}

TEST_F(TestCalcompParallel, releasesIdleOutputsOnClose)
{
    std::unique_ptr<calcomp_sample::ParallelPlotter> plotter =
        calcomp_sample::ParallelPlotter::open(std::move(port), drum, address);
    ASSERT_TRUE(plotter);
    events.clear();

    plotter.reset();

    EXPECT_EQ((std::vector<std::string>{"write 0", "release"}), events);
}
}

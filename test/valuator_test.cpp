#include <TestGKSOpen.h>

#include <gks/dial_input.h>
#include <gks/request_input.h>
#include <gks/workstation.h>

#include <gtest/gtest.h>

#include <memory>
#include <vector>

namespace
{
class DialWorkstation : public gks::Workstation, public gks::RequestInput
{
public:
    explicit DialWorkstation(Gint valuators) : count(valuators) {}

    bool supportsInteractiveInput() const override { return true; }
    Gint valuatorCount(Gint profileCount) const override
    {
        return count == 0 ? profileCount : count;
    }
    gks::RequestInput *requestInput() override { return this; }
    GError changeMode([[maybe_unused]] GFunction function, [[maybe_unused]] Gint device,
        [[maybe_unused]] Gimode mode, [[maybe_unused]] Gesw echo) override
    {
        return GERROR_NONE;
    }
    bool begin([[maybe_unused]] const gks::InputPrompt &prompt) override { return true; }
    gks::InputEvent read() override { return {gks::InputEventKind::Break, {}}; }
    void end() override {}

private:
    Gint count;
};

class TestNumberedValuator : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    std::vector<Gint> opened;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        open(wsId, gks::dialCount);
    }

    void TearDown() override
    {
        gks::setWorkstationFactoryForTest({});
        for (Gint workstation : opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(workstation));
        }
        TestGKSOpen::TearDown();
    }

    void open(Gint workstation, Gint count)
    {
        gks::setWorkstationFactoryForTest([count]([[maybe_unused]] const Gconn *connection) {
            return std::make_unique<DialWorkstation>(count);
        });
        ASSERT_EQ(GERROR_NONE, gopenws(workstation, "dials", GWSTYPE_TEK4105));
        opened.push_back(workstation);
    }

    static Gdefval setup(Gfloat initial) { return {1, {0, 20, 0, 20}, initial, 0, 1}; }
};

TEST_F(TestNumberedValuator, keepsAdjacentInitialValuesIndependent)
{
    const Gdefval first = setup(0.25f);
    const Gdefval second = setup(0.75f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 1, &first));
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 2, &second));
    Gdefval actual{};

    const Gint error = ginqvalst(wsId, 1, &actual);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(first.value, actual.value);
}

TEST_F(TestNumberedValuator, reinitializesOnlyTheSelectedDevice)
{
    const Gdefval first = setup(0.25f);
    const Gdefval second = setup(0.75f);
    const Gdefval replacement = setup(0.5f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 1, &first));
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 2, &second));
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 1, &replacement));
    Gdefval actual{};

    const Gint error = ginqvalst(wsId, 2, &actual);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(second.value, actual.value);
}

TEST_F(TestNumberedValuator, samplesTheLastDevicesInitialValue)
{
    const Gdefval last = setup(0.75f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, gks::dialCount, &last));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, gks::dialCount, GSAMPLE, GNOECHO));
    Gfloat actual{};

    const Gint error = gsampleval(wsId, gks::dialCount, &actual);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(last.value, actual);
}

TEST_F(TestNumberedValuator, keepsModeAndEchoOnTheSelectedDevice)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GEVENT, GNOECHO));
    Gdefval actual{};

    const Gint error = ginqvalst(wsId, 2, &actual);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(GREQUEST, actual.mode);
    EXPECT_EQ(GECHO, actual.echo);
}

TEST_F(TestNumberedValuator, preservesTheDefaultCountOnAnOrdinaryWorkstation)
{
    constexpr Gint ordinary = wsId + 1;
    open(ordinary, 0);
    Gdefval actual{};

    const Gint error = ginqvalst(ordinary, 2, &actual);

    EXPECT_EQ(GERROR_INPUT_DEVICE_ID_NOT_PRESENT_ON_WS, error);
}

TEST_F(TestNumberedValuator, keepsTheSameDeviceIndependentAcrossWorkstations)
{
    constexpr Gint secondWs = wsId + 1;
    open(secondWs, gks::dialCount);
    const Gdefval first = setup(0.25f);
    const Gdefval second = setup(0.75f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 2, &first));
    ASSERT_EQ(GERROR_NONE, ginitval(secondWs, 2, &second));
    Gdefval actual{};

    const Gint error = ginqvalst(wsId, 2, &actual);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(first.value, actual.value);
}

class TestInvalidValuatorNumber : public TestNumberedValuator, public testing::WithParamInterface<Gint> {};

TEST_P(TestInvalidValuatorNumber, rejectsOutOfRangeDevices)
{
    Gdefval actual{};

    const Gint error = ginqvalst(wsId, GetParam(), &actual);

    EXPECT_EQ(GERROR_INPUT_DEVICE_ID_NOT_PRESENT_ON_WS, error);
}

INSTANTIATE_TEST_SUITE_P(OutsideTheBox, TestInvalidValuatorNumber, testing::Values(0, gks::dialCount + 1));
}

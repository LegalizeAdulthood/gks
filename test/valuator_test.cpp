#include <TestGKSOpen.h>

#include <gks/dial_input.h>
#include <gks/input_queue.h>
#include <gks/request_input.h>
#include <gks/workstation.h>
#include <gks/xinput_legacy_motion.h>

#include <gtest/gtest.h>

#include <array>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace
{
#if defined(GKS_WIN32)
constexpr Gwstype dialTestType = GWSTYPE_WIN32;
#elif defined(GKS_X11)
constexpr Gwstype dialTestType = GWSTYPE_X11;
#else
constexpr Gwstype dialTestType = GWSTYPE_TEK4105;
#endif

gks::InputEvent valuatorEvent(gks::InputEventKind kind, Gint device, Gfloat fraction = 0)
{
    gks::InputEvent event{kind, {}};
    event.target = GFN_REQUEST_VALUATOR;
    event.valuatorDevice = device;
    event.fraction = fraction;
    return event;
}

gks::InputEvent dialReport(gks::DialReport motions)
{
    gks::InputEvent event{gks::InputEventKind::DialMotion, {}};
    event.dials = std::move(motions);
    return event;
}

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
    bool begin(const gks::InputPrompt &prompt) override
    {
        promptedDevice = prompt.device;
        return canBegin;
    }
    gks::InputEvent read() override { return next(gks::InputEventKind::Break); }
    gks::InputEvent poll() override { return next(gks::InputEventKind::Idle); }
    void selectPollDevice(std::optional<GFunction> request, Gint device) override
    {
        polledDevice = request == GFN_REQUEST_VALUATOR ? device : 0;
    }
    void setDeviceEcho(GFunction request, Gint device, std::optional<gks::InputEcho> echo) override
    {
        if (request != GFN_REQUEST_VALUATOR)
        {
            return;
        }
        if (echo)
        {
            ++echoUpdates;
            echoes.insert_or_assign(device, std::move(*echo));
        }
        else
        {
            echoes.erase(device);
        }
    }
    void end() override {}

    std::deque<gks::InputEvent> events;
    std::map<Gint, gks::InputEcho> echoes;
    bool canBegin = true;
    unsigned echoUpdates = 0;
    Gint promptedDevice = 0;
    Gint polledDevice = 0;

private:
    gks::InputEvent next(gks::InputEventKind empty)
    {
        if (events.empty())
        {
            return {empty, {}};
        }
        gks::InputEvent event = std::move(events.front());
        events.pop_front();
        return event;
    }

    Gint count;
};

class TestNumberedValuator : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    std::vector<Gint> opened;
    DialWorkstation *backend = nullptr;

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
        gks::setWorkstationFactoryForTest([this, workstation, count]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<DialWorkstation> created = std::make_unique<DialWorkstation>(count);
            if (workstation == wsId)
            {
                backend = created.get();
            }
            return created;
        });
        ASSERT_EQ(GERROR_NONE, gopenws(workstation, "dials", dialTestType));
        opened.push_back(workstation);
    }

    static Gdefval setup(Gfloat initial) { return {1, {0, 20, 0, 20}, initial, 0, 1}; }
};

enum class ScriptedXInput { XI1, XI2 };

void PrintTo(ScriptedXInput protocol, std::ostream *output)
{
    *output << (protocol == ScriptedXInput::XI1 ? "XI1" : "XI2");
}

class TestScriptedXInputDial : public TestNumberedValuator,
    public testing::WithParamInterface<ScriptedXInput>
{
protected:
    gks::InputEvent scriptedMotion() const
    {
        const gks::DialBindings bindings{{12, {2}, 3, false}, {12, {4}, 5, false}};
        if (GetParam() == ScriptedXInput::XI1)
        {
            const int values[]{-32, 0, 64};
            return dialReport(gks::decodeXInputLegacyDials(bindings, 12, 2, 3, values));
        }
        const unsigned char mask = 0b00010100;
        const double values[]{-32, 64};
        return dialReport(gks::decodeXInputRawDials(bindings, 12, &mask, 1, values));
    }
};

TEST_P(TestScriptedXInputDial, updatesTheSelectedSampleMeasure)
{
    const Gdefval initial = setup(0.5f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 5, &initial));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 5, GSAMPLE, GNOECHO));
    backend->events.push_back(scriptedMotion());
    Gfloat value = 0;

    const Gint status = gsampleval(wsId, 5, &value);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.75f, value);
}

TEST_P(TestScriptedXInputDial, completesARequestWithTheSelectedMeasure)
{
    const Gdefval initial = setup(0.5f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 3, &initial));
    backend->events.push_back(scriptedMotion());
    backend->events.push_back({gks::InputEventKind::Trigger, {}});
    Gqval value{};

    const Gint status = greqval(wsId, 3, &value);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, value.status);
    EXPECT_FLOAT_EQ(0.375f, value.value);
}

TEST_P(TestScriptedXInputDial, preservesBothDeviceNumbersInTheEventQueue)
{
    const Gdefval initial = setup(0.5f);
    for (Gint device : {3, 5})
    {
        ASSERT_EQ(GERROR_NONE, ginitval(wsId, device, &initial));
        ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, device, GEVENT, GNOECHO));
    }
    backend->events.push_back(scriptedMotion());
    std::array<Gint, 2> reported{};

    for (Gint &device : reported)
    {
        Gevent event{};
        ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
        ASSERT_EQ(GVALUATOR, event.inputClass);
        device = event.device;
    }

    EXPECT_EQ((std::array<Gint, 2>{3, 5}), reported);
}

INSTANTIATE_TEST_SUITE_P(Protocols, TestScriptedXInputDial,
    testing::Values(ScriptedXInput::XI1, ScriptedXInput::XI2));

TEST_F(TestNumberedValuator, mapsAbsoluteDialPositionToTheConfiguredRange)
{
    const Gdefval limits{1, {0, 20, 0, 20}, -10, -20, 60};
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 4, &limits));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 4, GSAMPLE, GNOECHO));
    backend->events.push_back(dialReport({{4, 0.25, gks::DialMotionKind::NormalizedPosition}}));
    Gfloat actual{};

    const Gint error = gsampleval(wsId, 4, &actual);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(0, actual);
}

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

TEST_F(TestNumberedValuator, routesAReportForOneDeviceWhilePollingAnother)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GSAMPLE, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GSAMPLE, GNOECHO));
    backend->events.push_back(valuatorEvent(gks::InputEventKind::Valuator, 2, 0.75f));
    Gfloat first{};
    Gfloat second{};

    ASSERT_EQ(GERROR_NONE, gsampleval(wsId, 1, &first));
    ASSERT_EQ(GERROR_NONE, gsampleval(wsId, 2, &second));

    EXPECT_FLOAT_EQ(0.0f, first);
    EXPECT_FLOAT_EQ(0.75f, second);
}

TEST_F(TestNumberedValuator, selectsTheRequestedDeviceWhenPolling)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GSAMPLE, GNOECHO));
    Gfloat value{};

    const Gint error = gsampleval(wsId, 9, &value);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(9, backend->polledDevice);
}

TEST_F(TestNumberedValuator, identifiesTheDeviceInTheRequestPrompt)
{
    Gqval result{};

    const Gint error = greqval(wsId, 3, &result);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(3, backend->promptedDevice);
}

TEST_F(TestNumberedValuator, givesAnEventReportTheDevicesNumber)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GSAMPLE, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GEVENT, GNOECHO));
    backend->events.push_back(valuatorEvent(gks::InputEventKind::Valuator, 2, 0.75f));
    backend->events.push_back(valuatorEvent(gks::InputEventKind::Trigger, 2));
    Gevent event{};

    const Gint error = gawaitevent(0, &event);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(2, event.device);
}

#if defined(GKS_WIN32) || defined(GKS_X11)
TEST_F(TestNumberedValuator, removesOnlyTheSelectedEcho)
{
    Gdefval graphical = setup(0.25f);
    graphical.promptEchoType = 2;
    for (Gint device : {1, 2})
    {
        ASSERT_EQ(GERROR_NONE, ginitval(wsId, device, &graphical));
        ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, device, GSAMPLE, GECHO));
    }
    ASSERT_EQ(2u, backend->echoes.size());

    const Gint error = gsetvalmode(wsId, 1, GREQUEST, GNOECHO);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(1u, backend->echoes.size());
    EXPECT_EQ(1u, backend->echoes.count(2));
}
#endif

TEST_F(TestNumberedValuator, scalesRelativeCountsToTheConfiguredRange)
{
    Gdefval custom = setup(12);
    custom.low = 10;
    custom.high = 18;
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 2, &custom));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GSAMPLE, GNOECHO));
    backend->events.push_back(dialReport({{2, 64}}));
    Gfloat value{};

    const Gint error = gsampleval(wsId, 2, &value);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(14, value);
}

TEST_F(TestNumberedValuator, preservesSubFloatStepsUntilTheyChangeTheMeasure)
{
    const Gdefval initial = setup(0.5f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 2, &initial));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GSAMPLE, GNOECHO));
    for (int i = 0; i < 16; ++i)
    {
        backend->events.push_back(dialReport({{2, 0.000002}}));
    }
    Gfloat value{};

    const Gint error = gsampleval(wsId, 2, &value);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_GT(value, initial.value);
}

class TestDialLimit : public TestNumberedValuator, public testing::WithParamInterface<int> {};

TEST_P(TestDialLimit, reversesImmediatelyAfterAClampedTurn)
{
    const Gdefval initial = setup(0.5f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 2, &initial));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GSAMPLE, GNOECHO));
    backend->events.push_back(dialReport({{2, GetParam() * 1e12}}));
    backend->events.push_back(dialReport({{2, GetParam() * -1.0}}));
    Gfloat value{};

    const Gint error = gsampleval(wsId, 2, &value);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(GetParam() == 1 ? 255.0f / 256.0f : 1.0f / 256.0f, value);
}

INSTANTIATE_TEST_SUITE_P(BothDirections, TestDialLimit, testing::Values(-1, 1));

TEST_F(TestNumberedValuator, keepsTheMeasureWhenSampledWithoutFurtherMotion)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 3, GSAMPLE, GNOECHO));
    backend->events.push_back(dialReport({{3, 64}}));
    Gfloat first{};
    ASSERT_EQ(GERROR_NONE, gsampleval(wsId, 3, &first));
    Gfloat second{};

    const Gint error = gsampleval(wsId, 3, &second);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(first, second);
}

TEST_F(TestNumberedValuator, keepsAnotherDevicesMotionFromTheSameReport)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GSAMPLE, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GSAMPLE, GNOECHO));
    backend->events.push_back(dialReport({{1, 64}, {9, 128}}));
    Gfloat first{};
    ASSERT_EQ(GERROR_NONE, gsampleval(wsId, 1, &first));
    Gfloat last{};

    const Gint error = gsampleval(wsId, 9, &last);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(0.5f, last);
}

TEST_F(TestNumberedValuator, acceptsRelativeMotionFromTheKeyboard)
{
    const Gdefval initial = setup(0.25f);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 2, &initial));
    backend->events.push_back(dialReport({{2, 64}}));
    backend->events.push_back({gks::InputEventKind::Trigger, {}});
    Gqval result{};

    const Gint error = greqval(wsId, 2, &result);

    ASSERT_EQ(GERROR_NONE, error);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.value);
}

TEST_F(TestNumberedValuator, cancelsTheDialRequestOnBreak)
{
    backend->events.push_back(dialReport({{2, 64}}));
    backend->events.push_back({gks::InputEventKind::Break, {}});
    Gqval result{};

    const Gint error = greqval(wsId, 2, &result);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(GNONE, result.status);
}

TEST_F(TestNumberedValuator, servicesAContinuousDialDuringAnotherDialsRequest)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GSAMPLE, GNOECHO));
    backend->events.push_back(dialReport({{1, 128}, {2, 64}}));
    backend->events.push_back({gks::InputEventKind::Trigger, {}});
    Gqval requested{};
    ASSERT_EQ(GERROR_NONE, greqval(wsId, 2, &requested));
    Gfloat sampled{};

    const Gint error = gsampleval(wsId, 1, &sampled);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(0.5f, sampled);
}

TEST_F(TestNumberedValuator, keepsNumericEntryAvailableWithoutDialReports)
{
    for (Gchar digit : {'0', '.', '5'})
    {
        backend->events.push_back({gks::InputEventKind::Key, {}, digit});
    }
    backend->events.push_back({gks::InputEventKind::Trigger, {}});
    Gqval result{};

    const Gint error = greqval(wsId, 2, &result);

    ASSERT_EQ(GERROR_NONE, error);
    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.value);
}

TEST_F(TestNumberedValuator, doesNotEchoMotionWhenEchoIsDisabled)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GREQUEST, GNOECHO));
    backend->events.push_back(dialReport({{2, 64}}));
    backend->events.push_back({gks::InputEventKind::Trigger, {}});
    Gqval result{};

    const Gint error = greqval(wsId, 2, &result);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(0u, backend->echoUpdates);
}

TEST_F(TestNumberedValuator, removesTheEchoAfterFailingToBeginARequest)
{
    backend->canBegin = false;
    Gqval result{};

    const Gint error = greqval(wsId, 2, &result);

    ASSERT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, error);
    ASSERT_GT(backend->echoUpdates, 0u);
    EXPECT_TRUE(backend->echoes.empty());
}

TEST_F(TestNumberedValuator, groupsChangedDevicesFromOneReport)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GEVENT, GNOECHO));
    backend->events.push_back(dialReport({{2, 64}, {9, 128}}));
    Gevent first{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &first));
    ASSERT_EQ(2, first.device);
    Gsimultev more{};

    const Gint error = ginqmoreevents(&more);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(GMORE, more);
}

TEST_F(TestNumberedValuator, snapshotsTheFinalMeasureOncePerDevice)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GEVENT, GNOECHO));
    backend->events.push_back(dialReport({{2, 64}, {2, 64}}));
    backend->events.push_back(dialReport({{2, 32}}));
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    ASSERT_EQ(GVALUATOR, event.inputClass);
    Gfloat value{};

    const Gint error = ggetval(&value);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_FLOAT_EQ(0.5f, value);
}

TEST_F(TestNumberedValuator, preservesFIFOAcrossDistinctReports)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 3, GEVENT, GNOECHO));
    backend->events.push_back(dialReport({{3, 64}}));
    backend->events.push_back(dialReport({{2, 64}}));
    Gevent first{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &first));
    ASSERT_EQ(3, first.device);
    Gevent second{};

    const Gint error = gawaitevent(0, &second);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(2, second.device);
}

TEST_F(TestNumberedValuator, ignoresMotionThatLeavesTheMeasureAtItsLimit)
{
    const Gdefval upperLimit = setup(1);
    ASSERT_EQ(GERROR_NONE, ginitval(wsId, 2, &upperLimit));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GEVENT, GNOECHO));
    backend->events.push_back(dialReport({{2, 64}}));
    Gevent event{};

    const Gint error = gawaitevent(0, &event);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(GNCLASS, event.inputClass);
}

TEST_F(TestNumberedValuator, flushesOnlyTheSelectedDevicesReport)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GEVENT, GNOECHO));
    backend->events.push_back(dialReport({{2, 64}, {9, 128}}));
    ASSERT_EQ(GERROR_NONE, gflushevents(wsId, GVALUATOR, 2));
    Gevent event{};

    const Gint error = gawaitevent(0, &event);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(9, event.device);
}

TEST_F(TestNumberedValuator, rejectsAWholeGroupOnOverflow)
{
    for (Gint device : {1, 2, 3})
    {
        ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, device, GEVENT, GNOECHO));
    }
    for (std::size_t i = 0; i < gks::InputQueue::capacity - 1; ++i)
    {
        backend->events.push_back(dialReport({{1, 1}}));
    }
    backend->events.push_back(dialReport({{2, 32}, {3, 32}}));
    Gevent event{};

    const Gint error = gawaitevent(0, &event);

    ASSERT_EQ(GERROR_INPUT_QUEUE_OVERFLOW, error);
    EXPECT_EQ(1, event.device);
    for (std::size_t i = 1; i < gks::InputQueue::capacity - 1; ++i)
    {
        ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
        EXPECT_EQ(1, event.device);
    }
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    EXPECT_EQ(GNCLASS, event.inputClass);
}

TEST_F(TestNumberedValuator, preservesAQueuedSnapshotAfterChangingMode)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GEVENT, GNOECHO));
    backend->events.push_back(dialReport({{2, 64}, {9, 128}}));
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    ASSERT_EQ(2, event.device);
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GSAMPLE, GNOECHO));

    const Gint error = gawaitevent(0, &event);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(9, event.device);
}

TEST_F(TestNumberedValuator, discardsQueuedDialReportsForAClosedWorkstation)
{
    open(wsId + 1, gks::dialCount);
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 2, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 9, GEVENT, GNOECHO));
    backend->events.push_back(dialReport({{2, 64}, {9, 128}}));
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    ASSERT_EQ(2, event.device);
    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened.erase(opened.begin());

    const Gint error = gawaitevent(0, &event);

    ASSERT_EQ(GERROR_NONE, error);
    EXPECT_EQ(GNCLASS, event.inputClass);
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

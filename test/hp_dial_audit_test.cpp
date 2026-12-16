#include <TestGKSOpen.h>
#include <hp_test_stream.h>

#include <gks/hp2393a.h>
#include <gks/hp2397a.h>
#include <gks/request_input.h>

#include <memory>

namespace
{
class TestHpHilDialAudit : public TestGKSOpen, public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 17;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            stream->duplex = true;
            stream->replies = {"+00000,+00000,+00511,+00389,00002.,00002.\r", "1\r"};
            std::unique_ptr<gks::Workstation> workstation = GetParam() == GWSTYPE_HP2393A
                ? gks::openHp2393aWithSink(std::move(sink), {}, true)
                : gks::openHp2397aWithSink(std::move(sink), {}, true);
            input = workstation ? workstation->requestInput() : nullptr;
            return workstation;
        });
        const Gint status = gopenws(wsId, "hil:", GetParam());
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        opened = true;
        ASSERT_NE(nullptr, input);
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    Hp2393aStream *stream = nullptr;
    gks::RequestInput *input = nullptr;
    bool opened = false;
};

TEST_P(TestHpHilDialAudit, retainsOneValuatorWithAnAttachedPositioningDevice)
{
    ASSERT_NE(std::string::npos, stream->output.find("\x1b*s32^\x11\r"));
    Gdefval device{};

    const Gint status = ginqvalst(wsId, 2, &device);

    EXPECT_EQ(GERROR_INPUT_DEVICE_ID_NOT_PRESENT_ON_WS, status);
}

TEST_P(TestHpHilDialAudit, keepsValuatorRequestsOnTheKeyboardAfterAPositionReport)
{
    ASSERT_TRUE(input->begin({GECHO, {0, 511, 0, 389}}));
    stream->replies = {"+00105,+00040,128\r"};
    input->read();
    input->read();
    input->end();
    stream->output.clear();
    const gks::InputPrompt prompt{GNOECHO, {0, 511, 0, 389}, {}, GFN_REQUEST_VALUATOR};

    ASSERT_TRUE(input->begin(prompt));
    input->end();

    EXPECT_TRUE(stream->output.empty());
}

INSTANTIATE_TEST_SUITE_P(Models, TestHpHilDialAudit,
    testing::Values(GWSTYPE_HP2393A, GWSTYPE_HP2397A));
}

#include <gks/tek4116.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

namespace
{
class TestTek4116Transport : public testing::Test
{
protected:
    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        workstation = gks::openTek4116WithSink(std::move(sink));
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }
};

TEST_F(TestTek4116Transport, waitsForTheFullStatusReportAfterErasingTheTube)
{
    terminal->reads = {"%", " ", "", " 7?"};

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_TRUE(terminal->reads.empty());
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKC\x1b\x0c\x1bNT0\x1bNU0\x1b\x05"}),
        (terminal_test::TerminalBytes{terminal->output}));
}
}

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
        open({"2M! 0! 0"});
    }

    void open(std::deque<std::string> memoryReply)
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        terminal->reads = std::move(memoryReply);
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
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKC\x1b\x0c\x1b\x05"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

class TestTek4116Memory : public TestTek4116Transport
{
protected:
    void SetUp() override {}
};

TEST_F(TestTek4116Memory, enablesResidentSegmentsWhenTheTerminalHasMemory)
{
    ASSERT_NO_FATAL_FAILURE(open({"2", "M! ", "", "0! 0"}));

    const bool supported = workstation->supportsResidentSegments();

    EXPECT_TRUE(supported);
}

TEST_F(TestTek4116Memory, fallsBackWhenNoContiguousSegmentMemoryIsAvailable)
{
    ASSERT_NO_FATAL_FAILURE(open({"2M! 0  0"}));

    const bool supported = workstation->supportsResidentSegments();

    EXPECT_FALSE(supported);
}

TEST_F(TestTek4116Memory, fallsBackWhenTheMemoryReportIsMalformed)
{
    ASSERT_NO_FATAL_FAILURE(open({"XX! 0! 0"}));

    const bool supported = workstation->supportsResidentSegments();

    EXPECT_FALSE(supported);
}
}

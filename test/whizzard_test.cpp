#include <gks/whizzard_wire.h>

#include <gtest/gtest.h>

namespace
{
using namespace gks::whizzard;

TEST(TestWhizzardWire, framesACommandWithGraphicsAndTerminalControls)
{
    std::string output;

    appendCommand(output, "ABC");

    EXPECT_EQ("\x1d" "ABC\x1f", output);
}

TEST(TestWhizzardWire, encodesTheAllOnesGroupWithoutSendingDelete)
{
    const char encoded = encodeGroup(0x3f);

    EXPECT_EQ('?', encoded);
}

TEST(TestWhizzardWire, packsCoordinatesHighGroupFirst)
{
    std::string payload;

    appendCoordinate(payload, 0xfc1);

    EXPECT_EQ("?A", payload);
}

TEST(TestWhizzardWire, packsAWordWithReservedBitsClear)
{
    std::string payload;

    appendWord(payload, 0xf03f);

    EXPECT_EQ("O@?", payload);
}

TEST(TestWhizzardWire, preservesSevenBitTextAndEndsItWithGs)
{
    std::string payload;

    appendGraphicsString(payload, "Az?");

    EXPECT_EQ("Az?\x1d", payload);
}

class TestWhizzardReplies : public testing::TestWithParam<std::pair<ReplyTerminator, std::string>>
{
};

TEST_P(TestWhizzardReplies, decodesTheConfiguredTerminator)
{
    std::string input = "ABC" + GetParam().second + "DEF";
    std::string payload;

    const ReplyState state = takeReply(input, GetParam().first, payload);

    ASSERT_EQ(ReplyState::Ready, state);
    EXPECT_EQ("ABC", payload);
    EXPECT_EQ("DEF", input);
}

INSTANTIATE_TEST_SUITE_P(Terminators, TestWhizzardReplies, testing::Values(
    std::pair<ReplyTerminator, std::string>{ReplyTerminator::Cr, "\r"},
    std::pair<ReplyTerminator, std::string>{ReplyTerminator::CrLf, "\r\n"},
    std::pair<ReplyTerminator, std::string>{ReplyTerminator::CrEot, "\r\x04"},
    std::pair<ReplyTerminator, std::string>{ReplyTerminator::CrEtx, "\r\x03"}));

TEST(TestWhizzardWire, waitsForTheSecondByteOfAFragmentedTerminator)
{
    std::string input = "ABC\r";
    std::string payload;

    const ReplyState state = takeReply(input, ReplyTerminator::CrLf, payload);

    EXPECT_EQ(ReplyState::Incomplete, state);
    EXPECT_EQ("ABC\r", input);
}

TEST(TestWhizzardWire, rejectsAReplyWithAnUnexpectedTerminator)
{
    std::string input = "ABC\r\x04";
    std::string payload;

    const ReplyState state = takeReply(input, ReplyTerminator::CrLf, payload);

    EXPECT_EQ(ReplyState::Invalid, state);
}
}

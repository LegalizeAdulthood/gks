#include <gks/character_terminal.h>
#include <gks/hp2393a.h>

#include <TestGKSOpen.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <deque>

namespace
{
struct Hp2393aStream : gks::TerminalByteSink
{
    std::string output;

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        output.append(bytes);
        return {bytes.size(), false};
    }
};

class TestHp2393a : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openHp2393aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestHp2393a, opensInNativeGraphics)
{
    EXPECT_EQ("\x1b*dC", stream->output);
}

TEST_F(TestHp2393a, closesGraphicsDisplay)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x1b*dD", stream->output);
}

class TestHp2393aType : public TestGKSOpen {};

TEST_F(TestHp2393aType, registersAnOutputInputWorkstation)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_HP2393A, &category);

    ASSERT_EQ(0, status);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestHp2393aType, advertisesTheDefaultRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_HP2393A, &size);

    ASSERT_EQ(0, status);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(390, size.raster.y);
}

TEST_F(TestHp2393aType, advertisesMonochromeColor)
{
    Gint length = 0;
    Gcofac facilities{};

    const Gint status = ginqcolorfacil(GWSTYPE_HP2393A, 0, &length, &facilities);

    ASSERT_EQ(0, status);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
}
}

namespace
{
using gks::hp2393a::StatusFormat;

struct StatusCase
{
    std::string_view terminator;
    std::string_view ending;
};

class TestHp2393aStatusFrame : public testing::TestWithParam<StatusCase> {};

TEST_P(TestHp2393aStatusFrame, consumesOneConfiguredFrame)
{
    const StatusCase framing = GetParam();
    std::string bytes = std::string("+00000,+00000,065").append(framing.ending);
    bytes.append("next reply");
    const StatusFormat format{framing.terminator, true};

    const std::optional<std::string> reply = gks::hp2393a::takeStatus(bytes, format);

    ASSERT_TRUE(reply);
    EXPECT_EQ("+00000,+00000,065", *reply);
    EXPECT_EQ("next reply", bytes);
}

INSTANTIATE_TEST_SUITE_P(Terminators, TestHp2393aStatusFrame, testing::Values(
    StatusCase{"\r", "\r"}, StatusCase{"\r\n", "\r\n"}, StatusCase{"\x1e", "\x1e"}));

TEST(TestHp2393aStatus, waitsForTheSecondByteOfTheTerminator)
{
    std::string bytes = "+00000,+00000,065\r";

    const std::optional<std::string> reply = gks::hp2393a::takeStatus(bytes, {"\r\n", true});

    EXPECT_FALSE(reply);
    EXPECT_EQ("+00000,+00000,065\r", bytes);
}

class TestHp2393aHandshake : public testing::TestWithParam<bool> {};

TEST_P(TestHp2393aHandshake, sendsDc1OnlyWhenConfigured)
{
    std::string output;

    gks::hp2393a::appendStatusRequest(4, {"\r", GetParam()}, output);

    EXPECT_EQ(GetParam() ? "\x1b*s4^\x11" : "\x1b*s4^", output);
}

INSTANTIATE_TEST_SUITE_P(Settings, TestHp2393aHandshake, testing::Bool());

TEST(TestHp2393aStatus, releasesTerminalEchoWithoutEchoingReportData)
{
    std::string output;

    gks::hp2393a::releaseStatusEcho(output);

    EXPECT_EQ("\r", output);
}

TEST(TestHp2393aStatus, decodesTheKeyboardExample)
{
    const std::string_view reply = "+00000,+00000,065";

    const std::optional<gks::hp2393a::CursorStatus> cursor =
        gks::hp2393a::decodeCursorStatus(reply, true);

    ASSERT_TRUE(cursor);
    EXPECT_EQ(0, cursor->position.x);
    EXPECT_EQ(0, cursor->position.y);
    EXPECT_EQ('A', cursor->key);
}

TEST(TestHp2393aStatus, rejectsCoordinatesWithoutTheDocumentedWidth)
{
    const std::string_view reply = "+0,+00000,065";

    const std::optional<gks::hp2393a::CursorStatus> cursor =
        gks::hp2393a::decodeCursorStatus(reply, true);

    EXPECT_FALSE(cursor);
}
}

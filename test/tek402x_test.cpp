#include <terminal_capture.h>
#include <gks/gks.h>

namespace
{
class TestTek4025 : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4025() : TestTerminalCapture(GWSTYPE_TEK4025) {}
};

TEST_F(TestTek4025, opensGraphicsWorkspaceAndMonitor)
{
    const terminal_test::TerminalBytes expected{"!WOR 16\r!MON H K\r!GRA 1,16,1,80\r!SHR N\r"};

    const terminal_test::TerminalBytes output = readOutput();

    EXPECT_EQ(expected, output);
}

TEST_F(TestTek4025, inquiresGraphicsWorkspaceSize)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4025, &size));

    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(224, size.raster.y);
}

TEST_F(TestTek4025, erasesGraphicsWithoutErasingMonitor)
{
    const terminal_test::TerminalBytes before = readOutput();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    EXPECT_EQ((terminal_test::TerminalBytes{before.bytes + "!ERA G\r"}), readOutput());
}

TEST_F(TestTek4025, closesWithoutResizingWorkspace)
{
    const terminal_test::TerminalBytes before = readOutput();

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));

    EXPECT_EQ((terminal_test::TerminalBytes{before.bytes + "!MON H K\r"}), readOutput());
}

TEST_F(TestGKSOpen, rejectsUnsupportedTek4025GraphicsOption)
{
    constexpr Gint workId = 17;

    const Gint status = gopenws(workId, "memory=22:invalid-tek4025.bin", GWSTYPE_TEK4025);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
}

#include <terminal_capture.h>

#include <gks/gks.h>

namespace
{
class TestVt125ExternalColor : public terminal_test::TestTerminalCapture
{
public:
    TestVt125ExternalColor() : TestTerminalCapture(GWSTYPE_VT125_COLOR) {}

protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

TEST_F(TestVt125ExternalColor, reportsFourExternalColorEntries)
{
    Gcofac facilities{};
    Gint count{};

    const Gint status = ginqcolorfacil(GWSTYPE_VT125_COLOR, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GCOLOR, facilities.coavail);
    EXPECT_EQ(4, facilities.colors);
}

TEST_F(TestVt125ExternalColor, mapsColorWithoutChangingTheMonochromeIntensity)
{
    Gcobundl requested{0.54f, 0.20f, 0.01f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bP1pS(M2(AH150L33S100))\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestVt125ExternalColor, reportsTwoBitRgbRealization)
{
    Gcobundl requested{0.54f, 0.20f, 0.01f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    Gcobundl realized{};

    const Gint status = ginqcolorrepvalue(wsId, 2, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(2.0f / 3, realized.red);
    EXPECT_FLOAT_EQ(1.0f / 3, realized.green);
    EXPECT_FLOAT_EQ(0, realized.blue);
}

TEST_F(TestVt125ExternalColor, keepsTheStoredPixelIndexAfterAColorChange)
{
    Grect rectangle{{0.25f, 0.5f}, {0.5f, 0.25f}};
    Gidim dimensions{1, 1};
    Gint color = 2;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint position{0.375f, 0.375f};
    Gcobundl requested{0, 1, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Gint readback{};

    const Gint status = ginqpixel(wsId, &position, &readback);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(color, readback);
}
}

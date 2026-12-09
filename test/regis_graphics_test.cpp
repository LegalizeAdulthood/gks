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

class RegisGraphicsCapture : public terminal_test::TestTerminalCapture
{
protected:
    explicit RegisGraphicsCapture(Gwstype type = GWSTYPE_VT125, bool preserve = false)
        : TestTerminalCapture(type, preserve) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

class TestVt125Glyph : public RegisGraphicsCapture
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(RegisGraphicsCapture::SetUp());
        Gtxfp font{10, GP_STRING};
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    }

    void label(const char *value)
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, value));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    Gpoint anchor{0.25f, 0.25f};
};

TEST_F(TestVt125Glyph, loadsACellOnlyOnceWhenTheDigitRepeats)
{
    ASSERT_NO_FATAL_FAILURE(label("22"));

    const std::string bytes = readOutput().bytes;
    const std::string definition = "L(A3\"GKSNum\")\"2\"";
    const std::size_t offset = bytes.find(definition);
    ASSERT_NE(std::string::npos, offset);
    EXPECT_EQ(std::string::npos, bytes.find(definition, offset + 1));
    EXPECT_NE(std::string::npos, bytes.find(";T(A3)", offset));
}

TEST_F(TestVt125Glyph, reportsTheSameCellAdvanceAsNativeText)
{
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "22", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.43f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.43f, extent.corner_3.x);
}

class TestVt125GlyphPreserve : public RegisGraphicsCapture
{
public:
    TestVt125GlyphPreserve() : RegisGraphicsCapture(GWSTYPE_VT125, true) {}
};

TEST_F(TestVt125GlyphPreserve, leavesTheTerminalAlphabetUnmodified)
{
    Gtxfp font{10, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "22"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::string::npos, readOutput().bytes.find("L(A3"));
}

class RegisStippleCapture : public RegisGraphicsCapture
{
protected:
    explicit RegisStippleCapture(Gwstype type = GWSTYPE_VT125) : RegisGraphicsCapture(type) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(RegisGraphicsCapture::SetUp());
        Gint indices[]{1, 0, 1, 0, 1, 0, 1, 0};
        const Gptbundl tile{{8, 1}, indices};
        Gpoint reference{0.01f, 0};
        Gpoint size{0.08f, 0.08f};
        ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, numOf(indices), &tile));
        ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
        ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(1));
    }

    Gpoint points[4]{{0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}, {0.25f, 0.5f}};
};

class TestVt125Stipple : public RegisStippleCapture {};

TEST_F(TestVt125Stipple, loadsTheStippleWithTheRequestedHorizontalPhase)
{
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("L(A3\"GKSNum\")\"~\"55,55,55,55,55,55,55,55,00,00;"));
    EXPECT_NE(std::string::npos, bytes.find("V(W(R,S\"~\"[,428]))"));
}

TEST_F(TestVt125Stipple, preservesTheClippedSpanFallback)
{
    Glimit clip{0.3f, 0.7f, 0.3f, 0.7f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::string::npos, readOutput().bytes.find("L(A3"));
}
}

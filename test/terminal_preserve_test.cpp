#include <gks/tek4105.h>
#include <gks/tek4107.h>
#include <gks/tek_coordinates.h>

#include <terminal_capture.h>

#include <algorithm>
#include <cmath>

namespace
{
struct ColorProfile
{
    Gwstype type;
    Gipoint raster;
};

class TestTekColorPreserve : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<ColorProfile>
{
protected:
    TestTekColorPreserve() : TestTerminalCapture(GetParam().type, true) {}
};

INSTANTIATE_TEST_SUITE_P(Tek410x, TestTekColorPreserve, testing::Values(
    ColorProfile{GWSTYPE_TEK4105, {gks::tek4105Width, gks::tek4105Height}},
    ColorProfile{GWSTYPE_TEK4107, {gks::tek4107Width, gks::tek4107Height}}));

TEST_P(TestTekColorPreserve, entersTekModeWithoutResettingThePicture)
{
    const terminal_test::TerminalBytes startup = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b%!0"}), startup);
}

TEST_P(TestTekColorPreserve, addressesTheFirstVectorAtTheProfileScale)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    const Gipoint raster = GetParam().raster;
    const Gint coordinate = static_cast<Gint>(std::lround(0.25 * (std::min(raster.x, raster.y) - 1)));
    std::string move = "\x1bLF";
    gks::appendTekCoordinate(coordinate, coordinate, true, false, move);
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(move));
}
}

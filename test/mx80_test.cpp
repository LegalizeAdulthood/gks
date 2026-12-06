#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/mx80.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <filesystem>
#include <string>

namespace
{
class TestMx80 : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        path = std::string(test->test_suite_name()) + "-" + test->name() + ".bin";
        std::replace(path.begin(), path.end(), '/', '-');
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);

        TestGKSOpen::TearDown();
    }

    Gint open(const std::string &prefix = {})
    {
        const std::string connection = prefix + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_MX80);
        opened = status == GERROR_NONE;
        return status;
    }

    static constexpr Gint wsId = 17;
    std::string path;
    bool opened = false;
};

TEST_F(TestMx80, registersAsOutputOnly)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_MX80, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestMx80, inquiresTheDefaultPrintableArea)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_MX80, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.2032f, size.device.x);
    EXPECT_FLOAT_EQ(0.2794f, size.device.y);
    EXPECT_EQ(480, size.raster.x);
    EXPECT_EQ(792, size.raster.y);
}

struct DensityCase
{
    const char *name;
    const char *prefix;
    gks::Mx80Density density;
    Gint columns;
    Gint horizontalDpi;
};

class TestMx80Density : public TestMx80, public testing::WithParamInterface<DensityCase>
{
};

TEST_P(TestMx80Density, selectsTheDensityFromTheConnection)
{
    const DensityCase &profile = GetParam();
    const std::string connection = std::string(profile.prefix) + path;

    const std::optional<gks::Mx80Connection> parsed = gks::parseMx80Connection(connection);

    ASSERT_TRUE(parsed);
    EXPECT_EQ(profile.density, parsed->density);
    EXPECT_EQ(path, parsed->transport);
}

TEST_P(TestMx80Density, opensThePrinterCapture)
{
    const Gint status = open(GetParam().prefix);

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_P(TestMx80Density, describesTheNativeDotGrid)
{
    const gks::Mx80Profile profile = gks::mx80Profile(GetParam().density);

    EXPECT_EQ(GetParam().columns, profile.dots.x);
    EXPECT_EQ(792, profile.dots.y);
    EXPECT_EQ(GetParam().horizontalDpi, profile.horizontalDpi);
    EXPECT_EQ(72, profile.verticalDpi);
}

INSTANTIATE_TEST_SUITE_P(TypeII, TestMx80Density, testing::Values(
    DensityCase{"Default", "", gks::Mx80Density::Normal, 480, 60},
    DensityCase{"Normal", "density=normal:", gks::Mx80Density::Normal, 480, 60},
    DensityCase{"Double", "density=double:", gks::Mx80Density::Double, 960, 120}),
    [](const testing::TestParamInfo<DensityCase> &info) { return info.param.name; });

TEST_F(TestMx80, rejectsAnUnsupportedDensity)
{
    const Gint status = open("density=quad:");

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

TEST_F(TestMx80, rejectsAMissingTransport)
{
    const std::optional<gks::Mx80Connection> parsed = gks::parseMx80Connection("density=double:");

    EXPECT_FALSE(parsed);
}
}

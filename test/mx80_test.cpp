#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/mx80.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <filesystem>
#include <ostream>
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

struct BandCase
{
    const char *name;
    gks::Mx80Density density;
    Gint columns;
    char command;
    unsigned low;
    unsigned high;
};

constexpr BandCase normalBand{"Normal", gks::Mx80Density::Normal, 480, 'K', 0xe0, 0x01};
constexpr BandCase doubleBand{"Double", gks::Mx80Density::Double, 960, 'L', 0xc0, 0x03};

void PrintTo(const BandCase &profile, std::ostream *output)
{
    *output << profile.name << " density, " << profile.columns << " columns";
}

class TestMx80Band : public testing::TestWithParam<BandCase>
{
protected:
    static unsigned byte(const std::string &stream, std::size_t index)
    {
        return static_cast<unsigned char>(stream.at(index));
    }
};

TEST_P(TestMx80Band, encodesTheMaximumWidthInLittleEndianOrder)
{
    const BandCase &profile = GetParam();
    const std::string ink(profile.columns, '\1');

    const std::optional<std::string> band = gks::encodeMx80Band(profile.density,
        profile.columns, 1, ink);

    ASSERT_TRUE(band);
    ASSERT_EQ(static_cast<std::size_t>(profile.columns) + 4, band->size());
    EXPECT_EQ(0x1bu, byte(*band, 0));
    EXPECT_EQ(profile.command, (*band)[1]);
    EXPECT_EQ(profile.low, byte(*band, 2));
    EXPECT_EQ(profile.high, byte(*band, 3));
    EXPECT_EQ(0x80u, byte(*band, band->size() - 1));
}

TEST_P(TestMx80Band, rejectsABandPastTheDensityLimit)
{
    const BandCase &profile = GetParam();
    const std::string ink(profile.columns + 1, '\1');

    const std::optional<std::string> band = gks::encodeMx80Band(profile.density,
        profile.columns + 1, 1, ink);

    EXPECT_FALSE(band);
}

TEST_P(TestMx80Band, packsAnAsymmetricPartialBandFromTheTop)
{
    const BandCase &profile = GetParam();
    const std::string ink{"\0\0\1"
                          "\1\0\0"
                          "\0\1\0"
                          "\1\0\1"
                          "\0\0\0", 15};

    const std::optional<std::string> band = gks::encodeMx80Band(profile.density, 3, 5, ink);

    ASSERT_TRUE(band);
    EXPECT_EQ(0x50u, byte(*band, 4));
    EXPECT_EQ(0x20u, byte(*band, 5));
    EXPECT_EQ(0x90u, byte(*band, 6));
}

INSTANTIATE_TEST_SUITE_P(BitImage, TestMx80Band, testing::Values(
    normalBand, doubleBand),
    [](const testing::TestParamInfo<BandCase> &info) { return info.param.name; });

TEST(TestMx80BandValidation, rejectsAnIncompleteRaster)
{
    const std::optional<std::string> band = gks::encodeMx80Band(gks::Mx80Density::Normal, 2, 2, "ijk");

    EXPECT_FALSE(band);
}

TEST(TestMx80Page, selectsEightDotLineSpacing)
{
    const std::string ink(1, '\1');

    const std::optional<std::string> page = gks::encodeMx80Page(gks::Mx80Density::Normal, {1, 1}, ink);

    ASSERT_TRUE(page);
    EXPECT_EQ(std::string("\x1b" "A\x08\r"), page->substr(0, 4));
}

TEST(TestMx80Page, advancesThroughABlankBandToTheShortFinalBand)
{
    std::string ink(17, '\0');
    ink.front() = '\1';
    ink.back() = '\1';
    constexpr char expected[] = "\x1b" "A\x08\r"
        "\x1b" "K\x01\x00\x80\r\n"
        "\x1b" "K\x01\x00\x00\r\n"
        "\x1b" "K\x01\x00\x80\r\f";

    const std::optional<std::string> page = gks::encodeMx80Page(gks::Mx80Density::Normal, {1, 17}, ink);

    ASSERT_TRUE(page);
    ASSERT_EQ(sizeof(expected) - 1, page->size());
    for (std::size_t index = 0; index < page->size(); ++index)
    {
        EXPECT_EQ(static_cast<unsigned char>(expected[index]), static_cast<unsigned char>((*page)[index]))
            << "Byte " << index << " in the three-band page";
    }
}

TEST(TestMx80Page, rejectsAPagePastTheFormLimit)
{
    const std::string ink(793, '\1');

    const std::optional<std::string> page = gks::encodeMx80Page(gks::Mx80Density::Normal, {1, 793}, ink);

    EXPECT_FALSE(page);
}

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

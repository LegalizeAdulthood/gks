#include <TestGKSOpen.h>
#include <error.h>

#include <gks/gks.h>

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <ostream>
#include <string>

namespace
{
struct TerminalBytes
{
    std::string bytes;
};

bool operator==(const TerminalBytes &left, const TerminalBytes &right)
{
    return left.bytes == right.bytes;
}

void PrintTo(const TerminalBytes &value, std::ostream *output)
{
    *output << std::hex << std::setfill('0');
    for (unsigned char byte : value.bytes)
    {
        *output << " " << std::setw(2) << static_cast<unsigned int>(byte);
    }
}

class TestTek4014 : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    std::string path;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        path = std::string("tek4014-")
            + testing::UnitTest::GetInstance()->current_test_info()->name() + ".tek";
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_TEK4014));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);

        TestGKSOpen::TearDown();
    }

    TerminalBytes readOutput() const
    {
        std::ifstream input(path, std::ios::binary);
        EXPECT_TRUE(input.is_open());
        return {{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
    }
};

TEST_F(TestTek4014, opensInAlphaMode)
{
    const TerminalBytes output = readOutput();

    EXPECT_EQ((TerminalBytes{"\x1f"}), output);
}

TEST_F(TestTek4014, updateFlushesBaselineVector)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ((TerminalBytes{"\x1f"}), readOutput());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x20\x60\x20\x40\x38\x6b\x38\x4b"}), readOutput());
}

TEST_F(TestTek4014, clipsLineToWorkstationWindowBeforeMapping)
{
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    Gpoint points[]{{0.0f, 0.25f}, {0.5f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x2c\x66\x20\x40\x38\x6b\x2c\x46"}),
        readOutput());
}

TEST_F(TestTek4014, clearsPage)
{
    const Gint status = gclearws(wsId, GALWAYS);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1b\x0c"}), readOutput());
}

TEST_F(TestTek4014, closeRestoresAlphaMode)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1f"}), readOutput());
}

TEST_F(TestTek4014, reportsMonochromeFacilities)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4014, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
    EXPECT_EQ(2, count);
}
} // namespace

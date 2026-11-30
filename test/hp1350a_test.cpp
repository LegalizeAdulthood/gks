#include <gks/character_terminal.h>
#include <gks/hp1350a.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>
#include <string>

namespace
{
class TestHp1350a : public TestGKSOpen
{
protected:
    void openDisplay()
    {
        const Gint result = gopenws(wsId, path.c_str(), GWSTYPE_HP1350A);
        opened = result == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, result);
    }

    void closeDisplay()
    {
        ASSERT_EQ(GERROR_NONE, gclosews(wsId));
        opened = false;
    }

    void TearDown() override
    {
        if (opened)
        {
            closeDisplay();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 42;
    const std::string path = std::string("hp1350a-")
        + testing::UnitTest::GetInstance()->current_test_info()->name() + ".dat";
    bool opened = false;
};

TEST_F(TestHp1350a, isOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_HP1350A, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestHp1350a, isVector)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_HP1350A, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestHp1350a, hasNoInputDevices)
{
    Gnumdev input{};

    const Gint result = ginqnumavailinput(GWSTYPE_HP1350A, &input);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_F(TestHp1350a, usesAsymmetricDeviceLimits)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay());
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_EQ(0, transform.current.v.xmin);
    EXPECT_EQ(1022, transform.current.v.xmax);
    EXPECT_EQ(0, transform.current.v.ymin);
    EXPECT_EQ(1023, transform.current.v.ymax);
}

TEST_F(TestHp1350a, opensAndClosesABinaryCapture)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay());

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    EXPECT_TRUE(std::ifstream(path, std::ios::binary).is_open());
}
constexpr std::string_view startup = "\x03\x14:EM:EN:EX:SN:SX:UM:";

TEST_F(TestHp1350a, writesTheDocumentedStartup)
{
    ASSERT_NO_FATAL_FAILURE(openDisplay());

    ASSERT_NO_FATAL_FAILURE(closeDisplay());

    std::ifstream file(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>()};
    EXPECT_EQ(startup, bytes);
}

class Hp1350aSink : public gks::TerminalByteSink
{
public:
    explicit Hp1350aSink(std::string &output) : output(output) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (fail)
        {
            return {0, true};
        }
        output.append(bytes);
        return {bytes.size(), false};
    }

    bool fail = false;

private:
    std::string &output;
};

TEST(TestHp1350aStream, rejectsAConnectionWhenStartupFails)
{
    std::string bytes;
    std::unique_ptr<Hp1350aSink> sink = std::make_unique<Hp1350aSink>(bytes);
    sink->fail = true;

    const std::unique_ptr<gks::Workstation> display = gks::openHp1350aWithSink(std::move(sink));

    EXPECT_FALSE(display);
}
class TestHp1350aVectors : public testing::Test
{
protected:
    void SetUp() override
    {
        display = gks::openHp1350aWithSink(std::make_unique<Hp1350aSink>(bytes));
        ASSERT_TRUE(display);
        bytes.clear();
    }

    void path(const std::vector<Gpoint> &points, const Glimit *clip = nullptr)
    {
        display->polyline(points, coordinates, GLN_SOLID, 1, 1, clip);
    }

    const Gtran coordinates{{0, 1022, 0, 1023}, {0, 1022, 0, 1023}};
    std::string bytes;
    std::unique_ptr<gks::Workstation> display;
};

TEST_F(TestHp1350aVectors, batchesConnectedEndpoints)
{
    path({{0, 0}, {500, 500}, {1000, 0}, {0, 0}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA0,0;:PE1,:PA500,500;1000,0;0,0;:", bytes);
}

TEST_F(TestHp1350aVectors, clipsToInclusiveHardwareLimits)
{
    path({{-1, 1023}, {1024, 1023}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA0,1023;:PE1,:PA1022,1023;:", bytes);
}

TEST_F(TestHp1350aVectors, clipsToThePrimitiveRectangle)
{
    const Glimit clip{4, 11, 6, 14};
    path({{0, 10}, {20, 10}}, &clip);

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA4,10;:PE1,:PA11,10;:", bytes);
}

TEST_F(TestHp1350aVectors, movesBetweenUnconnectedRunsWithTheBeamOff)
{
    path({{0, 0}, {10, 10}});
    path({{20, 20}, {30, 30}});

    ASSERT_TRUE(display->update());

    EXPECT_EQ("PE0,:PA0,0;:PE1,:PA10,10;:PE0,:PA20,20;:PE1,:PA30,30;:", bytes);
}
} // namespace

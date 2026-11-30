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
} // namespace

#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace
{
class TestEps : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_EPS));
        opened = true;
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    void close()
    {
        if (active)
        {
            ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        const Gint status = gclosews(wsId);
        opened = false;
        ASSERT_EQ(GERROR_NONE, status);
    }

    std::string capture() const
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    void TearDown() override
    {
        if (opened)
        {
            close();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 42;
    const std::string path = std::string("gks-eps-")
        + testing::UnitTest::GetInstance()->current_test_info()->name() + ".eps";
    bool opened = false;
    bool active = false;
};

TEST_F(TestEps, registersAsVectorOutput)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_EPS, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestEps, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_EPS, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestEps, rejectsInputDeviceInquiries)
{
    Gnumdev count{};

    const Gint status = ginqnumavailinput(GWSTYPE_EPS, &count);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

TEST_F(TestEps, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_F(TestEps, reportsAnUnopenableFile)
{
    const std::string connection = path + "/missing.eps";

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_EPS);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
} // namespace

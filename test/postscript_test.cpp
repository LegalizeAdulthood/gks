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
class TestPostScript : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_POSTSCRIPT));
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
        ASSERT_EQ(GERROR_NONE, gclosews(wsId));
        opened = false;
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
    const std::string path = std::string("gks-postscript-")
        + testing::UnitTest::GetInstance()->current_test_info()->name() + ".ps";
    bool opened = false;
    bool active = false;
};

TEST_F(TestPostScript, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_POSTSCRIPT, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestPostScript, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_POSTSCRIPT, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestPostScript, rejectsInputDeviceInquiries)
{
    Gnumdev count{};

    const Gint status = ginqnumavailinput(GWSTYPE_POSTSCRIPT, &count);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

TEST_F(TestPostScript, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_F(TestPostScript, rejectsAnUnopenableFile)
{
    const std::string connection = path + "/missing.ps";

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_POSTSCRIPT);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
} // namespace

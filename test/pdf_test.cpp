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
class TestPdf : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_PDF);
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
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
    const std::string path = std::string("gks-pdf-")
        + testing::UnitTest::GetInstance()->current_test_info()->name() + ".pdf";
    bool opened = false;
    bool active = false;
};

TEST_F(TestPdf, registersAsVectorOutput)
{
    Gwsclass type{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_PDF, &type));

    EXPECT_EQ(GVECTOR, type);
}

TEST_F(TestPdf, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_PDF, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestPdf, rejectsInputDeviceInquiries)
{
    Gnumdev count{};

    const Gint result = ginqnumavailinput(GWSTYPE_PDF, &count);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_F(TestPdf, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_F(TestPdf, rejectsAnUnopenableFile)
{
    const std::string connection = path + "/missing.pdf";

    const Gint result = gopenws(wsId, connection.c_str(), GWSTYPE_PDF);
    opened = result == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}
} // namespace

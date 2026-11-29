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
class TestSvg : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_SVG);
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    Gint closeResult()
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        const Gint status = gclosews(wsId);
        opened = false;
        return status;
    }

    void close()
    {
        ASSERT_EQ(GERROR_NONE, closeResult());
    }

    static std::string capture(const std::string &name)
    {
        std::ifstream file(name, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    std::string capture() const
    {
        return capture(path);
    }

    static std::size_t count(std::string_view file, std::string_view token)
    {
        std::size_t total = 0;
        for (std::size_t at = file.find(token); at != std::string_view::npos;
            at = file.find(token, at + token.size()))
        {
            ++total;
        }
        return total;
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

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        for (char &byte : name)
        {
            if (byte == '/')
            {
                byte = '-';
            }
        }
        return "gks-svg-" + name + ".svg";
    }

    static constexpr Gint wsId = 42;
    const std::string path = capturePath();
    bool opened = false;
    bool active = false;
};

TEST_F(TestSvg, registersAsVectorOutput)
{
    Gwsclass result{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_SVG, &result));

    EXPECT_EQ(GVECTOR, result);
}

TEST_F(TestSvg, registersAsOutputOnly)
{
    Gwscat result{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_SVG, &result));

    EXPECT_EQ(GOUTPUT, result);
}

TEST_F(TestSvg, rejectsInputDeviceInquiries)
{
    Gnumdev devices{};

    const Gint result = ginqnumavailinput(GWSTYPE_SVG, &devices);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_F(TestSvg, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    EXPECT_TRUE(std::filesystem::exists(path));
}

TEST_F(TestSvg, rejectsAnUnopenableFile)
{
    const std::string invalid = path + "/unavailable.svg";

    const Gint result = gopenws(wsId, invalid.c_str(), GWSTYPE_SVG);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}
TEST_F(TestSvg, writesANamespacedUtf8Document)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_EQ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"500\" height=\"500\""
        " viewBox=\"0 0 500 500\">\n</svg>\n", capture());
}
} // namespace

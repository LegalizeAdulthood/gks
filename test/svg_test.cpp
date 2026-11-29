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

    void line(Gpoint first, Gpoint last)
    {
        Gpoint points[]{first, last};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    std::string successor() const
    {
        return path.substr(0, path.size() - 4) + "-2.svg";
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
        std::filesystem::remove(successor(), error);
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
TEST_F(TestSvg, commitsNonemptyFramesInOrder)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.5f, 0.5f}));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.5f, 0.25f}, {0.75f, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("M125 "));
    EXPECT_NE(std::string::npos, capture(successor()).find("M250 "));
}

TEST_F(TestSvg, doesNotConsumeANameOnAnEmptyClear)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.5f, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("<path "));
    EXPECT_FALSE(std::filesystem::exists(successor()));
}

TEST_F(TestSvg, doesNotWriteABlankSuccessorOnClose)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.5f, 0.5f}));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    close();

    EXPECT_FALSE(std::filesystem::exists(successor()));
}
} // namespace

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

    void drawLine()
    {
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    static std::size_t count(std::string_view document, std::string_view command)
    {
        std::size_t occurrences = 0;
        for (std::size_t index = document.find(command); index != std::string_view::npos;
            index = document.find(command, index + command.size()))
        {
            ++occurrences;
        }
        return occurrences;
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
TEST_F(TestPostScript, framesAnEmptyDocument)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_EQ("%!PS-Adobe-3.0\n%%LanguageLevel: 2\n%%Pages: (atend)\n"
        "%%EndComments\n%%BeginProlog\n%%EndProlog\n"
        "%%Trailer\n%%Pages: 0\n%%EOF\n", capture());
}

TEST_F(TestPostScript, startsPagesOnlyForVisibleDrawing)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    const std::string document = capture();
    EXPECT_EQ(2, count(document, "showpage\n"));
    EXPECT_NE(std::string::npos, document.find("%%Page: 1 1\n"));
    EXPECT_NE(std::string::npos, document.find("%%Page: 2 2\n"));
    EXPECT_NE(std::string::npos, document.find("%%Trailer\n%%Pages: 2\n%%EOF\n"));
    EXPECT_EQ(count(document, "gsave\n"), count(document, "grestore\n"));
}
} // namespace

#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>
#include <error.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace
{
#ifndef GKS_HAVE_WIN32
TEST_F(TestGKSOpen, rejectsWmfWithoutTheWin32Feature)
{
    Gwsclass type{};

    const Gint status = ginqwsclass(GWSTYPE_WMF, &type);

    EXPECT_EQ(GERROR_INVALID_WSTYPE, status);
}
#else

class TestWmf : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_WMF);
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    Gint closeResult()
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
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

    std::string capture() const { return capture(path); }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        if (opened)
        {
            close();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static std::string fixtureName()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        for (char &letter : name)
        {
            if (letter == '/')
            {
                letter = '-';
            }
        }
        return "gks-wmf-" + name + ".wmf";
    }

    static constexpr Gint wsId = 42;
    const std::string path = fixtureName();
    bool opened = false;
};

TEST_F(TestWmf, registersAsVectorOutput)
{
    Gwsclass type{};

    const Gint status = ginqwsclass(GWSTYPE_WMF, &type);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GVECTOR, type);
}

TEST_F(TestWmf, registersAsOutputOnly)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_WMF, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestWmf, rejectsInputDeviceInquiries)
{
    Gnumdev devices{};

    const Gint status = ginqnumavailinput(GWSTYPE_WMF, &devices);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

TEST_F(TestWmf, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    EXPECT_TRUE(std::filesystem::exists(path));
}

TEST_F(TestWmf, rejectsAnUnopenableFilename)
{
    const std::string missing = path + "/missing.wmf";

    const Gint status = gopenws(wsId, missing.c_str(), GWSTYPE_WMF);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
#endif
} // namespace

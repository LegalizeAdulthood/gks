#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
class TestTek4663Capture : public TestGKSOpen
{
protected:
    void openPlotter(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_TEK4663));
        opened = true;
    }

    void closePlotter()
    {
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
            closePlotter();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(name.begin(), name.end(), '/', '-');
        return "tek4663-" + name + ".plt";
    }

    static constexpr Gint wsId = 42;
    const std::string path = capturePath();
    bool opened = false;
};

TEST_F(TestTek4663Capture, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4663, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestTek4663Capture, recordsAddressedFormat3Startup)
{
    openPlotter("address=C:");

    closePlotter();

    EXPECT_EQ("\x1b" "CE\x1b" "CCC3\x1a", capture());
}

TEST_F(TestTek4663Capture, rejectsAnInvalidPlotterAddress)
{
    const std::string connection = "address=Z:" + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4663);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
} // namespace

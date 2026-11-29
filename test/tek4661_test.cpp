#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
class TestTek4661Type : public TestGKSOpen {};

TEST_F(TestTek4661Type, registersAsAnOutputWorkstation)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_TEK4661, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestTek4661Type, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4661, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestTek4661Capture : public TestGKSOpen
{
protected:
    void openPlotter(const char *connection)
    {
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection, GWSTYPE_TEK4661));
        opened = true;
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 41;
    static constexpr char path[] = "tek4661-capture.txt";
    bool opened = false;
};

TEST_F(TestTek4661Capture, writesTheInitialPenUpRecord)
{
    openPlotter(path);

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    std::ifstream capture(path, std::ios::binary);
    const std::string output{std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};
    EXPECT_EQ("REMOTE 34\n", output);
}
} // namespace

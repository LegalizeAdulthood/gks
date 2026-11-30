#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <filesystem>
#include <fstream>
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
} // namespace

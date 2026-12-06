#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <filesystem>
#include <string>

namespace
{
class TestPng : public TestGKSOpen
{
protected:
    void TearDown() override
    {
        std::filesystem::remove(path);
        TestGKSOpen::TearDown();
    }

    const std::string path =
        std::string(testing::UnitTest::GetInstance()->current_test_info()->name()) + ".png";
    static constexpr Gint wsId = 1;
};

TEST_F(TestPng, lookupReflectsEncoderAvailability)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_PNG, &category);

#ifdef GKS_HAVE_SVG_PNG
    EXPECT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTPUT, category);
#else
    EXPECT_EQ(GERROR_WSTYPE_DOES_NOT_EXIST, status);
#endif
}

TEST_F(TestPng, openReflectsEncoderAvailability)
{
    const Gint status = gopenws(wsId, path.c_str(), GWSTYPE_PNG);

#ifdef GKS_HAVE_SVG_PNG
    EXPECT_EQ(GERROR_NONE, status);

    if (status == GERROR_NONE)
    {
        EXPECT_EQ(GERROR_NONE, gclosews(wsId));
    }
#else
    EXPECT_EQ(GERROR_WSTYPE_DOES_NOT_EXIST, status);
#endif
}
}

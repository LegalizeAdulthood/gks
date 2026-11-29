#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <filesystem>

namespace
{
class TestCalcomp1043gtType : public TestGKSOpen {};

TEST_F(TestCalcomp1043gtType, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_CALCOMP1043GT, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestCalcomp1043gtType, opensThroughTheWorkstationRegistry)
{
    const std::filesystem::path path = "terminal-capture-calcomp1043gt.plt";
    struct Cleanup
    {
        const std::filesystem::path &path;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } cleanup{path};

    const Gint result = gopenws(40, "terminal-capture-calcomp1043gt.plt", GWSTYPE_CALCOMP1043GT);

    EXPECT_EQ(GERROR_NONE, result);

    if (result == GERROR_NONE)
    {
        gclosews(40);
    }
}
} // namespace

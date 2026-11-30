#include <cgm/cgm.h>
#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

TEST(TestCgmPackage, linksThePublicWriterFactory)
{
    std::ostringstream stream;

    const std::unique_ptr<cgm::MetafileWriter> writer = cgm::create(stream, cgm::Encoding::Binary);

    EXPECT_NE(nullptr, writer);
}

namespace
{
class TestCgm : public TestGKSOpen, public testing::WithParamInterface<Gwstype>
{
protected:
    void open()
    {
        ASSERT_EQ(GERROR_NONE, gopenws(id, path.c_str(), GetParam()));
        opened = true;
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(id));
        active = true;
    }

    void line(Gpoint first = {0.25f, 0.25f}, Gpoint last = {0.75f, 0.75f})
    {
        Gpoint points[]{first, last};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    Gint close()
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(id));
            active = false;
        }
        opened = false;
        return gclosews(id);
    }

    std::string capture() const
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        path = std::string(test->name()) + "-" + std::to_string(GetParam()) + ".cgm";
        std::replace(path.begin(), path.end(), '/', '-');
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, close());
        }
        std::filesystem::remove(path);
        TestGKSOpen::TearDown();
    }

    static constexpr Gint id = 1;
    std::string path;
    bool opened = false;
    bool active = false;
};

INSTANTIATE_TEST_SUITE_P(Encodings, TestCgm,
    testing::Values(GWSTYPE_CGM_BINARY, GWSTYPE_CGM_CLEAR_TEXT));

TEST_P(TestCgm, isMetafileOutput)
{
    Gwscat category{};

    const Gint result = ginqwscategory(GetParam(), &category);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GMO, category);
}

TEST_P(TestCgm, hasNoInputDevices)
{
    Gnumdev devices{};

    const Gint result = ginqnumavailinput(GetParam(), &devices);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_P(TestCgm, createsTheConnectionFile)
{
    open();

    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_P(TestCgm, rejectsAnUnopenableConnection)
{
    const std::string missing = path + "/missing.cgm";

    const Gint result = gopenws(id, missing.c_str(), GetParam());

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}

TEST_P(TestCgm, routesUserItemsOnlyToGksmInAMixedWorkstationSession)
{
    open();
    activate();
    const std::string gksmPath = path + ".gksm";
    constexpr Gint gksm = 2;
    ASSERT_EQ(GERROR_NONE, gopenws(gksm, gksmPath.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(gksm));

    const Gint result = gwritegksm(id, 120, 1, "x");
    const Gint gksmResult = gwritegksm(gksm, 120, 1, "x");

    EXPECT_EQ(GERROR_WS_NOT_MO, result);
    EXPECT_EQ(GERROR_NONE, gksmResult);

    EXPECT_EQ(GERROR_NONE, gdeactivatews(gksm));
    EXPECT_EQ(GERROR_NONE, gclosews(gksm));
    std::filesystem::remove(gksmPath);
}
} // namespace

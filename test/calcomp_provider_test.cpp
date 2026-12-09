#include <TestGKSOpen.h>
#include <error.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace
{
class TestCalcompProvider : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 11;

    std::string capturePath(std::string_view name)
    {
        const testing::TestInfo *info = testing::UnitTest::GetInstance()->current_test_info();
        const std::string path = std::string("calcomp-provider-") + info->name()
            + "-" + std::string(name) + ".txt";
        captures.push_back(path);
        return path;
    }

    static std::string connection(std::string_view library, std::string_view path,
        std::string_view devicePrefix = "record://")
    {
        return "provider:" + std::string(library) + "|" + std::string(devicePrefix) + std::string(path);
    }

    static std::string read(std::string_view path)
    {
        std::ifstream stream(std::filesystem::path(path), std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    Gint open(Gint id, const std::string &address, Gwstype type = GWSTYPE_CALCOMP565)
    {
        const Gint status = gopenws(id, address.c_str(), type);
        if (status == GERROR_NONE)
        {
            opened.push_back(id);
        }
        return status;
    }

    Gint close(Gint id)
    {
        const Gint status = gclosews(id);
        opened.erase(std::remove(opened.begin(), opened.end(), id), opened.end());
        return status;
    }

    void beginPlot(const std::string &capture, std::string_view library = GKS_TEST_CALCOMP_PROVIDER,
        std::string_view devicePrefix = "record://")
    {
        ASSERT_EQ(GERROR_NONE, open(wsId, connection(library, capture, devicePrefix)));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
        Glimit viewport{0, 4, 0, 4};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    static void drawLine()
    {
        Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.25f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    }

    void finishPlot()
    {
        ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
        active = false;
    }

    void TearDown() override
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        for (Gint id : opened)
        {
            gclosews(id);
        }
        for (const std::string &path : captures)
        {
            std::error_code error;
            std::filesystem::remove(path, error);
            EXPECT_FALSE(error);
        }
        TestGKSOpen::TearDown();
    }

private:
    bool active = false;
    std::vector<Gint> opened;
    std::vector<std::string> captures;
};

TEST_F(TestCalcompProvider, deliversTheSelectedGearingAndOpaqueAddress)
{
    const std::string capture = capturePath("gearing");
    const std::string address = "step=0.005in:" + connection(GKS_TEST_CALCOMP_PROVIDER, capture);

    const Gint status = open(wsId, address, GWSTYPE_CALCOMP563);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ("open 563 127 300\n8\n", read(capture));
}

TEST_F(TestCalcompProvider, givesSeparateWorkstationsIndependentHandles)
{
    const std::string first = capturePath("first");
    const std::string second = capturePath("second");
    ASSERT_EQ(GERROR_NONE, open(wsId, connection(GKS_TEST_CALCOMP_PROVIDER, first)));
    ASSERT_EQ(GERROR_NONE, open(wsId + 1, connection(GKS_TEST_CALCOMP_PROVIDER, second)));

    ASSERT_EQ(GERROR_NONE, close(wsId));

    EXPECT_EQ("open 565 100 250\n8\nclose\n", read(first));
    EXPECT_EQ("open 565 100 250\n8\n", read(second));
}

TEST_F(TestCalcompProvider, submitsAnOrderedBatchWithCombinedAxisSteps)
{
    const std::string capture = capturePath("drawing");
    ASSERT_NO_FATAL_FAILURE(beginPlot(capture));
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ("open 565 100 250\n8\n7\n9\n6\n", read(capture));
}

TEST_F(TestCalcompProvider, raisesThePenBeforeClosingAMarkedWorkstation)
{
    const std::string capture = capturePath("marked");
    ASSERT_NO_FATAL_FAILURE(beginPlot(capture));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(finishPlot());
    const std::size_t offset = read(capture).size();

    ASSERT_EQ(GERROR_NONE, close(wsId));

    EXPECT_EQ("8\nclose\n", read(capture).substr(offset));
}

TEST_F(TestCalcompProvider, closesAnInterruptedHandleWithoutReplayingUncertainMotion)
{
    const std::string capture = capturePath("fault");
    ASSERT_NO_FATAL_FAILURE(beginPlot(capture, GKS_TEST_CALCOMP_PROVIDER, "record://fault|"));
    ASSERT_NO_FATAL_FAILURE(drawLine());

    const Gint failed = gupdatews(wsId, GPERFORM);
    ASSERT_NO_FATAL_FAILURE(drawLine());
    const Gint retried = gupdatews(wsId, GPERFORM);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, failed);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, retried);
    EXPECT_EQ("open 565 100 250\n8\n7\nuncertain 9\nclose\n", read(capture));

    ASSERT_NO_FATAL_FAILURE(finishPlot());
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, close(wsId));
}

TEST_F(TestCalcompProvider, reopensTheSameWorkstationTypeWithAnIndependentProvider)
{
    const std::string original = capturePath("original");
    ASSERT_EQ(GERROR_NONE, open(wsId, connection(GKS_TEST_CALCOMP_PROVIDER, original)));
    ASSERT_EQ(GERROR_NONE, close(wsId));
    const std::string alternate = capturePath("alternate");
    ASSERT_NO_FATAL_FAILURE(beginPlot(alternate, GKS_TEST_CALCOMP_ALTERNATE, "raw://"));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(finishPlot());

    ASSERT_EQ(GERROR_NONE, close(wsId));

    EXPECT_EQ("\x08\x07\x09\x06\x08", read(alternate));
}

class TestCalcompProviderRejected : public TestCalcompProvider,
    public testing::WithParamInterface<const char *> {};

TEST_P(TestCalcompProviderRejected, rejectsUnusableLibrariesBeforeOpeningADevice)
{
    const std::string capture = capturePath("rejected");
    const std::string address = connection(GetParam(), capture);

    const Gint status = open(wsId, address);

    EXPECT_TRUE(expectError(status, GERROR_WS_CANT_OPEN, GFN_OPEN_WORKSTATION));
    EXPECT_FALSE(std::filesystem::exists(capture));
}

INSTANTIATE_TEST_SUITE_P(InvalidLibrary, TestCalcompProviderRejected, testing::Values(
    "missing-calcomp-provider.dll", GKS_TEST_CALCOMP_NO_ENTRY, GKS_TEST_CALCOMP_BAD_VERSION));

TEST_F(TestCalcompProvider, preservesFileRecordingForAPlainConnection)
{
    const std::string capture = capturePath("plain-file");

    ASSERT_EQ(GERROR_NONE, open(wsId, capture));

    EXPECT_EQ("CALCOMP-DRUM 1 565 100\nOUT 16\nWAIT 1000\nOUT 0\nWAIT 3000\nWAIT 100000\n",
        read(capture));
}
}

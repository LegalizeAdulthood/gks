#include <gks/aed1024.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

#include <filesystem>

namespace
{
class TestAed1024Type : public TestGKSOpen {};

TEST_F(TestAed1024Type, advertisesTheStandardVisibleRaster)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_AED1024, &size));

    EXPECT_EQ(1024, size.raster.x);
    EXPECT_EQ(767, size.raster.y);
}

TEST_F(TestAed1024Type, advertisesOutputAndInput)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_AED1024, &category));

    EXPECT_EQ(GOUTIN, category);
}

TEST(TestAed1024Connection, selectsTheAlternateWindowOnAFileConnection)
{
    const char *path = "terminal-capture-aed1024-alternate.bin";

    std::unique_ptr<gks::Workstation> ws =
        gks::openAed1024("raster=1024x768:terminal-capture-aed1024-alternate.bin");

    ASSERT_TRUE(ws);
    ASSERT_TRUE(ws->rasterSize());
    EXPECT_EQ(768, ws->rasterSize()->y);

    EXPECT_TRUE(ws->close());
    ws.reset();
    std::filesystem::remove(path);
}

TEST(TestAed1024Connection, rejectsTheMemoryHeightAsAVisibleWindow)
{
    EXPECT_FALSE(gks::openAed1024("raster=1024x1024:terminal-capture-aed1024-invalid.bin"));
}

class TestAed1024 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran pixels{{0, 1023, 0, 766}, {0, 1023, 0, 766}};

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        workstation = open(std::move(sink));
        ASSERT_TRUE(workstation);
    }

    virtual std::unique_ptr<gks::Workstation> open(std::unique_ptr<gks::TerminalByteSink> sink)
    {
        return gks::openAed1024WithSink(std::move(sink));
    }
};

TEST_F(TestAed1024, returnsTheVisibleRasterForADuplexConnection)
{
    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(1024, size->x);
    EXPECT_EQ(767, size->y);
}
}

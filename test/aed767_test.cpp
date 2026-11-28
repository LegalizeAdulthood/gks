#include <gks/aed767.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

#include <filesystem>

namespace
{
class TestAed767Type : public TestGKSOpen {};

TEST_F(TestAed767Type, advertisesTheStandardVisibleRaster)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_AED767, &size));

    EXPECT_EQ(768, size.raster.x);
    EXPECT_EQ(575, size.raster.y);
}

TEST_F(TestAed767Type, advertisesOutputAndInput)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_AED767, &category));

    EXPECT_EQ(GOUTIN, category);
}

TEST(TestAed767Connection, selectsADocumentedAlternateRaster)
{
    const char *path = "terminal-capture-aed767-alternate.bin";

    std::unique_ptr<gks::Workstation> ws =
        gks::openAed767("raster=640x483:terminal-capture-aed767-alternate.bin");

    ASSERT_TRUE(ws);
    ASSERT_TRUE(ws->rasterSize());
    EXPECT_EQ(640, ws->rasterSize()->x);
    EXPECT_EQ(483, ws->rasterSize()->y);

    EXPECT_TRUE(ws->close());
    ws.reset();
    std::filesystem::remove(path);
}

TEST(TestAed767Connection, rejectsUndocumentedWindowDimensions)
{
    EXPECT_FALSE(gks::openAed767("raster=1024x1024:terminal-capture-aed767-invalid.bin"));
}

class TestAed767 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran pixels{{0, 767, 0, 574}, {0, 767, 0, 574}};

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = true;
        stream = sink.get();
        workstation = gks::openAed767WithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestAed767, returnsTheVisibleRasterForADuplexConnection)
{
    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(768, size->x);
    EXPECT_EQ(575, size->y);
}
}

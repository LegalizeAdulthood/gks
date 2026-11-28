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

TEST_F(TestAed1024, establishesSolidIndexedGraphicsWithoutTheGreenGrid)
{
    const std::string expected("\x1bG1888NHS&E\x01\x01g\x02\0\xfe"
        "[\0L\xffM\xff\xff\xff\xff\x82\0\"\0\x83\0" "1\xff\xff", 35);

    EXPECT_EQ(expected, stream->output.substr(0, expected.size()));
}

TEST_F(TestAed1024, restoresGraphicsDefaultsAfterAnInterruptedWrite)
{
    stream->failNextWrite = true;
    workstation->setColor(255, {1, 1, 1});
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_NE(std::string::npos, stream->output.find(std::string("\x83\0" "1\xff\xff~", 6)));
}

TEST_F(TestAed1024, leavesTheFramebufferIntactOnClose)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\r", stream->output);
}

TEST_F(TestAed1024, selectsANativeScaledCirclePastTheAed767Edge)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({950, 665}, pixels, nullptr, GMK_CIRCLE, 2, 4, 6));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\x32\xb6\x99" "C\x04O\x06", 8), stream->output);
}

TEST_F(TestAed1024, leavesClippedCirclesToSharedStrokes)
{
    const Glimit clip{948, 960, 650, 690};
    stream->output.clear();

    EXPECT_FALSE(workstation->drawMarker({950, 665}, pixels, &clip, GMK_CIRCLE, 2, 4, 6));

    ASSERT_TRUE(workstation->update());
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestAed1024, clipsAndConnectsNativeVectorsAtTheRightEdge)
{
    stream->output.clear();

    workstation->polyline({{1000, 600}, {1040, 600}}, pixels, GLN_SOLID, 9, 1, nullptr);
    workstation->polyline({{1023, 600}, {1010, 650}}, pixels, GLN_SOLID, 9, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x09Q\x32\xe8\x58" "A\x32\xff\x58" "A\x32\xf2\x8a", 14),
        stream->output);
}

TEST_F(TestAed1024, returnsTheVisibleRasterForADuplexConnection)
{
    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(1024, size->x);
    EXPECT_EQ(767, size->y);
}
}

#include <gks/aed512.h>
#include <gks/aed_wire.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
class TestAed512Type : public TestGKSOpen {};

TEST_F(TestAed512Type, advertisesTheNtscRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_AED512, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(483, size.raster.y);
}

TEST_F(TestAed512Type, registersAnOutputInputWorkstation)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_AED512, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestAed512Type, opensAFileConnection)
{
    const char *path = "terminal-capture-aed512-lifecycle.bin";
    constexpr Gint id = 21;

    ASSERT_EQ(GERROR_NONE, gopenws(id, path, GWSTYPE_AED512));
    ASSERT_EQ(GERROR_NONE, gclosews(id));

    {
        std::ifstream input(path, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        EXPECT_EQ(std::string("\x1bG1888NHS-\0&E\x01\x01g\x01\0\xe2\r", 20), bytes);
    }

    std::filesystem::remove(path);
}

class TestAed512 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = true;
        stream = sink.get();
        workstation = gks::openAed512WithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestAed512, entersTheInterpreterOnADuplexConnection)
{
    EXPECT_EQ(std::string("\x1bG1888NHS-\0&E\x01\x01g\x01\0\xe2", 19), stream->output);
}

TEST(TestAedWire, selectsTheCcirRaster)
{
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    Hp2393aStream *stream = sink.get();

    const std::unique_ptr<gks::Workstation> ws =
        gks::openAed512WithSink(std::move(sink), gks::aed512CcirHeight);

    ASSERT_TRUE(ws);
    EXPECT_EQ(512, ws->rasterSize()->y);
    EXPECT_EQ(std::string("g\x01\0\xff", 4), stream->output.substr(15));
}

TEST_F(TestAed512, exitsWithoutClearingTheDisplay)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\r", stream->output);
}

TEST(TestAedWire, packsTheManualMoveExample)
{
    std::string bytes = "Q";

    gks::aed::appendPoint(bytes, {100, 250});

    EXPECT_EQ(std::string("Q\x00\x64\xfa", 4), bytes);
}

TEST(TestAedWire, preservesCoordinateHighNibbles)
{
    std::string bytes;

    gks::aed::appendPoint(bytes, {511, 482});

    EXPECT_EQ(std::string("\x11\xff\xe2", 3), bytes);
}

TEST(TestAedWire, writesCountsAndPixelsWithoutEscaping)
{
    std::string bytes;

    gks::aed::appendWord(bytes, 256);
    gks::aed::appendByte(bytes, 27);
    gks::aed::appendByte(bytes, 255);

    EXPECT_EQ(std::string("\x01\x00\x1b\xff", 4), bytes);
}
}

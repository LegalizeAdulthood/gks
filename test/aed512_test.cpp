#include <gks/aed512.h>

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
        EXPECT_EQ("\x1b", bytes);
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
    EXPECT_EQ("\x1b", stream->output);
}
}

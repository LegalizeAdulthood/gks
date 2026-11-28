#include <gks/character_terminal.h>
#include <gks/hp2393a.h>

#include <TestGKSOpen.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <deque>

namespace
{
struct Hp2393aStream : gks::TerminalByteSink
{
    std::string output;

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        output.append(bytes);
        return {bytes.size(), false};
    }
};

class TestHp2393a : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openHp2393aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestHp2393a, opensInNativeGraphics)
{
    EXPECT_EQ("\x1b*dC", stream->output);
}

TEST_F(TestHp2393a, closesGraphicsDisplay)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x1b*dD", stream->output);
}

class TestHp2393aType : public TestGKSOpen {};

TEST_F(TestHp2393aType, registersAnOutputInputWorkstation)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_HP2393A, &category);

    ASSERT_EQ(0, status);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestHp2393aType, advertisesTheDefaultRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_HP2393A, &size);

    ASSERT_EQ(0, status);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(390, size.raster.y);
}

TEST_F(TestHp2393aType, advertisesMonochromeColor)
{
    Gint length = 0;
    Gcofac facilities{};

    const Gint status = ginqcolorfacil(GWSTYPE_HP2393A, 0, &length, &facilities);

    ASSERT_EQ(0, status);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
}
}

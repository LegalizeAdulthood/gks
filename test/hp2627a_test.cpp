#include <gks/hp2627a.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

namespace
{
class TestHp2627aType : public TestGKSOpen {};

TEST_F(TestHp2627aType, advertisesAFixedColorRaster)
{
    Gdspsize size{};

    const Gint result = ginqdisplaysize(GWSTYPE_HP2627A, &size);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(390, size.raster.y);
}

TEST_F(TestHp2627aType, advertisesEightColors)
{
    Gint count = 0;
    Gcofac facilities{};

    const Gint result = ginqcolorfacil(GWSTYPE_HP2627A, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GCOLOR, facilities.coavail);
    EXPECT_EQ(8, facilities.colors);
}

class TestHp2627a : public testing::Test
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
        workstation = gks::openHp2627aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestHp2627a, opensTheGraphicsDisplayOnDuplexConnections)
{
    EXPECT_EQ("\x1b*dC", stream->output);
}

TEST_F(TestHp2627a, hidesGraphicsOnClose)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x1b*dD", stream->output);
}
}

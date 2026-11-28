#include <gks/wy370.h>

#include <TestGKSOpen.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

namespace
{
class TestWy370Type : public TestGKSOpen {};

TEST_F(TestWy370Type, reportsTheVisibleRaster)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_WY370, &size));

    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_F(TestWy370Type, supportsOutputAndInput)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_WY370, &category));

    EXPECT_EQ(GOUTIN, category);
}

class TestWy370 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran pixels{{0, 639, 0, 479}, {0, 639, 0, 479}};

    void open(gks::Wy370Options options = {})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        workstation = gks::openWy370WithSink(std::move(sink), options);
        ASSERT_TRUE(workstation);
    }

    void line(Gpoint start, Gpoint end, Gint type = GLN_SOLID,
        Gint color = 1, Gfloat width = 1)
    {
        workstation->polyline({start, end}, pixels, type, color, width, nullptr);
        ASSERT_TRUE(workstation->update());
    }
};

class TestWy370AddressWidth : public TestWy370, public testing::WithParamInterface<bool> {};

TEST_P(TestWy370AddressWidth, keepsTheRasterSizeIndependentOfWireWidth)
{
    open({GetParam()});

    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(640, size->x);
    EXPECT_EQ(480, size->y);
}

INSTANTIATE_TEST_SUITE_P(TekCoordinates, TestWy370AddressWidth, testing::Bool());
} // namespace

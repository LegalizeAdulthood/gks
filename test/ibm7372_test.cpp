#include <gks/hpgl.h>

#include <TestGKSOpen.h>
#include <hp_test_stream.h>

namespace
{
class TestIbm7372Type : public TestGKSOpen {};

TEST_F(TestIbm7372Type, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_IBM7372, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestIbm7372 : public testing::Test
{
protected:
    void open(gks::HpglPaper paper = gks::HpglPaper::A)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openIbm7372WithSink(std::move(sink), paper);
        ASSERT_TRUE(workstation);
    }

    void line(Gpoint first, Gpoint last, Gint type = GLN_SOLID,
        Gint color = 1, Gfloat width = 1)
    {
        workstation->polyline({first, last}, coordinates, type, color, width, nullptr);
    }

    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestIbm7372, initializesARecordingThroughTheSharedEncoder)
{
    open();

    EXPECT_EQ("IN;PU;PA;", stream->output);
}
} // namespace

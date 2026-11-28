#include <gks/hpgl.h>

#include <TestGKSOpen.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
class TestHpglType : public TestGKSOpen {};

TEST_F(TestHpglType, advertisesAnOutputOnlyWorkstation)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_HPGL, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestHpglType, advertisesAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_HPGL, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestHpgl : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void open()
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openHpglWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestHpgl, parksThePenWhenClosingAnEmptyJob)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("PU;SP0;", stream->output);
}

TEST(TestHpglConnection, initializesAPlainCaptureFile)
{
    const std::filesystem::path path = "terminal-capture-hpgl.plt";
    struct Cleanup
    {
        const std::filesystem::path &path;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } cleanup{path};

    std::unique_ptr<gks::Workstation> workstation = gks::openHpgl("terminal-capture-hpgl.plt");
    ASSERT_TRUE(workstation);
    workstation.reset();
    std::ifstream capture(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(capture),
        std::istreambuf_iterator<char>()};

    EXPECT_EQ("IN;PU;PA;", bytes);
}
} // namespace

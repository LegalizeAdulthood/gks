#include <gks/calcomp81.h>

#include <TestGKSOpen.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
class TestCalcomp81Type : public TestGKSOpen {};

TEST_F(TestCalcomp81Type, registersAnOutputOnlyWorkstation)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_CALCOMP81, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestCalcomp81Type, registersAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_CALCOMP81, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestCalcomp81 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran units{{0, 100, 0, 100}, {0, 100, 0, 100}};

    void open()
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openCalcomp81WithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }

    void line(Gpoint first, Gpoint last, Gint style = GLN_SOLID,
        Gint color = 1, Gfloat width = 1)
    {
        workstation->polyline({first, last}, units, style, color, width, nullptr);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestCalcomp81, unloadsThePenAtClose)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("H F0 ", stream->output);
}

TEST(TestCalcomp81File, writesNativeCommandsToACapture)
{
    const std::filesystem::path path = "terminal-capture-calcomp81.plt";
    struct Cleanup
    {
        const std::filesystem::path &path;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } cleanup{path};

    std::unique_ptr<gks::Workstation> workstation = gks::openCalcomp81("terminal-capture-calcomp81.plt");
    ASSERT_TRUE(workstation);
    workstation.reset();
    std::ifstream file(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

    EXPECT_EQ("L0,5 H F0 0/0K ", bytes);
}
} // namespace

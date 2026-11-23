#include <TestGKSOpen.h>
#include <error.h>

#include <gks/character_terminal.h>
#include <gks/gks.h>
#include <gks/tek4014.h>

#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <ostream>
#include <string>
#include <utility>

namespace
{
struct TerminalBytes
{
    std::string bytes;
};

bool operator==(const TerminalBytes &left, const TerminalBytes &right)
{
    return left.bytes == right.bytes;
}

void PrintTo(const TerminalBytes &value, std::ostream *output)
{
    *output << std::hex << std::setfill('0');
    for (unsigned char byte : value.bytes)
    {
        *output << " " << std::setw(2) << static_cast<unsigned int>(byte);
    }
}

class TestTek4014 : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    std::string path;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        path = std::string("tek4014-")
            + testing::UnitTest::GetInstance()->current_test_info()->name() + ".tek";
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, path.c_str(), GWSTYPE_TEK4014));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);

        TestGKSOpen::TearDown();
    }

    TerminalBytes readOutput() const
    {
        std::ifstream input(path, std::ios::binary);
        EXPECT_TRUE(input.is_open());
        return {{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
    }
};

TEST_F(TestTek4014, opensInAlphaMode)
{
    const TerminalBytes output = readOutput();

    EXPECT_EQ((TerminalBytes{"\x1f"}), output);
}

TEST_F(TestTek4014, updateFlushesBaselineVector)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ((TerminalBytes{"\x1f"}), readOutput());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x20\x60\x20\x40\x38\x6b\x38\x4b"}), readOutput());
}

TEST_F(TestTek4014, clipsLineToWorkstationWindowBeforeMapping)
{
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    Gpoint points[]{{0.0f, 0.25f}, {0.5f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x2c\x66\x20\x40\x38\x6b\x2c\x46"}),
        readOutput());
}

TEST_F(TestTek4014, clearsBeforeReplayingRemappedVectors)
{
    Gpoint points[]{{0.0f, 0.0f}, {1.0f, 0.0f}};
    Glimit viewport{0.0f, 64.0f, 0.0f, 64.0f};
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t originalSize = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b\x0c\x1d\x20\x60\x20\x40\x20\x60\x22\x40"}),
        (TerminalBytes{readOutput().bytes.substr(originalSize)}));
}

TEST_F(TestTek4014, clearsPage)
{
    const Gint status = gclearws(wsId, GALWAYS);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1b\x0c"}), readOutput());
}

TEST_F(TestTek4014, closeRestoresAlphaMode)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1f"}), readOutput());
}

TEST_F(TestTek4014, reportsMonochromeFacilities)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_TEK4014, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
    EXPECT_EQ(2, count);
}
class ScriptedByteSink : public gks::TerminalByteSink
{
public:
    TerminalBytes output;
    std::deque<gks::TerminalWriteResult> writes;

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (writes.empty())
        {
            output.bytes.append(bytes);
            return {bytes.size(), false};
        }

        const gks::TerminalWriteResult result = writes.front();
        writes.pop_front();
        output.bytes.append(bytes.substr(0, result.count));
        return result;
    }
};

class TestTek4014WriteRecovery : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    ScriptedByteSink *sink = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<ScriptedByteSink> stream = std::make_unique<ScriptedByteSink>();
            sink = stream.get();
            return gks::openTek4014WithSink(std::move(stream));
        });
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, "scripted", GWSTYPE_TEK4014));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void TearDown() override
    {
        gks::setWorkstationFactoryForTest({});
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }

        TestGKSOpen::TearDown();
    }

    Gint drawDiagonal()
    {
        Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
        return gpolyline(numOf(points), points);
    }

    void failMidAddress()
    {
        ASSERT_EQ(GERROR_NONE, drawDiagonal());
        sink->writes = {{3, false}, {0, true}};
    }
};

TEST_F(TestTek4014WriteRecovery, sendsOnlyTheUnwrittenBytesAfterShortWrites)
{
    ASSERT_EQ(GERROR_NONE, drawDiagonal());
    sink->writes = {{2, false}, {1, false}};

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1d\x20\x60\x20\x40\x38\x6b\x38\x4b"}),
        sink->output);
}

TEST_F(TestTek4014WriteRecovery, reportsFailureAfterAnIncompleteAddress)
{
    ASSERT_NO_FATAL_FAILURE(failMidAddress());

    const Gint status = gupdatews(wsId, GPERFORM);

    EXPECT_TRUE(expectError(status, GERROR_IO_ERROR_WHILE_WRITING_WS,
        GFN_UPDATE_WORKSTATION));
}

TEST_F(TestTek4014WriteRecovery, restartsInAlphaModeBeforeDrawingAgain)
{
    ASSERT_NO_FATAL_FAILURE(failMidAddress());
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gupdatews(wsId, GPERFORM));
    sink->output.bytes.clear();
    Gpoint next[]{{1.0f, 1.0f}, {0.0f, 0.0f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(next), next));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1f\x1f\x1d\x38\x6b\x38\x4b\x20\x60\x20\x40"}),
        sink->output);
}
} // namespace

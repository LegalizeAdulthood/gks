#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/la34.h>
#include <gks/mx80.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string>
#include <vector>

namespace
{
class TestLa34 : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        path = std::string(test->test_suite_name()) + "-" + test->name() + ".bin";
        std::replace(path.begin(), path.end(), '/', '-');
    }

    void TearDown() override
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);
        std::filesystem::remove(path + ".gksm");
        std::filesystem::remove(path + ".replay");

        TestGKSOpen::TearDown();
    }

    Gint open(std::string output = {})
    {
        if (output.empty())
        {
            output = path;
        }
        const Gint status = gopenws(wsId, output.c_str(), GWSTYPE_LA34);
        opened = status == GERROR_NONE;
        return status;
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    void close()
    {
        if (active)
        {
            ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        const Gint status = gclosews(wsId);
        opened = false;
        ASSERT_EQ(GERROR_NONE, status);
    }

    static Gint line(Gpoint from, Gpoint to)
    {
        Gpoint points[]{from, to};
        return gpolyline(2, points);
    }

    static std::string readOutput(const std::string &file)
    {
        std::ifstream input(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }

    static constexpr Gint wsId = 17;
    bool active = false;
    std::string path;
    bool opened = false;
};

TEST_F(TestLa34, registersAsOutputOnly)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_LA34, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestLa34, reportsThePrintableBoundsAtTheDocumentedPitch)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_LA34, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.2032f, size.device.x);
    EXPECT_FLOAT_EQ(0.2794f, size.device.y);
    EXPECT_EQ(1056, size.raster.x);
    EXPECT_EQ(792, size.raster.y);
}

TEST_F(TestLa34, opensAnOutputCapture)
{
    const Gint status = open();

    EXPECT_EQ(GERROR_NONE, status);
}

TEST(TestLa34Connection, rejectsAMissingOutputPath)
{
    const std::unique_ptr<gks::Workstation> printer = gks::openLa34(nullptr);

    EXPECT_FALSE(printer);
}

TEST(TestLa34Graphics, packsTopAndBottomDotsWithABlankColumn)
{
    std::string ink(18, '\0');
    ink[0] = 1;
    ink[17] = 1;

    const std::optional<std::string> band = gks::encodeLa34Band(3, 6, ink);

    ASSERT_TRUE(band);
    EXPECT_EQ("\x1bP1q@?_\x1b\\", *band);
}

TEST(TestLa34Graphics, compressesRepeatedColumns)
{
    const std::string ink(12, 1);

    const std::optional<std::string> band = gks::encodeLa34Band(12, 1, ink);

    ASSERT_TRUE(band);
    EXPECT_EQ("\x1bP1q!12@\x1b\\", *band);
}

TEST(TestLa34Graphics, boundsRepeatCountsForLongRuns)
{
    const std::string ink(260, '\0');

    const std::optional<std::string> band = gks::encodeLa34Band(260, 1, ink);

    ASSERT_TRUE(band);
    EXPECT_EQ("\x1bP1q!255?!5?\x1b\\", *band);
}

TEST(TestLa34Graphics, rejectsIncompleteBands)
{
    EXPECT_FALSE(gks::encodeLa34Band(3, 2, "12345"));
}

TEST(TestLa34Pages, advancesOverBlankBandsAndEjectsAfterGraphics)
{
    std::string ink(13, '\0');
    ink[0] = 1;
    ink[12] = 1;

    const std::optional<std::string> page = gks::encodeLa34Page({1, 13}, ink);

    ASSERT_TRUE(page);
    EXPECT_EQ("\r\x1bP1q@-?-@$\x1b\\\f", *page);
}

TEST(TestLa34Pages, establishesTheCarriageOriginOnTheNextPicture)
{
    const std::optional<std::string> page = gks::encodeLa34Page({1, 1}, "1");

    ASSERT_TRUE(page);
    EXPECT_EQ("\r\x1bP1q@$\x1b\\\f\r\x1bP1q@$\x1b\\\f", *page + *page);
}

TEST(TestLa34Pages, rejectsPagesOutsideThePrintableArea)
{
    const Gipoint size{1, gks::la34Dots.y + 1};
    const std::string ink(size.y, '\0');

    EXPECT_FALSE(gks::encodeLa34Page(size, ink));
}

struct InkBounds
{
    Gint left = gks::la34Dots.x;
    Gint top = gks::la34Dots.y;
    Gint right = -1;
    Gint bottom = -1;
};

void PrintTo(const InkBounds &bounds, std::ostream *output)
{
    *output << "left " << bounds.left << ", top " << bounds.top << ", right " << bounds.right
            << ", bottom " << bounds.bottom;
}

struct La34Capture
{
    std::string ink;
    InkBounds bounds;

    bool printed(Gint x, Gint y) const
    {
        return ink.at(static_cast<std::size_t>(y) * gks::la34Dots.x + x) != '\0';
    }

    void mark(Gint x, Gint y)
    {
        ink[static_cast<std::size_t>(y) * gks::la34Dots.x + x] = 1;
        bounds.left = std::min(bounds.left, x);
        bounds.top = std::min(bounds.top, y);
        bounds.right = std::max(bounds.right, x);
        bounds.bottom = std::max(bounds.bottom, y);
    }
};

std::optional<La34Capture> decodePage(std::string_view bytes)
{
    constexpr std::string_view start = "\r\x1bP1q";
    constexpr std::string_view end = "$\x1b\\\f";
    constexpr Gipoint size = gks::la34Dots;
    if (bytes.size() < start.size() + end.size() || bytes.substr(0, start.size()) != start
        || bytes.substr(bytes.size() - end.size()) != end)
    {
        return std::nullopt;
    }
    bytes.remove_prefix(start.size());
    bytes.remove_suffix(end.size());
    La34Capture page{std::string(static_cast<std::size_t>(size.x) * size.y, '\0'), {}};
    Gint x = 0;
    Gint y = 0;
    while (!bytes.empty())
    {
        if (bytes.front() == '-')
        {
            if (x != size.x || y + 6 >= size.y)
            {
                return std::nullopt;
            }
            x = 0;
            y += 6;
            bytes.remove_prefix(1);
            continue;
        }

        Gint count = 1;
        if (bytes.front() == '!')
        {
            bytes.remove_prefix(1);
            const std::from_chars_result repeat = std::from_chars(bytes.data(),
                bytes.data() + bytes.size(), count);
            if (repeat.ec != std::errc{} || count <= 0)
            {
                return std::nullopt;
            }
            bytes.remove_prefix(static_cast<std::size_t>(repeat.ptr - bytes.data()));
        }
        if (bytes.empty() || bytes.front() < '?' || bytes.front() > '~' || count > size.x - x)
        {
            return std::nullopt;
        }
        const Gint dots = bytes.front() - '?';
        for (Gint column = x; column < x + count; ++column)
        {
            for (Gint row = 0; row < 6 && y + row < size.y; ++row)
            {
                if (dots & (1 << row))
                {
                    page.mark(column, y + row);
                }
            }
        }
        x += count;
        bytes.remove_prefix(1);
    }
    if (x != size.x || y != size.y - 6)
    {
        return std::nullopt;
    }
    return page;
}

class TestLa34Drawing : public TestLa34
{
protected:
    void openPrinter()
    {
        ASSERT_EQ(GERROR_NONE, open());
        activate();
    }

    std::optional<La34Capture> capture() const { return decodePage(readOutput(path)); }
};

TEST_F(TestLa34Drawing, drawsCirclesAtThePhysicalAspectRatio)
{
    openPrinter();
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint circle[]{{0.5f, 0.5f}, {0.75f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, ggdp(2, circle, GGDP_CIRCLE, nullptr));
    close();

    const std::optional<La34Capture> page = capture();
    ASSERT_TRUE(page);
    const InkBounds &bounds = page->bounds;
    SCOPED_TRACE(testing::PrintToString(bounds));
    const Gint widthDots = bounds.right - bounds.left + 1;
    const Gint heightDots = bounds.bottom - bounds.top + 1;
    const double width = static_cast<double>(widthDots) / gks::la34HorizontalDpi;
    const double height = static_cast<double>(heightDots) / gks::la34VerticalDpi;
    EXPECT_GT(widthDots, heightDots);
    EXPECT_NEAR(4.0, width, 0.05);
    EXPECT_NEAR(width, height, 0.05);
}

TEST_F(TestLa34Drawing, clipsMarksToThePage)
{
    openPrinter();
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(64));

    ASSERT_EQ(GERROR_NONE, line({0, 0}, {1, 0}));
    close();

    const std::optional<La34Capture> page = capture();
    ASSERT_TRUE(page);
    EXPECT_TRUE(page->printed(gks::la34Dots.x / 2, gks::la34Dots.y - 1));
}

TEST_F(TestLa34Drawing, convertsOnlyDarkColorsToInk)
{
    openPrinter();
    Gcobundl light{0.9f, 0.9f, 0.9f};
    Gcobundl dark{0.1f, 0.1f, 0.1f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &light));
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &dark));
    Grect area{{0, 1}, {1, 0}};
    Gidim size{2, 1};
    Gint colors[]{2, 3};

    ASSERT_EQ(GERROR_NONE, gcellarray(&area, &size, colors));
    close();

    const std::optional<La34Capture> page = capture();
    ASSERT_TRUE(page);
    EXPECT_FALSE(page->printed(gks::la34Dots.x / 4, 500));
    EXPECT_TRUE(page->printed(3 * gks::la34Dots.x / 4, 500));
}

TEST_F(TestLa34Drawing, matchesDirectAndReplayedPages)
{
    const std::string metafile = path + ".gksm";
    const std::string replay = path + ".replay";
    openPrinter();
    constexpr Gint recorder = 2;
    ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(recorder));
    ASSERT_EQ(GERROR_NONE, line({0.1f, 0.1f}, {0.9f, 0.85f}));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(recorder));
    ASSERT_EQ(GERROR_NONE, gclosews(recorder));
    close();
    ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_INPUT));
    ASSERT_EQ(GERROR_NONE, open(replay));
    activate();

    Ggksmit item{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(recorder, &item));
    while (item.type != 0)
    {
        std::vector<Gchar> record(item.length);
        ASSERT_EQ(GERROR_NONE, greadgksm(recorder, item.length, record.data()));
        ASSERT_EQ(GERROR_NONE, ginterpret(&item, record.data()));
        ASSERT_EQ(GERROR_NONE, ggetgksm(recorder, &item));
    }
    close();
    ASSERT_EQ(GERROR_NONE, gclosews(recorder));

    const std::string direct = readOutput(path);
    const std::string played = readOutput(replay);
    ASSERT_FALSE(direct.empty());
    ASSERT_EQ(direct.size(), played.size());
    const std::pair<std::string::const_iterator, std::string::const_iterator> different =
        std::mismatch(direct.begin(), direct.end(), played.begin());
    EXPECT_EQ(direct.size(), static_cast<std::size_t>(different.first - direct.begin()));
}

class TestLa34Clear : public TestLa34, public testing::WithParamInterface<Gclrflag>
{
};

TEST_P(TestLa34Clear, keepsEmptyPicturesOffPaper)
{
    ASSERT_EQ(GERROR_NONE, open());

    const Gint status = gclearws(wsId, GetParam());
    close();

    EXPECT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0u, std::filesystem::file_size(path));
}

INSTANTIATE_TEST_SUITE_P(ClearFlags, TestLa34Clear, testing::Values(GALWAYS, GCONDITIONALLY));

TEST_F(TestLa34Drawing, keepsRepeatedUpdatesFromPrinting)
{
    openPrinter();
    ASSERT_EQ(GERROR_NONE, line({0.25f, 0.25f}, {0.75f, 0.25f}));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(0u, std::filesystem::file_size(path));
}

TEST_F(TestLa34Drawing, printsAClearedPictureOnlyOnce)
{
    openPrinter();
    ASSERT_EQ(GERROR_NONE, line({0.25f, 0.25f}, {0.75f, 0.25f}));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    close();

    EXPECT_TRUE(capture());
}

TEST_F(TestLa34Drawing, printsThePendingPictureAtClose)
{
    openPrinter();
    ASSERT_EQ(GERROR_NONE, line({0.25f, 0.25f}, {0.75f, 0.25f}));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    close();

    EXPECT_TRUE(capture());
}

struct PrinterSerialCall
{
    std::string port;
    std::string bytes;
    gks::PrinterFlow flow = gks::PrinterFlow::None;
    std::size_t writes = 0;
    bool fail = false;
};

class ScriptedPrinterPort : public gks::TerminalByteSink
{
public:
    explicit ScriptedPrinterPort(PrinterSerialCall &call) : call(call) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        ++call.writes;
        if (call.fail && call.writes > 1)
        {
            return {0, true};
        }
        const std::size_t count = std::min<std::size_t>(bytes.size(), call.fail ? 8 : 4096);
        call.bytes.append(bytes.substr(0, count));
        return {count, false};
    }

private:
    PrinterSerialCall &call;
};

class TestLivePrinter : public TestLa34Drawing, public testing::WithParamInterface<Gint>
{
protected:
    std::unique_ptr<gks::Workstation> openPort(std::string_view address)
    {
        const gks::PrinterSerialOpener opener = [this](std::string_view port,
            gks::PrinterFlow flow, bool eightBit)
        {
            call.port = port;
            call.flow = flow;
            EXPECT_EQ(GetParam() == GWSTYPE_MX80, eightBit);
            return std::make_unique<ScriptedPrinterPort>(call);
        };
        const std::string connection(address);
        return GetParam() == GWSTYPE_MX80
            ? gks::openMx80WithSerial(connection.c_str(), opener)
            : gks::openLa34WithSerial(connection.c_str(), opener);
    }

    void draw(gks::Workstation &printer)
    {
        printer.polyline({{10, 10}, {20, 10}}, identity, GLN_SOLID, 1, 1, nullptr);
    }

    const Gtran identity{{0, 100, 0, 100}, {0, 100, 0, 100}};
    PrinterSerialCall call;
};

TEST_P(TestLivePrinter, passesConfiguredFlowToTheSerialPort)
{
    const std::unique_ptr<gks::Workstation> printer = openPort("serial:rtscts:COM16");

    ASSERT_TRUE(printer);
    EXPECT_EQ("COM16", call.port);
    EXPECT_EQ(gks::PrinterFlow::RtsCts, call.flow);
}

TEST_P(TestLivePrinter, emitsExactlyTheCapturedPageToSerial)
{
    const std::unique_ptr<gks::Workstation> printer = openPort("serial:xonxoff:COM16");
    ASSERT_TRUE(printer);
    draw(*printer);
    const std::unique_ptr<gks::Workstation> capture = openPort(path);
    ASSERT_TRUE(capture);
    draw(*capture);
    ASSERT_TRUE(capture->close());

    const bool closed = printer->close();

    EXPECT_TRUE(closed);
    EXPECT_EQ(readOutput(path), call.bytes);
}

TEST_P(TestLivePrinter, stopsSerialOutputAfterAnInterruptedPage)
{
    call.fail = true;
    const std::unique_ptr<gks::Workstation> printer = openPort("serial:none:COM16");
    ASSERT_TRUE(printer);
    draw(*printer);

    const bool cleared = printer->clear(GALWAYS);
    const bool closed = printer->close();

    EXPECT_FALSE(cleared);
    EXPECT_FALSE(closed);
    EXPECT_EQ(2u, call.writes);
}

TEST_P(TestLivePrinter, rejectsUnrecognizedSerialFlowWithoutOpeningTheEndpoint)
{
    const std::unique_ptr<gks::Workstation> printer = openPort("serial:unrecognized:COM16");

    EXPECT_FALSE(printer);
    EXPECT_TRUE(call.port.empty());
}

INSTANTIATE_TEST_SUITE_P(Printer, TestLivePrinter, testing::Values(GWSTYPE_LA34, GWSTYPE_MX80),
    [](const testing::TestParamInfo<Gint> &info) { return info.param == GWSTYPE_LA34 ? "LA34" : "MX80"; });

struct WriteState
{
    std::size_t limit;
    std::size_t calls = 0;
    std::string accepted;
};

class La34ShortSink : public gks::TerminalByteSink
{
public:
    explicit La34ShortSink(WriteState &state) : state(state) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        ++state.calls;
        const std::size_t count = std::min(bytes.size(), state.limit - state.accepted.size());
        state.accepted.append(bytes.substr(0, count));
        return {count, count == 0};
    }

private:
    WriteState &state;
};

enum class WriteStage { GraphicsEntry, GraphicsData, PageFinish };

class TestLa34Write : public TestLa34Drawing, public testing::WithParamInterface<WriteStage>
{
protected:
    void openScripted()
    {
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openLa34WithSink(std::make_unique<La34ShortSink>(state));
        });
        const Gint result = open();
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
        activate();
        ASSERT_EQ(GERROR_NONE, line({0.25f, 0.25f}, {0.75f, 0.25f}));
    }

    WriteState state{};
};

TEST_P(TestLa34Write, surfacesAPartialPageWithoutReprintingIt)
{
    openPrinter();
    ASSERT_EQ(GERROR_NONE, line({0.25f, 0.25f}, {0.75f, 0.25f}));
    close();
    const std::string complete = readOutput(path);
    ASSERT_TRUE(decodePage(complete));
    switch (GetParam())
    {
    case WriteStage::GraphicsEntry:
        state.limit = 2;
        break;
    case WriteStage::GraphicsData:
        state.limit = 10;
        break;
    case WriteStage::PageFinish:
        state.limit = complete.size() - 1;
        break;
    }
    openScripted();

    const Gint cleared = gclearws(wsId, GALWAYS);
    const Gint updated = gupdatews(wsId, GPERFORM);
    const Gint retried = gclearws(wsId, GALWAYS);
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    active = false;
    const Gint closed = gclosews(wsId);
    opened = false;

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, cleared);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, updated);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, retried);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closed);
    EXPECT_EQ(2u, state.calls);
    EXPECT_EQ(complete.substr(0, state.limit), state.accepted);
}

INSTANTIATE_TEST_SUITE_P(PartialWrite, TestLa34Write, testing::Values(
    WriteStage::GraphicsEntry, WriteStage::GraphicsData, WriteStage::PageFinish),
    [](const testing::TestParamInfo<WriteStage> &info)
    {
        switch (info.param)
        {
        case WriteStage::GraphicsEntry:
            return "GraphicsEntry";
        case WriteStage::GraphicsData:
            return "GraphicsData";
        case WriteStage::PageFinish:
            return "PageFinish";
        }
        return "Unknown";
    });
}

#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/mx80.h>

#include <TestGKSOpen.h>
#include <terminal_capture.h>
#include <gks/file_escapes.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace
{
class TestImpactPrinterForms : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestImpactPrinterForms() : TestTerminalCapture(GetParam()) {}

    template<typename Record>
    Gint setPage(Gint escape, const Record &request)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(escape, &input, 0, nullptr, nullptr);
    }

    void printLine()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Gpoint stroke[]{{0.1f, 0.25f}, {0.8f, 0.25f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, stroke));
        ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    }
};

TEST_P(TestImpactPrinterForms, acceptsPlacementWithinTheDeclaredForm)
{
    ASSERT_EQ(GERROR_NONE, setPage(GESC_SET_PAGE_SIZE, Gpagesize{540, 720}));

    const Gint status = setPage(GESC_SET_PAGE_PLACEMENT, Gpageplacement{72, 72, 288, 432});

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_P(TestImpactPrinterForms, rejectsPlacementPastThePaperEdge)
{
    ASSERT_EQ(GERROR_NONE, setPage(GESC_SET_PAGE_SIZE, Gpagesize{540, 720}));

    const Gint status = setPage(GESC_SET_PAGE_PLACEMENT, Gpageplacement{72, 72, 500, 640});

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

TEST_P(TestImpactPrinterForms, usesTheModelsDocumentedFormOwnership)
{
    ASSERT_EQ(GERROR_NONE, setPage(GESC_SET_PAGE_SIZE, Gpagesize{540, 720}));

    ASSERT_NO_FATAL_FAILURE(printLine());

    const terminal_test::TerminalBytes result = readOutput();
    const std::string selected("\x1b" "C\0\x0a", 4);
    EXPECT_EQ(GetParam() == GWSTYPE_MX80, result.bytes.find(selected) == 0);
    EXPECT_EQ('\f', result.bytes.back());
}

INSTANTIATE_TEST_SUITE_P(Printers, TestImpactPrinterForms,
    testing::Values(GWSTYPE_MX80, GWSTYPE_LA34));

class TestMx80 : public TestGKSOpen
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

    Gint open(const std::string &prefix = {})
    {
        return openPath(prefix + path);
    }

    Gint openPath(const std::string &connection)
    {
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_MX80);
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

    static void line(Gpoint first, Gpoint last)
    {
        Gpoint points[]{first, last};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    static std::string readOutput(const std::string &name)
    {
        std::ifstream stream(name, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    static constexpr Gint wsId = 17;
    std::string path;
    bool opened = false;
    bool active = false;
};

TEST_F(TestMx80, registersAsOutputOnly)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_MX80, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestMx80, inquiresTheDefaultPrintableArea)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_MX80, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.2032f, size.device.x);
    EXPECT_FLOAT_EQ(0.2794f, size.device.y);
    EXPECT_EQ(480, size.raster.x);
    EXPECT_EQ(792, size.raster.y);
}

struct DensityCase
{
    const char *name;
    const char *prefix;
    gks::Mx80Density density;
    Gint columns;
    Gint horizontalDpi;
};

class TestMx80Density : public TestMx80, public testing::WithParamInterface<DensityCase>
{
};

TEST_P(TestMx80Density, selectsTheDensityFromTheConnection)
{
    const DensityCase &profile = GetParam();
    const std::string connection = std::string(profile.prefix) + path;

    const std::optional<gks::Mx80Connection> parsed = gks::parseMx80Connection(connection);

    ASSERT_TRUE(parsed);
    EXPECT_EQ(profile.density, parsed->density);
    EXPECT_EQ(path, parsed->transport);
}

TEST_P(TestMx80Density, opensThePrinterCapture)
{
    const Gint status = open(GetParam().prefix);

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_P(TestMx80Density, describesTheNativeDotGrid)
{
    const gks::Mx80Profile profile = gks::mx80Profile(GetParam().density);

    EXPECT_EQ(GetParam().columns, profile.dots.x);
    EXPECT_EQ(792, profile.dots.y);
    EXPECT_EQ(GetParam().horizontalDpi, profile.horizontalDpi);
    EXPECT_EQ(72, profile.verticalDpi);
}

INSTANTIATE_TEST_SUITE_P(TypeII, TestMx80Density, testing::Values(
    DensityCase{"Default", "", gks::Mx80Density::Normal, 480, 60},
    DensityCase{"Normal", "density=normal:", gks::Mx80Density::Normal, 480, 60},
    DensityCase{"Double", "density=double:", gks::Mx80Density::Double, 960, 120}),
    [](const testing::TestParamInfo<DensityCase> &info) { return info.param.name; });

struct BandCase
{
    const char *name;
    gks::Mx80Density density;
    Gint columns;
    char command;
    unsigned low;
    unsigned high;
};

constexpr BandCase normalBand{"Normal", gks::Mx80Density::Normal, 480, 'K', 0xe0, 0x01};
constexpr BandCase doubleBand{"Double", gks::Mx80Density::Double, 960, 'L', 0xc0, 0x03};

void PrintTo(const BandCase &profile, std::ostream *output)
{
    *output << profile.name << " density, " << profile.columns << " columns";
}

class TestMx80Band : public testing::TestWithParam<BandCase>
{
protected:
    static unsigned byte(const std::string &stream, std::size_t index)
    {
        return static_cast<unsigned char>(stream.at(index));
    }
};

TEST_P(TestMx80Band, encodesTheMaximumWidthInLittleEndianOrder)
{
    const BandCase &profile = GetParam();
    const std::string ink(profile.columns, '\1');

    const std::optional<std::string> band = gks::encodeMx80Band(profile.density,
        profile.columns, 1, ink);

    ASSERT_TRUE(band);
    ASSERT_EQ(static_cast<std::size_t>(profile.columns) + 4, band->size());
    EXPECT_EQ(0x1bu, byte(*band, 0));
    EXPECT_EQ(profile.command, (*band)[1]);
    EXPECT_EQ(profile.low, byte(*band, 2));
    EXPECT_EQ(profile.high, byte(*band, 3));
    EXPECT_EQ(0x80u, byte(*band, band->size() - 1));
}

TEST_P(TestMx80Band, rejectsABandPastTheDensityLimit)
{
    const BandCase &profile = GetParam();
    const std::string ink(profile.columns + 1, '\1');

    const std::optional<std::string> band = gks::encodeMx80Band(profile.density,
        profile.columns + 1, 1, ink);

    EXPECT_FALSE(band);
}

TEST_P(TestMx80Band, packsAnAsymmetricPartialBandFromTheTop)
{
    const BandCase &profile = GetParam();
    const std::string ink{"\0\0\1"
                          "\1\0\0"
                          "\0\1\0"
                          "\1\0\1"
                          "\0\0\0", 15};

    const std::optional<std::string> band = gks::encodeMx80Band(profile.density, 3, 5, ink);

    ASSERT_TRUE(band);
    EXPECT_EQ(0x50u, byte(*band, 4));
    EXPECT_EQ(0x20u, byte(*band, 5));
    EXPECT_EQ(0x90u, byte(*band, 6));
}

INSTANTIATE_TEST_SUITE_P(BitImage, TestMx80Band, testing::Values(
    normalBand, doubleBand),
    [](const testing::TestParamInfo<BandCase> &info) { return info.param.name; });

TEST(TestMx80BandValidation, rejectsAnIncompleteRaster)
{
    const std::optional<std::string> band = gks::encodeMx80Band(gks::Mx80Density::Normal, 2, 2, "ijk");

    EXPECT_FALSE(band);
}

TEST(TestMx80Page, selectsEightDotLineSpacing)
{
    const std::string ink(1, '\1');

    const std::optional<std::string> page = gks::encodeMx80Page(gks::Mx80Density::Normal, {1, 1}, ink);

    ASSERT_TRUE(page);
    EXPECT_EQ(std::string("\x1b" "A\x08\r"), page->substr(0, 4));
}

TEST(TestMx80Page, advancesThroughABlankBandToTheShortFinalBand)
{
    std::string ink(17, '\0');
    ink.front() = '\1';
    ink.back() = '\1';
    constexpr char expected[] = "\x1b" "A\x08\r"
        "\x1b" "K\x01\x00\x80\r\n"
        "\x1b" "K\x01\x00\x00\r\n"
        "\x1b" "K\x01\x00\x80\r\f";

    const std::optional<std::string> page = gks::encodeMx80Page(gks::Mx80Density::Normal, {1, 17}, ink);

    ASSERT_TRUE(page);
    ASSERT_EQ(sizeof(expected) - 1, page->size());
    for (std::size_t index = 0; index < page->size(); ++index)
    {
        EXPECT_EQ(static_cast<unsigned char>(expected[index]), static_cast<unsigned char>((*page)[index]))
            << "Byte " << index << " in the three-band page";
    }
}

TEST(TestMx80Page, rejectsAPagePastTheFormLimit)
{
    const std::string ink(793, '\1');

    const std::optional<std::string> page = gks::encodeMx80Page(gks::Mx80Density::Normal, {1, 793}, ink);

    EXPECT_FALSE(page);
}

struct InkBounds
{
    Gint left;
    Gint top;
    Gint right;
    Gint bottom;
};

void PrintTo(const InkBounds &bounds, std::ostream *output)
{
    *output << "left " << bounds.left << ", top " << bounds.top
            << ", right " << bounds.right << ", bottom " << bounds.bottom;
}

struct Mx80Capture
{
    Gint width;
    Gint rows;
    std::string ink;

    bool printed(Gint x, Gint y) const
    {
        return ink.at(static_cast<std::size_t>(y) * width + x) != '\0';
    }

    InkBounds bounds() const
    {
        InkBounds result{width, rows, -1, -1};
        for (Gint y = 0; y < rows; ++y)
        {
            for (Gint x = 0; x < width; ++x)
            {
                if (printed(x, y))
                {
                    result.left = std::min(result.left, x);
                    result.top = std::min(result.top, y);
                    result.right = std::max(result.right, x);
                    result.bottom = std::max(result.bottom, y);
                }
            }
        }
        return result;
    }
};

std::optional<Mx80Capture> decodePage(std::string_view bytes, const BandCase &profile,
    bool first = true)
{
    const std::string_view setup = first ? "\x1b" "A\x08\r" : "";
    if (bytes.substr(0, setup.size()) != setup)
    {
        return std::nullopt;
    }
    bytes.remove_prefix(setup.size());
    Mx80Capture page{profile.columns, 0, {}};
    for (;;)
    {
        const std::size_t width = static_cast<std::size_t>(profile.columns);
        if (bytes.size() < width + 6 || bytes[0] != '\x1b' || bytes[1] != profile.command
            || static_cast<unsigned char>(bytes[2]) != profile.low
            || static_cast<unsigned char>(bytes[3]) != profile.high || bytes[width + 4] != '\r')
        {
            return std::nullopt;
        }
        for (Gint row = 0; row < 8; ++row)
        {
            for (std::size_t column = 0; column < width; ++column)
            {
                const unsigned char pins = static_cast<unsigned char>(bytes[4 + column]);
                page.ink.push_back((pins & (0x80 >> row)) != 0);
            }
        }
        page.rows += 8;
        const char advance = bytes[width + 5];
        bytes.remove_prefix(width + 6);
        if (advance == '\f')
        {
            return bytes.empty() ? std::optional<Mx80Capture>(std::move(page)) : std::nullopt;
        }
        if (advance != '\n')
        {
            return std::nullopt;
        }
    }
}

class TestMx80Drawing : public TestMx80, public testing::WithParamInterface<BandCase>
{
protected:
    void openPrinter()
    {
        ASSERT_EQ(GERROR_NONE, open(GetParam().density == gks::Mx80Density::Double
            ? "density=double:" : "density=normal:"));
        activate();
    }

    std::optional<Mx80Capture> capture() const
    {
        return decodePage(readOutput(path), GetParam());
    }
};

TEST_P(TestMx80Drawing, drawsCirclesAtThePhysicalAspectRatio)
{
    openPrinter();
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint circle[]{{0.5f, 0.5f}, {0.75f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, ggdp(2, circle, GGDP_CIRCLE, nullptr));
    close();

    const std::optional<Mx80Capture> page = capture();
    ASSERT_TRUE(page);
    const InkBounds bounds = page->bounds();
    SCOPED_TRACE(testing::PrintToString(bounds));
    ASSERT_GE(bounds.bottom, bounds.top);
    ASSERT_GE(bounds.right, bounds.left);
    const gks::Mx80Profile profile = gks::mx80Profile(GetParam().density);
    const double width = (bounds.right - bounds.left + 1.0) / profile.horizontalDpi;
    const double height = (bounds.bottom - bounds.top + 1.0) / profile.verticalDpi;
    EXPECT_NEAR(4.0, width, 0.05);
    EXPECT_NEAR(width, height, 0.05);
}

TEST_P(TestMx80Drawing, clipsMarksToThePage)
{
    openPrinter();
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(64));

    line({0, 0}, {1, 0});
    close();

    const std::optional<Mx80Capture> page = capture();
    ASSERT_TRUE(page);
    EXPECT_EQ(GetParam().columns, page->width);
    EXPECT_EQ(792, page->rows);
    EXPECT_TRUE(page->printed(page->width / 2, page->rows - 1));
}

TEST_P(TestMx80Drawing, convertsOnlyDarkColorsToInk)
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

    const std::optional<Mx80Capture> page = capture();
    ASSERT_TRUE(page);
    EXPECT_FALSE(page->printed(page->width / 4, 500));
    EXPECT_TRUE(page->printed(3 * page->width / 4, 500));
}

INSTANTIATE_TEST_SUITE_P(PrintDensity, TestMx80Drawing, testing::Values(
    normalBand, doubleBand),
    [](const testing::TestParamInfo<BandCase> &info) { return info.param.name; });

TEST_F(TestMx80, matchesDirectAndReplayedPages)
{
    const std::string metafile = path + ".gksm";
    const std::string replay = path + ".replay";
    ASSERT_EQ(GERROR_NONE, open());
    activate();
    constexpr Gint recorder = 2;
    ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(recorder));
    line({0.1f, 0.1f}, {0.9f, 0.85f});
    ASSERT_EQ(GERROR_NONE, gdeactivatews(recorder));
    ASSERT_EQ(GERROR_NONE, gclosews(recorder));
    close();
    ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_INPUT));
    ASSERT_EQ(GERROR_NONE, openPath(replay));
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

TEST_F(TestMx80, clearsEachNonemptyPictureAsASeparatePage)
{
    ASSERT_EQ(GERROR_NONE, open());
    activate();
    line({0.25f, 0.25f}, {0.75f, 0.25f});

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    line({0.25f, 0.75f}, {0.75f, 0.75f});
    close();

    const std::string bytes = readOutput(path);
    constexpr std::size_t bandBytes = 480 + 6;
    constexpr std::size_t rasterBytes = bandBytes * (792 / 8);
    constexpr std::size_t firstPageBytes = 4 + rasterBytes;
    ASSERT_EQ(firstPageBytes + rasterBytes, bytes.size());
    const std::string_view output(bytes);
    const std::optional<Mx80Capture> first = decodePage(output.substr(0, firstPageBytes), normalBand);
    const std::optional<Mx80Capture> second = decodePage(output.substr(firstPageBytes), normalBand, false);
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    const InkBounds earlier = first->bounds();
    const InkBounds later = second->bounds();
    SCOPED_TRACE(testing::PrintToString(earlier));
    SCOPED_TRACE(testing::PrintToString(later));
    ASSERT_GE(earlier.bottom, earlier.top);
    ASSERT_GE(later.bottom, later.top);
    EXPECT_LT(later.bottom, earlier.top);
}

TEST_F(TestMx80, keepsRepeatedUpdatesFromPrinting)
{
    ASSERT_EQ(GERROR_NONE, open());
    activate();
    line({0.25f, 0.25f}, {0.75f, 0.25f});

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(0u, std::filesystem::file_size(path));
}

class TestMx80Clear : public TestMx80, public testing::WithParamInterface<Gclrflag>
{
};

TEST_P(TestMx80Clear, keepsAnEmptyPictureOffPaper)
{
    ASSERT_EQ(GERROR_NONE, open());

    const Gint status = gclearws(wsId, GetParam());
    close();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0u, std::filesystem::file_size(path));
}

INSTANTIATE_TEST_SUITE_P(ClearFlags, TestMx80Clear,
    testing::Values(GALWAYS, GCONDITIONALLY));

struct Mx80WriteState
{
    bool fail = false;
    std::size_t calls = 0;
    std::string accepted;
};

class Mx80ShortSink : public gks::TerminalByteSink
{
public:
    explicit Mx80ShortSink(Mx80WriteState &state) : state(state) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        ++state.calls;
        if (state.fail && state.calls > 1)
        {
            return {0, true};
        }
        const std::size_t count = std::min(bytes.size(), state.fail ? std::size_t{5} : std::size_t{4096});
        state.accepted.append(bytes.substr(0, count));
        return {count, false};
    }

private:
    Mx80WriteState &state;
};

class TestMx80Write : public TestMx80
{
protected:
    void openScripted()
    {
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openMx80WithSink(std::make_unique<Mx80ShortSink>(state),
                gks::Mx80Density::Normal);
        });
        const Gint status = open();
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        activate();
        line({0.25f, 0.25f}, {0.75f, 0.25f});
    }

    Mx80WriteState state;
};

TEST_F(TestMx80Write, finishesAPageAcrossShortWrites)
{
    openScripted();

    close();

    EXPECT_GT(state.calls, 1u);
    EXPECT_TRUE(decodePage(state.accepted, normalBand));
}

TEST_F(TestMx80Write, neverRetriesAfterAnAmbiguousPartialPage)
{
    state.fail = true;
    openScripted();

    const Gint clear = gclearws(wsId, GALWAYS);
    const Gint update = gupdatews(wsId, GPERFORM);
    const Gint retry = gclearws(wsId, GALWAYS);
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    active = false;
    const Gint closed = gclosews(wsId);
    opened = false;

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, clear);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, update);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, retry);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closed);
    EXPECT_EQ(2u, state.calls);
    EXPECT_EQ(5u, state.accepted.size());
}

class TestMx80NativeLabel : public testing::Test
{
protected:
    void SetUp() override
    {
        workstation = gks::openMx80WithSink(std::make_unique<Mx80ShortSink>(state),
            gks::Mx80Density::Normal, true);
        ASSERT_TRUE(workstation);
    }

    gks::Text label{{24, 1304}, {15, 0}, {0, 15}, "ABC", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    const Gtran coordinates{{0, 960, 0, 1320}, {0, 960, 0, 1320}};
    Mx80WriteState state;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestMx80NativeLabel, writesAPicaLabelAndKeepsOtherBandsAsGraphics)
{
    workstation->drawText(label, coordinates);
    workstation->polyline({{30, 1200}, {50, 1210}}, coordinates, GLN_SOLID, 1, 1, nullptr);

    ASSERT_TRUE(workstation->close());

    EXPECT_NE(std::string::npos, state.accepted.find("  ABC\r\n\n"));
    EXPECT_NE(std::string::npos, state.accepted.find("\x1bK"));
}

TEST_F(TestMx80NativeLabel, usesRasterTextWhenLaterInkSharesItsBand)
{
    workstation->drawText(label, coordinates);
    workstation->polyline({{120, 1305}, {140, 1305}}, coordinates, GLN_SOLID, 1, 1, nullptr);

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ(std::string::npos, state.accepted.find("  ABC"));
}

TEST_F(TestMx80NativeLabel, reportsTheTenCharacterPerInchAdvance)
{
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(60, extent.concat.x);
}

TEST_F(TestMx80, rejectsAnUnsupportedDensity)
{
    const Gint status = open("density=quad:");

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

TEST_F(TestMx80, rejectsAMissingTransport)
{
    const std::optional<gks::Mx80Connection> parsed = gks::parseMx80Connection("density=double:");

    EXPECT_FALSE(parsed);
}
}

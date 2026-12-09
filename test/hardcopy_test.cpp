#include <TestGKSOpen.h>
#include <error.h>

#include <gks/hardcopy.h>
#include <gks/hp2393a.h>
#include <gks/hp2397a.h>
#include <gks/hp2623a.h>
#include <gks/hp2627a.h>
#include <gks/hp2648a.h>
#include <gks/regis.h>
#include <gks/workstation.h>
#include <gks/tek4014.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <algorithm>
#include <ostream>
#include <string>
#include <vector>

namespace
{
Gint requestHardcopy(Gint workstation, const Ghardcopy &request,
    Ghardcopyresult *result = nullptr, Gint *size = nullptr)
{
    Gescin input{};
    input.workstation = {workstation, &request, sizeof(request)};
    Gescout output{};
    output.extension = result;
    return gescape(GESC_DISPLAY_HARDCOPY, &input, result ? sizeof(*result) : 0,
        result ? &output : nullptr, size);
}

class HardcopyRecorder : public gks::Workstation, public gks::PhysicalHardcopy
{
public:
    GError validateHardcopy([[maybe_unused]] const Ghardcopy &request) const override
    {
        return supported ? GERROR_NONE : GERROR_ESCAPE_NOT_SUPPORTED;
    }

    bool update() override
    {
        events.push_back("update");
        return true;
    }

    GError hardcopy(const Ghardcopy &request, Ghardcopyresult &result) override
    {
        events.push_back("copy");
        last = request;
        result.completion = GHC_COMPLETED;
        return GERROR_NONE;
    }

    bool supported = true;
    Ghardcopy last{};
    std::vector<std::string> events;
};

class TestPhysicalHardcopy : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<HardcopyRecorder> recorder = std::make_unique<HardcopyRecorder>();
            backend = recorder.get();
            return recorder;
        });
        const Gint status = gopenws(wsId, "hardcopy-recorder", GWSTYPE_TEK4105);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
    }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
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

    Gint copy(Ghardcopyresult *result = nullptr, Gint *size = nullptr)
    {
        return requestHardcopy(wsId, request, result, size);
    }

    static constexpr Gint wsId = 17;
    HardcopyRecorder *backend = nullptr;
    Ghardcopy request{{2, 5}, {4, 3}, GHC_PRINTER, 2};
};

TEST_F(TestPhysicalHardcopy, flushesPendingOutputBeforeCopying)
{
    backend->events.clear();

    ASSERT_EQ(GERROR_NONE, copy());

    EXPECT_EQ((std::vector<std::string>{"update", "copy"}), backend->events);
}

TEST_F(TestPhysicalHardcopy, forwardsTheQualifiedRegion)
{
    ASSERT_EQ(GERROR_NONE, copy());

    EXPECT_EQ(2, backend->last.upperLeft.x);
    EXPECT_EQ(5, backend->last.upperLeft.y);
    EXPECT_EQ(4, backend->last.dimensions.x);
    EXPECT_EQ(3, backend->last.dimensions.y);
}

TEST_F(TestPhysicalHardcopy, returnsTheBackendCompletion)
{
    Ghardcopyresult result{};
    Gint size = 0;

    ASSERT_EQ(GERROR_NONE, copy(&result, &size));

    EXPECT_EQ(GHC_COMPLETED, result.completion);
    EXPECT_EQ(sizeof(result), size);
}

TEST_F(TestPhysicalHardcopy, rejectsAnOutOfBoundsRegionBeforeCopying)
{
    request.upperLeft.y = 1;
    backend->events.clear();

    const Gint status = copy();

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_TRUE(backend->events.empty());
}

TEST_F(TestPhysicalHardcopy, skipsOutputWhenTheDestinationIsUnsupported)
{
    backend->supported = false;
    backend->events.clear();

    const Gint status = copy();

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);
    EXPECT_TRUE(backend->events.empty());
}

TEST_F(TestPhysicalHardcopy, doesNotRepeatTheCopyOnSegmentRedraw)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, copy());
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    backend->events.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ(0, std::count(backend->events.begin(), backend->events.end(), "copy"));
}

class TestTekStorageHardcopy : public TestGKSOpen, public testing::WithParamInterface<Gwstype>
{
protected:
    void open(bool copier = true)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            return gks::openTek4014WithSink(std::move(sink), GetParam(),
                gks::TekGinTerminator::Cr, copier);
        });
        const Gint status = gopenws(wsId, nullptr, GetParam());
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        terminal->output.clear();
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (terminal)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    Gint copy(Ghardcopyresult &result)
    {
        const Ghardcopy request{{}, {}, GHC_STORAGE_COPIER, 1};
        return requestHardcopy(wsId, request, &result);
    }

    static constexpr Gint wsId = 17;
    RequestByteStream *terminal = nullptr;
};

TEST_P(TestTekStorageHardcopy, reportsTheCompletionAvailableOnTheCopierRoute)
{
    ASSERT_NO_FATAL_FAILURE(open());
    terminal->reads = {"$  ", "  \r", "$    \r"};
    const bool confirmed = GetParam() != GWSTYPE_TEK4010;
    Ghardcopyresult result{};

    ASSERT_EQ(GERROR_NONE, copy(result));

    const terminal_test::TerminalBytes expected{confirmed
        ? "\x1f\x1b\x05\x1b\x17\x1b\x05\x1f" : "\x1f\x1b\x05\x1b\x17"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{terminal->output}));
    EXPECT_EQ(confirmed ? GHC_COMPLETED : GHC_SUBMITTED, result.completion);
}

TEST_P(TestTekStorageHardcopy, leavesTheCopierIdleWhenItReportsNotReady)
{
    ASSERT_NO_FATAL_FAILURE(open());
    terminal->reads = {"4    \r"};
    Ghardcopyresult result{};

    const Gint status = copy(result);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1b\x17"));
}

TEST_P(TestTekStorageHardcopy, requiresAnInstalledCopier)
{
    ASSERT_NO_FATAL_FAILURE(open(false));
    Ghardcopyresult result{};

    const Gint status = copy(result);

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);
    EXPECT_TRUE(terminal->output.empty());
}

TEST_P(TestTekStorageHardcopy, locatesAfterHardcopy)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    terminal->reads = {"$    \r"};
    if (GetParam() != GWSTYPE_TEK4010)
    {
        terminal->reads.push_back("$    \r");
    }
    Ghardcopyresult result{};
    ASSERT_EQ(GERROR_NONE, copy(result));
    terminal->reads.push_back("a((((\r");
    Gqloc locator{};

    const Gint status = greqloc(wsId, 1, &locator);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, locator.status);
}

INSTANTIATE_TEST_SUITE_P(StorageModels, TestTekStorageHardcopy,
    testing::Values(GWSTYPE_TEK4010, GWSTYPE_TEK4014, GWSTYPE_TEK4014_ENHANCED));

class TestTekRasterHardcopy : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTekRasterHardcopy() : TestTerminalCapture(GetParam()) {}

    const Ghardcopy colorScreen{{}, {}, GHC_COLOR_COPIER, 1, GHC_POSITIVE, {}, 2};
};

TEST_P(TestTekRasterHardcopy, selectsTheColorCopierAndThePositiveWholeScreenMode)
{
    const std::size_t before = readOutput().bytes.size();
    Ghardcopyresult result{GHC_COMPLETED};

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, colorScreen, &result));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bQD2\x1bKH2"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
    EXPECT_EQ(GHC_SUBMITTED, result.completion);
}

TEST_P(TestTekRasterHardcopy, reusesTheSameCopierSelection)
{
    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, colorScreen));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, colorScreen));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKH2"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTekRasterHardcopy, rejectsARectangleWithNoNativeCopyEquivalent)
{
    const std::size_t before = readOutput().bytes.size();
    Ghardcopy bounded = colorScreen;
    bounded.upperLeft = {1, 2};
    bounded.dimensions = {2, 2};

    const Gint status = requestHardcopy(wsId, bounded);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

INSTANTIATE_TEST_SUITE_P(ColorModels, TestTekRasterHardcopy,
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4107, GWSTYPE_TEK4205, GWSTYPE_TEK4207,
        GWSTYPE_TEK4208, GWSTYPE_TEK4209, GWSTYPE_TEK4224, GWSTYPE_TEK4225));

class TestTek411xStorageHardcopy : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTek411xStorageHardcopy() : TestTerminalCapture(GetParam()) {}
};

TEST_P(TestTek411xStorageHardcopy, copiesStorageWithoutFixingTheRefreshedPicture)
{
    const Ghardcopy request{{}, {}, GHC_STORAGE_COPIER, 1, GHC_STORAGE_ONLY};
    Ghardcopyresult result{};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request, &result));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKH1"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
    EXPECT_EQ(0, result.pictureChanged);
}

TEST_P(TestTek411xStorageHardcopy, reportsTheEffectOfFixingTheRefreshedPicture)
{
    const Ghardcopy request{{}, {}, GHC_STORAGE_COPIER, 1, GHC_INCLUDE_REFRESH};
    Ghardcopyresult result{};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request, &result));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKH0"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
    EXPECT_EQ(1, result.pictureChanged);
}

TEST_P(TestTek411xStorageHardcopy, requiresAnExplicitStorageContentChoice)
{
    const Ghardcopy request{{}, {}, GHC_STORAGE_COPIER, 1};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = requestHardcopy(wsId, request);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

INSTANTIATE_TEST_SUITE_P(RefreshModels, TestTek411xStorageHardcopy,
    testing::Values(GWSTYPE_TEK4114, GWSTYPE_TEK4116));

class TestTek411xVideoHardcopy : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTek411xVideoHardcopy() : TestTerminalCapture(GetParam()) {}
};

TEST_P(TestTek411xVideoHardcopy, usesTheVideoCopyCodeForPositiveOutput)
{
    const Ghardcopy request{{}, {}, GHC_VIDEO_COPIER, 1, GHC_POSITIVE};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKH2"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

INSTANTIATE_TEST_SUITE_P(VideoModels, TestTek411xVideoHardcopy,
    testing::Values(GWSTYPE_TEK4112, GWSTYPE_TEK4113, GWSTYPE_TEK4115));

class TestTek4115ColorHardcopy : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4115ColorHardcopy() : TestTerminalCapture(GWSTYPE_TEK4115) {}
};

TEST_F(TestTek4115ColorHardcopy, selectsTheDeclaredOption09Interface)
{
    const Ghardcopy request{{}, {}, GHC_COLOR_COPIER, 1, GHC_TEK_OPTION_09};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bQD1\x1bKH0"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestTek4111Hardcopy : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4111Hardcopy() : TestTerminalCapture(GWSTYPE_TEK4111) {}
};

TEST_F(TestTek4111Hardcopy, selectsTheBuiltInColorInterface)
{
    const Ghardcopy request{{}, {}, GHC_COLOR_COPIER, 1};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bQD1\x1bKH0"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestRegisPrinterHardcopy : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestRegisPrinterHardcopy() : TestTerminalCapture(GetParam()) {}

    bool decwriter() const { return GetParam() == GWSTYPE_VT125; }
    Gint pitch() const
    {
        return GetParam() == GWSTYPE_VT330 || GetParam() == GWSTYPE_VT340 ? 1 : 2;
    }
};

TEST_P(TestRegisPrinterHardcopy, routesTheCopyOnlyToThePrinter)
{
    const Ghardcopy request{{}, {}, GHC_PRINTER, 1};
    const std::size_t before = readOutput().bytes.size();
    Ghardcopyresult result{GHC_COMPLETED};

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request, &result));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, bytes.find("\x1b[?0i")) << testing::PrintToString(bytes);
    EXPECT_EQ(std::string::npos, bytes.find("\x1b[?2i")) << testing::PrintToString(bytes);
    EXPECT_EQ(GHC_SUBMITTED, result.completion);
}

TEST_P(TestRegisPrinterHardcopy, copiesTheSelectedNativeRectangle)
{
    Gdspsize display{};
    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GetParam(), &display));
    const Ghardcopy request{{3, display.raster.y - 1}, {4, 3}, GHC_PRINTER, 1};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request));

    const std::string bytes = readOutput().bytes.substr(before);
    const std::string command = "S(H[3,0][6," + std::to_string(3 * pitch() - 1) + "])";
    EXPECT_NE(std::string::npos, bytes.find(command)) << testing::PrintToString(bytes);
}

TEST_P(TestRegisPrinterHardcopy, appliesTheExplicitOffsetToOnlyOneCopy)
{
    const Ghardcopy request{{}, {}, GHC_PRINTER, 1, GHC_SET_PAPER_OFFSET, {4, 7}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request));

    const std::string bytes = readOutput().bytes.substr(before);
    const std::string_view command = decwriter() ? "S(H(P[4,7]))S(H)" : "S(H(P[4,7]))";
    EXPECT_NE(std::string::npos, bytes.find(command)) << testing::PrintToString(bytes);
    EXPECT_EQ(bytes.find("S(H)"), bytes.rfind("S(H)")) << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(DecPrinters, TestRegisPrinterHardcopy,
    testing::Values(GWSTYPE_VT125, GWSTYPE_VT240, GWSTYPE_VT241, GWSTYPE_VT330, GWSTYPE_VT340));

class TestVt240PrinterSize : public terminal_test::TestTerminalCapture
{
protected:
    TestVt240PrinterSize() : TestTerminalCapture(GWSTYPE_VT240) {}
};

TEST_F(TestVt240PrinterSize, selectsExpandedPrinterGraphics)
{
    const Ghardcopy request{{}, {}, GHC_PRINTER, 1, GHC_EXPANDED};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, bytes.find("\x1b[?0i\x1b[?43h")) << testing::PrintToString(bytes);
}

class TestGigiHardcopy : public terminal_test::TestTerminalCapture
{
protected:
    TestGigiHardcopy() : TestTerminalCapture(GWSTYPE_GIGI) {}
};

TEST_F(TestGigiHardcopy, sendsAnUnroutedDescriptorCopyToThePrinter)
{
    const Ghardcopy request{{}, {}, GHC_PRINTER, 1};
    const std::size_t before = readOutput().bytes.size();
    Ghardcopyresult result{GHC_COMPLETED};

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request, &result));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bPp;S(H)\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
    EXPECT_EQ(GHC_SUBMITTED, result.completion);
}

TEST_F(TestGigiHardcopy, copiesTheInclusiveFullWidthBand)
{
    const Ghardcopy request{{0, gks::gigiHeight - 1}, {gks::gigiWidth, 3}, GHC_PRINTER, 1};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bPp;S(H[,0][,5])\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestGigiHardcopy, rejectsAHorizontalCrop)
{
    const Ghardcopy request{{0, gks::gigiHeight - 1}, {4, 3}, GHC_PRINTER, 1};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = requestHardcopy(wsId, request);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

struct Hp2648CopyRoute
{
    Ghardcopytarget target;
    Gint unit;
    const char *commands;
    Ghardcopycompletion completion;
};

void PrintTo(const Hp2648CopyRoute &route, std::ostream *output)
{
    switch (route.target)
    {
    case GHC_PRINTER: *output << "HP-IB printer"; break;
    case GHC_VIDEO_COPIER: *output << "video copier"; break;
    default: *output << "cartridge drive " << route.unit; break;
    }
}

class TestHp2648Transfer : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            return gks::openHp2648aWithSink(std::move(sink));
        });
        const Gint status = gopenws(wsId, nullptr, GWSTYPE_HP2648A);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        terminal->output.clear();
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 17;
    RequestByteStream *terminal = nullptr;
};

class TestHp2648HardwareCopy : public TestHp2648Transfer,
    public testing::WithParamInterface<Hp2648CopyRoute>
{
protected:
    Gint copy(Ghardcopyresult *result = nullptr)
    {
        const Hp2648CopyRoute &route = GetParam();
        const Ghardcopy request{{}, {}, route.target, 1, 0, {}, route.unit};
        return requestHardcopy(wsId, request, result);
    }
};

class TestHp2648Snapshot : public TestHp2648Transfer
{
protected:
    Gint snapshot(Gint escape, const Ghp2648asnapshot &request, Gint *size = nullptr)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(escape, &input, 0, nullptr, size);
    }

    Gint read(std::vector<Gint> &pixels)
    {
        const Ghp2648asnapshot request{2, 0};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        Gescout output{};
        output.extension = pixels.data();
        return gescape(GESC_HP2648A_READ_SNAPSHOT, &input,
            static_cast<Gint>(pixels.size() * sizeof(Gint)), &output, nullptr);
    }

    void loadImage()
    {
        std::string rows = "\x1b*r720s360tA\x1b*b90W";
        rows += '\x80';
        rows.append(89, '\0');
        for (Gint row = 1; row < gks::hp2648aHeight - 1; ++row)
        {
            rows += "\x1b*b0W";
        }
        rows += "\x1b*b90W";
        rows.append(89, '\0');
        rows += '\x01';
        rows += "\x1b*rB";
        rows.append(2, '\0');
        terminal->reads = {rows.substr(0, 8), rows.substr(8)};
    }

    static constexpr Gint pixelCount = gks::hp2648aWidth * gks::hp2648aHeight;
};

TEST_F(TestHp2648Snapshot, reportsCapacityWithoutAccessingTape)
{
    Gint size = 0;

    ASSERT_EQ(GERROR_NONE, snapshot(GESC_HP2648A_READ_SNAPSHOT, {2, 0}, &size));

    EXPECT_EQ(pixelCount * sizeof(Gint), size);
    EXPECT_TRUE(terminal->output.empty());
}

TEST_F(TestHp2648Snapshot, readsTopFirstWithBlankRowsAndHighBitAtLeft)
{
    loadImage();
    std::vector<Gint> actual(pixelCount, -1);
    std::vector<Gint> expected(pixelCount);
    expected.front() = 1;
    expected.back() = 1;

    ASSERT_EQ(GERROR_NONE, read(actual));

    EXPECT_TRUE(actual == expected);
}

TEST_F(TestHp2648Snapshot, selectsTheTapeAndStartsBinaryRead)
{
    loadImage();
    std::vector<Gint> pixels(pixelCount);

    ASSERT_EQ(GERROR_NONE, read(pixels));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b&p2S\x1b" "e"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_F(TestHp2648Snapshot, leavesTheOutputUntouchedWhenTheFileIsTruncated)
{
    terminal->reads = {"\x1b*r720s360tA\x1b*b0W"};
    std::vector<Gint> pixels(pixelCount, -1);

    const Gint status = read(pixels);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
    EXPECT_TRUE(std::all_of(pixels.begin(), pixels.end(), [](Gint pixel) { return pixel == -1; }));
}

TEST_F(TestHp2648Snapshot, clearsBeforeRestoringBlankRowsInJamMode)
{
    terminal->reads = {"S\r"};

    ASSERT_EQ(GERROR_NONE, snapshot(GESC_HP2648A_RESTORE_SNAPSHOT, {1, 1}));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b*rC\x1b*m4A\x1b&p1S\x1b&p5u5C\x11"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_F(TestHp2648Snapshot, overlaysWithoutClearingTheScreen)
{
    terminal->reads = {"S\r"};

    ASSERT_EQ(GERROR_NONE, snapshot(GESC_HP2648A_RESTORE_SNAPSHOT, {2, 0}));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b*m4A\x1b&p2S\x1b&p5u5C\x11"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_F(TestHp2648Snapshot, invalidatesTheRasterShadowAfterRestore)
{
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    terminal->reads = {"S\r"};
    const Gpoint point{0.0f, 0.0f};
    Gint pixel = -1;
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &point, &pixel));
    ASSERT_EQ(GERROR_NONE, snapshot(GESC_HP2648A_RESTORE_SNAPSHOT, {1, 0}));

    const Gint status = ginqpixel(wsId, &point, &pixel);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
}

TEST_P(TestHp2648HardwareCopy, selectsOnlyTheRequestedAccessory)
{
    terminal->reads = {"S", "\r"};

    ASSERT_EQ(GERROR_NONE, copy());

    EXPECT_EQ((terminal_test::TerminalBytes{GetParam().commands}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestHp2648HardwareCopy, reportsTheCompletionAvailableForTheAccessory)
{
    terminal->reads = {"S\r"};
    Ghardcopyresult result{};

    ASSERT_EQ(GERROR_NONE, copy(&result));

    EXPECT_EQ(GetParam().completion, result.completion);
}

TEST_P(TestHp2648HardwareCopy, reportsADeviceFailure)
{
    terminal->reads = {"F\r"};

    const Gint status = copy();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}

INSTANTIATE_TEST_SUITE_P(Accessories, TestHp2648HardwareCopy, testing::Values(
    Hp2648CopyRoute{GHC_CARTRIDGE, 1, "\x1b&p1D\x1b&p5u0C\x11", GHC_SUBMITTED},
    Hp2648CopyRoute{GHC_CARTRIDGE, 2, "\x1b&p2D\x1b&p5u0C\x11", GHC_SUBMITTED},
    Hp2648CopyRoute{GHC_PRINTER, 0, "\x1b&p5D\x1b&p5u0C\x11", GHC_COMPLETED},
    Hp2648CopyRoute{GHC_VIDEO_COPIER, 4, "\x1b&p4u5C\x11", GHC_SUBMITTED}));

struct HpPrinterRoute
{
    Gwstype type;
    Gint unit;
    const char *commands;
    gks::hp2393a::StatusFormat format;
};

void PrintTo(const HpPrinterRoute &route, std::ostream *output)
{
    const char *model = "";
    switch (route.type)
    {
    case GWSTYPE_HP2393A: model = "HP 2393A"; break;
    case GWSTYPE_HP2397A: model = "HP 2397A"; break;
    case GWSTYPE_HP2623A: model = "HP 2623A"; break;
    case GWSTYPE_HP2627A: model = "HP 2627A"; break;
    default: break;
    }
    *output << model << " printer device " << route.unit;
}

class TestHpPrinterCopy : public TestGKSOpen,
    public testing::WithParamInterface<HpPrinterRoute>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        const HpPrinterRoute &route = GetParam();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            switch (route.type)
            {
            case GWSTYPE_HP2393A: return gks::openHp2393aWithSink(std::move(sink), route.format);
            case GWSTYPE_HP2397A: return gks::openHp2397aWithSink(std::move(sink), route.format);
            case GWSTYPE_HP2623A: return gks::openHp2623aWithSink(std::move(sink), route.format);
            case GWSTYPE_HP2627A: return gks::openHp2627aWithSink(std::move(sink), route.format);
            default: return std::unique_ptr<gks::Workstation>{};
            }
        });
        const Gint status = gopenws(wsId, nullptr, route.type);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        terminal->output.clear();
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    void reply(char code)
    {
        terminal->reads = {std::string(1, code), std::string(GetParam().format.terminator)};
    }

    Gint copy(Ghardcopyresult *result = nullptr)
    {
        const Ghardcopy request{{}, {}, GHC_PRINTER, 1, 0, {}, GetParam().unit};
        return requestHardcopy(wsId, request, result);
    }

    static constexpr Gint wsId = 17;
    RequestByteStream *terminal = nullptr;
};

class TestHp262xHardcopy : public TestHpPrinterCopy {};

TEST_P(TestHp262xHardcopy, selectsThePrinterWithoutChangingDisplayModes)
{
    reply('S');

    ASSERT_EQ(GERROR_NONE, copy());

    EXPECT_EQ((terminal_test::TerminalBytes{GetParam().commands}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestHp262xHardcopy, reportsCompletionAfterTheTerminalAcknowledgement)
{
    reply('S');
    Ghardcopyresult result{};

    ASSERT_EQ(GERROR_NONE, copy(&result));

    EXPECT_EQ(GHC_COMPLETED, result.completion);
}

TEST_P(TestHp262xHardcopy, reportsOperatorInterruption)
{
    reply('U');

    const Gint status = copy();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}

INSTANTIATE_TEST_SUITE_P(Printers, TestHp262xHardcopy, testing::Values(
    HpPrinterRoute{GWSTYPE_HP2623A, 4, "\x1b&p7s4dF\x11", {}},
    HpPrinterRoute{GWSTYPE_HP2623A, 6, "\x1b&p7s6dF\x11", {}},
    HpPrinterRoute{GWSTYPE_HP2627A, 0, "\x1b&p7s4dF\x11", {}},
    HpPrinterRoute{GWSTYPE_HP2627A, 4, "\x1b&p7s4dF", {"\r\n", false}}));

class TestHp239xHardcopy : public TestHpPrinterCopy {};

TEST_P(TestHp239xHardcopy, selectsTheConfiguredDeviceAndKeepsGraphicsModes)
{
    reply('S');

    ASSERT_EQ(GERROR_NONE, copy());

    EXPECT_EQ((terminal_test::TerminalBytes{GetParam().commands}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestHp239xHardcopy, reportsSubmissionSinceSuccessCanMeanPrinterOffline)
{
    reply('S');
    Ghardcopyresult result{GHC_COMPLETED};

    ASSERT_EQ(GERROR_NONE, copy(&result));

    EXPECT_EQ(GHC_SUBMITTED, result.completion);
}

TEST_P(TestHp239xHardcopy, reportsTheTerminalFailure)
{
    reply('F');

    const Gint status = copy();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}

INSTANTIATE_TEST_SUITE_P(Printers, TestHp239xHardcopy, testing::Values(
    HpPrinterRoute{GWSTYPE_HP2393A, 0, "\x1b&p7s4dF\x11", {}},
    HpPrinterRoute{GWSTYPE_HP2393A, 5, "\x1b&p7s5dF\x11", {}},
    HpPrinterRoute{GWSTYPE_HP2397A, 4, "\x1b&p7s4dF\x11", {}},
    HpPrinterRoute{GWSTYPE_HP2397A, 6, "\x1b&p7s6dF", {"\x1e", false}}));

class TestAedHardcopy : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestAedHardcopy() : TestTerminalCapture(GetParam()) {}
};

TEST_P(TestAedHardcopy, sendsTheCopierDeviceAndCopyCountAsBinaryOperands)
{
    const Ghardcopy request{{}, {}, GHC_COLOR_COPIER, 3, 0, {}, 11};
    const std::size_t before = readOutput().bytes.size();
    Ghardcopyresult result{GHC_COMPLETED};

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request, &result));

    EXPECT_EQ((terminal_test::TerminalBytes{")\x0b\x03"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
    EXPECT_EQ(GHC_SUBMITTED, result.completion);
}

TEST_P(TestAedHardcopy, rejectsCountsOutsideTheFirmwareRange)
{
    const Ghardcopy request{{}, {}, GHC_COLOR_COPIER, 16, 0, {}, 11};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = requestHardcopy(wsId, request);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

INSTANTIATE_TEST_SUITE_P(AuxCopiers, TestAedHardcopy,
    testing::Values(GWSTYPE_AED512, GWSTYPE_AED767, GWSTYPE_AED1024));

class TestTekNativeFramebufferCopy : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTekNativeFramebufferCopy() : TestTerminalCapture(GetParam()) {}

    Gint copy(const Gpixelcopy &request)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_DISPLAY_COPY_PIXELS, &input, 0, nullptr, nullptr);
    }
};

TEST_P(TestTekNativeFramebufferCopy, copiesOnTheOrdinaryGraphicsSurface)
{
    const Gpixelcopy request{{10, 20}, {40, 50}, {4, 5}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, copy(request));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, commands.find("\x1bRU1;4"));
    EXPECT_NE(std::string::npos, commands.find("\x1bRX1"));
}

TEST_P(TestTekNativeFramebufferCopy, rejectsAnOutOfBoundsDestination)
{
    const Gpixelcopy request{{10, 20}, {999, 50}, {4, 5}};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = copy(request);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

INSTANTIATE_TEST_SUITE_P(Tek4200, TestTekNativeFramebufferCopy,
    testing::Values(GWSTYPE_TEK4205, GWSTYPE_TEK4207, GWSTYPE_TEK4208, GWSTYPE_TEK4209));

class TestTek4205Copier : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4205Copier() : TestTerminalCapture(GWSTYPE_TEK4205) {}
};

TEST_F(TestTek4205Copier, rejectsTheSerialLaserJetRoute)
{
    const Ghardcopy request{{}, {}, GHC_PRINTER, 1, 0, {}, 5};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = requestHardcopy(wsId, request);

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

class TestTek4207Copier : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4207Copier() : TestTerminalCapture(GWSTYPE_TEK4207) {}
};

TEST_F(TestTek4207Copier, selectsPortZeroForAnExplicitLaserJet)
{
    const Ghardcopy request{{}, {}, GHC_PRINTER, 1, 0, {}, 5};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, requestHardcopy(wsId, request));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bQD5\x1bKH0"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}
}

#include <TestGKSOpen.h>
#include <error.h>

#include <gks/calcomp1043gt.h>
#include <gks/calcomp81.h>
#include <gks/calcomp_drum.h>
#include <gks/gdp_extensions.h>
#include <gks/hpgl.h>
#include <gks/tek4014.h>
#include <gks/tek4114.h>
#include <gks/tek4116.h>
#include <gks/tek4661.h>
#include <gks/tek4662_gpib.h>
#include <gks/tek4663.h>
#include <gks/tek4663_serial.h>
#include <gks/workstation.h>

#include <hp_test_stream.h>
#include <terminal_capture.h>
#include <tek_graph_capture.h>

#include <charconv>
#include <cmath>
#include <regex>

namespace
{
class MotionRecordingWorkstation : public gks::Workstation
{
public:
    bool enabled = true;
    std::vector<std::size_t> runs;
    std::vector<Gint> colors;

    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] Gint type,
        Gint color, [[maybe_unused]] Gfloat width, [[maybe_unused]] const Glimit *clip) override
    {
        colors.push_back(color);
    }

    void fillArea(const gks::FillArea &area, [[maybe_unused]] const Gtran &transform) override
    {
        colors.push_back(area.colorIndex);
    }

    bool schedulesSegmentMotion() const override { return enabled; }

    void drawSegmentMotion(const std::vector<gks::SegmentMotionDraw> &draws) override
    {
        runs.push_back(draws.size());
        for (const gks::SegmentMotionDraw &draw : draws)
        {
            draw(*this);
        }
    }
};

class TestSegmentMotion : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 6;
    MotionRecordingWorkstation *recording = nullptr;
    Gpoint line[2]{{0.25f, 0.25f}, {0.5f, 0.25f}};
    Gpoint marker{0.75f, 0.75f};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<MotionRecordingWorkstation> backend =
                std::make_unique<MotionRecordingWorkstation>();
            recording = backend.get();
            return backend;
        });
        const Gint result = gopenws(wsId, "motion-test", GWSTYPE_HPGL);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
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

    void addSegment(Gint id)
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(id));
        ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_F(TestSegmentMotion, schedulesEachSegmentAsItsOwnRun)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(1));
    ASSERT_NO_FATAL_FAILURE(addSegment(2));

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((std::vector<std::size_t>{2, 2}), recording->runs);
}

TEST_F(TestSegmentMotion, preservesTheOrderOfOverlappingFillsAndTheirNeighbors)
{
    Gpoint first[]{{0.1f, 0.1f}, {0.7f, 0.1f}, {0.7f, 0.7f}};
    Gpoint second[]{{0.2f, 0.2f}, {0.8f, 0.2f}, {0.8f, 0.8f}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));
    ASSERT_EQ(GERROR_NONE, gfillarea(3, first));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(3));
    ASSERT_EQ(GERROR_NONE, gfillarea(3, second));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    recording->colors.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((std::vector<Gint>{1, 2, 3, 1}), recording->colors);
}

TEST_F(TestSegmentMotion, splitsRunsAtACurveStoredAsAPolyline)
{
    Gpoint arc[]{{0.15f, 0.25f}, {0.25f, 0.15f}, {0.35f, 0.25f}};
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, ggdp(3, arc, GGDP_ARC, nullptr));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((std::vector<std::size_t>{2, 2}), recording->runs);
}

TEST_F(TestSegmentMotion, skipsSchedulingOnAnUnsupportedBackend)
{
    recording->enabled = false;
    ASSERT_NO_FATAL_FAILURE(addSegment(1));

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_TRUE(recording->runs.empty());
}
}

namespace
{
std::vector<Gint> numericCommandSequence(const std::string &bytes, std::string_view command)
{
    std::vector<Gint> positions;
    for (std::size_t offset = bytes.find(command); offset != std::string::npos;
        offset = bytes.find(command, offset + command.size()))
    {
        if (command.front() != '\x1b' && offset && bytes[offset - 1] != ';')
        {
            continue;
        }
        Gint coordinate = 0;
        const char *first = bytes.data() + offset + command.size();
        const std::from_chars_result decoded = std::from_chars(first,
            bytes.data() + bytes.size(), coordinate);
        if (decoded.ec == std::errc{})
        {
            positions.push_back(coordinate);
        }
    }
    return positions;
}

class TestMotionCapture : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    Hp2393aStream *stream = nullptr;

    using OpenProfile = std::function<std::unique_ptr<gks::Workstation>(
        std::unique_ptr<gks::TerminalByteSink> sink)>;

    void openProfile(Gwstype type, const OpenProfile &open, Gfloat extent = 1000)
    {
        openTestProfile(type, [&]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            stream->duplex = true;
            return open(std::move(sink));
        }, extent);
    }

    void openTestProfile(Gwstype type, const gks::WorkstationFactory &make, Gfloat extent = 1000)
    {
        gks::setWorkstationFactoryForTest(make);
        const Gint opened = gopenws(wsId, nullptr, type);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, opened);
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Glimit viewport{0, extent, 0, extent};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
        ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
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

    void submitMotionExample()
    {
        Gpoint farDot{0.75f, 0.1f};
        Gpoint nearDot{0.25f, 0.1f};
        ASSERT_EQ(GERROR_NONE, gcreateseg(1));
        ASSERT_NO_FATAL_FAILURE(lineAt(0.1f, 0.1f));
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &farDot));
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &nearDot));
        ASSERT_NO_FATAL_FAILURE(lineAt(0.9f, 0.1f));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }

    static void lineAt(Gfloat x, Gfloat y)
    {
        Gpoint points[]{{x, y}, {x + 0.01f, y}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }
};

class TestHpglSegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<std::pair<Gwstype, bool>>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        const std::pair<Gwstype, bool> profile = GetParam();
        ASSERT_NO_FATAL_FAILURE(openProfile(profile.first,
            [profile](std::unique_ptr<gks::TerminalByteSink> sink)
        {
            if (profile.first == GWSTYPE_IBM7371)
            {
                gks::Ibm7371Options options;
                options.locator = true;
                return gks::openIbm7371WithSink(std::move(sink), gks::HpglPaper::A, options);
            }
            if (profile.first == GWSTYPE_IBM7372)
            {
                gks::Ibm7372Options options;
                options.locator = true;
                return gks::openIbm7372WithSink(std::move(sink), gks::HpglPaper::A, options);
            }
            return gks::openHpglWithSink(std::move(sink), gks::HpglPaper::A,
                false, false, profile.first == GWSTYPE_HPGL_LOCATOR, false, profile.second);
        }));
    }
};

TEST_P(TestHpglSegmentMotion, movesBetweenIndependentLinesAndDotsInTravelOrder)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((std::vector<Gint>{100, 250, 750, 900}),
        numericCommandSequence(stream->output, "PA"));
}

TEST_P(TestHpglSegmentMotion, groupsPhysicalPensOnAnEquallyShortRoute)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_NO_FATAL_FAILURE(lineAt(0.1f, 0.5f));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(lineAt(0.4f, 0.9f));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(1));
    ASSERT_NO_FATAL_FAILURE(lineAt(0.4f, 0.1f));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(lineAt(0.1f, 0.5f));
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((std::vector<Gint>{1, 2}), numericCommandSequence(stream->output, "SP"));
}

INSTANTIATE_TEST_SUITE_P(Hpgl, TestHpglSegmentMotion, testing::Values(
    std::pair<Gwstype, bool>{GWSTYPE_HPGL, false},
    std::pair<Gwstype, bool>{GWSTYPE_HPGL, true},
    std::pair<Gwstype, bool>{GWSTYPE_HPGL_LOCATOR, false}));

INSTANTIATE_TEST_SUITE_P(Ibm, TestHpglSegmentMotion, testing::Values(
    std::pair<Gwstype, bool>{GWSTYPE_IBM7371, false},
    std::pair<Gwstype, bool>{GWSTYPE_IBM7372, false}));
}
namespace
{
std::vector<Gint> drumPenDownPositions(std::string_view bytes)
{
    std::vector<Gint> positions;
    Gint x = 0;
    for (std::size_t offset = bytes.find("OUT "); offset != std::string_view::npos;
        offset = bytes.find("OUT ", offset + 4))
    {
        const char *first = bytes.data() + offset + 4;
        unsigned signals = 0;
        const std::from_chars_result decoded = std::from_chars(first,
            bytes.data() + bytes.size(), signals);
        if (decoded.ec != std::errc{})
        {
            ADD_FAILURE() << "Invalid drum output mask";
            return {};
        }
        x += static_cast<Gint>((signals & 1u) != 0) - static_cast<Gint>((signals & 2u) != 0);
        if (signals == 32u)
        {
            positions.push_back(x);
        }
    }
    return positions;
}

struct DrumMotionProfile
{
    Gwstype type;
    gks::CalcompDrumModel model;
};

void PrintTo(const DrumMotionProfile &profile, std::ostream *out)
{
    *out << "CalComp " << profile.model.number;
}

class TestDrumSegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<DrumMotionProfile>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        const DrumMotionProfile profile = GetParam();
        ASSERT_NO_FATAL_FAILURE(openProfile(profile.type,
            [model = profile.model](std::unique_ptr<gks::TerminalByteSink> sink) {
                return gks::openCalcompDrumWithSink(std::move(sink), model);
            }));
    }
};

TEST_P(TestDrumSegmentMotion, shortensTheRouteInProviderSteps)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((std::vector<Gint>{100, 250, 750, 900}), drumPenDownPositions(stream->output));
}

INSTANTIATE_TEST_SUITE_P(Calcomp, TestDrumSegmentMotion, testing::Values(
    DrumMotionProfile{GWSTYPE_CALCOMP563, gks::calcomp563Standard},
    DrumMotionProfile{GWSTYPE_CALCOMP564, gks::calcomp564Standard},
    DrumMotionProfile{GWSTYPE_CALCOMP565, gks::calcomp565Amsterdam},
    DrumMotionProfile{GWSTYPE_CALCOMP566, gks::calcomp566Standard}));
}
namespace
{
class TestCalcomp81SegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<bool>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        ASSERT_NO_FATAL_FAILURE(openProfile(GWSTYPE_CALCOMP81,
            [this](std::unique_ptr<gks::TerminalByteSink> sink)
        {
            if (GetParam())
            {
                stream->replies.assign(12, "A\r");
            }
            return gks::openCalcomp81WithSink(std::move(sink),
                gks::Calcomp81Media::SheetA4, GetParam());
        }));
    }
};

TEST_P(TestCalcomp81SegmentMotion, shortensTheRouteInTheReceiverStream)
{
    stream->output.clear();
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    const std::regex frame("\x01P |\x11\r\x03");
    const std::string payload = std::regex_replace(stream->output, frame, "");
    const std::regex lowerPen(R"(([0-9]+)/[0-9]*K I )");
    std::vector<Gint> positions;
    for (std::sregex_iterator match(payload.begin(), payload.end(), lowerPen);
        match != std::sregex_iterator{}; ++match)
    {
        positions.push_back(std::stoi((*match)[1].str()));
    }
    EXPECT_EQ((std::vector<Gint>{100, 250, 750, 900}), positions);
}

INSTANTIATE_TEST_SUITE_P(Calcomp81, TestCalcomp81SegmentMotion, testing::Bool());
}
namespace
{
class TestCalcomp1043SegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<bool>
{
protected:
    gks::Calcomp1043gtSheet sheet = gks::calcomp1043gtDefaultSheet;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        sheet.landscape = GetParam();
        ASSERT_NO_FATAL_FAILURE(openProfile(GWSTYPE_CALCOMP1043GT,
            [this](std::unique_ptr<gks::TerminalByteSink> sink) {
            return gks::openCalcomp1043gtWithSink(std::move(sink), sheet);
        }));
    }

    terminal_test::TerminalBytes shortRoute() const
    {
        std::string bytes;
        gks::CalcompPciRecords records;
        records.append("\x04\x01", bytes);
        const Gipoint first = sheet.pciPoint({100, 100});
        const Gipoint firstEnd = sheet.pciPoint({110, 100});
        const Gipoint near = sheet.pciPoint({250, 100});
        const Gipoint far = sheet.pciPoint({750, 100});
        const Gipoint last = sheet.pciPoint({900, 100});
        records.move({0, 0}, first, bytes);
        records.append("\x02", bytes);
        records.move(first, firstEnd, bytes);
        records.append("\x03", bytes);
        records.move(firstEnd, near, bytes);
        records.append("\x02\x03", bytes);
        records.move(near, far, bytes);
        records.append("\x02\x03", bytes);
        records.move(far, last, bytes);
        records.append("\x02", bytes);
        records.move(last, sheet.pciPoint({910, 100}), bytes);
        records.append("\x03", bytes);
        records.flush(bytes);
        return {std::move(bytes)};
    }
};

TEST_P(TestCalcomp1043SegmentMotion, shortensTravelOnTheMappedSheet)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ(shortRoute(), (terminal_test::TerminalBytes{stream->output}));
}

INSTANTIATE_TEST_SUITE_P(Sheet, TestCalcomp1043SegmentMotion, testing::Bool());
}
namespace
{
class TestTek4661SegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<bool>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        ASSERT_NO_FATAL_FAILURE(openProfile(GWSTYPE_TEK4661,
            [this](std::unique_ptr<gks::TerminalByteSink> sink)
        {
            if (GetParam())
            {
                stream->replies.assign(40, "OK\n");
                return gks::openTek4661WithAdapter(std::move(sink));
            }
            return gks::openTek4661WithSink(std::move(sink));
        }));
    }
};

TEST_P(TestTek4661SegmentMotion, shortensPenUpTravelInCalculatorRecords)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    const std::regex lowerPen(R"(REMOTE 31 ([0-9.]+)\nREMOTE 32 [0-9.]+\nREMOTE 33\n)");
    std::vector<std::string> positions;
    for (std::sregex_iterator match(stream->output.begin(), stream->output.end(), lowerPen);
        match != std::sregex_iterator{}; ++match)
    {
        positions.push_back((*match)[1].str());
    }
    EXPECT_EQ((std::vector<std::string>{"0.5", "1.25", "3.75", "4.5"}), positions);
}

INSTANTIATE_TEST_SUITE_P(Calculator, TestTek4661SegmentMotion, testing::Bool());
}
namespace
{
Gint tekAddressX(std::string_view address, bool enhanced)
{
    return enhanced ? ((address[3] & 31) << 7) + ((address[4] & 31) << 2)
            + (address[1] & 3)
        : ((address[2] & 31) << 5) + (address[3] & 31);
}

std::vector<Gint> tekGraphMoves(std::string_view bytes, bool enhanced,
    bool fractional = false, bool pointPlot = false)
{
    std::vector<Gint> moves;
    for (std::size_t start = 0; start < bytes.size(); ++start)
    {
        if (bytes[start] != '\x1d' && (!pointPlot || bytes[start] != '\x1c'))
        {
            continue;
        }
        std::size_t cursor = start + 1;
        if (fractional)
        {
            if (bytes.size() - cursor >= 7 && bytes.substr(cursor + 1, 2) == "``")
            {
                const std::string address = std::string(bytes.substr(cursor, 1))
                    + std::string(bytes.substr(cursor + 3, 4));
                moves.push_back(tekAddressX(address, true));
            }
            continue;
        }
        std::string address;
        terminal_test::TekAddressCapture decoder;
        if (decoder.append(bytes, cursor, enhanced, address, true))
        {
            moves.push_back(tekAddressX(address, enhanced));
        }
    }
    return moves;
}

class MotionGpibController : public gks::Tek4662GpibController
{
public:
    std::vector<Gint> moves;

    bool listen([[maybe_unused]] Guint address, std::optional<Guint> channel) override
    {
        secondary = channel;
        return true;
    }

    bool write(std::string_view data, [[maybe_unused]] bool eoi) override
    {
        if (secondary == 21 || (!data.empty() && data.front() == 'M'))
        {
            if (data.front() == 'M')
            {
                data.remove_prefix(1);
            }
            moves.push_back(static_cast<Gint>(std::lround(std::stod(std::string(data)) * 20)));
        }
        return true;
    }

    bool unaddress() override { return true; }
    bool talk([[maybe_unused]] Guint address) override { return true; }
    gks::TerminalReadResult read([[maybe_unused]] char *bytes,
        [[maybe_unused]] std::size_t capacity, [[maybe_unused]] bool wait) override
    {
        return {gks::TerminalReadStatus::Closed, 0};
    }
    bool servicePending([[maybe_unused]] Guint address) override { return false; }
    bool serialPoll([[maybe_unused]] Guint address) override { return true; }

private:
    std::optional<Guint> secondary;
};

enum class Motion4662 { Serial, Dab, Msa };

void PrintTo(Motion4662 link, std::ostream *output)
{
    const char *names[]{"serial", "GPIB DAB", "GPIB MSA"};
    *output << names[static_cast<unsigned>(link)];
}

class TestTek4662SegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<Motion4662>
{
protected:
    MotionGpibController *controller = nullptr;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        if (GetParam() == Motion4662::Serial)
        {
            ASSERT_NO_FATAL_FAILURE(openProfile(GWSTYPE_TEK4662,
                [](std::unique_ptr<gks::TerminalByteSink> sink) {
                    return gks::openTek4662WithSink(std::move(sink));
                }));
        }
        else
        {
            ASSERT_NO_FATAL_FAILURE(openTestProfile(GWSTYPE_TEK4662,
                [this]([[maybe_unused]] const Gconn *connection)
            {
                std::unique_ptr<MotionGpibController> trace = std::make_unique<MotionGpibController>();
                controller = trace.get();
                return gks::openTek4662WithController(std::move(trace), 1, GetParam() == Motion4662::Msa);
            }));
        }
    }
};

TEST_P(TestTek4662SegmentMotion, shortensTheRouteBetweenMarks)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    const std::vector<Gint> moves = controller ? controller->moves : tekGraphMoves(stream->output, true);
    EXPECT_EQ((std::vector<Gint>{100, 249, 749, 900}), moves);
}

INSTANTIATE_TEST_SUITE_P(Links, TestTek4662SegmentMotion, testing::Values(
    Motion4662::Serial, Motion4662::Dab, Motion4662::Msa));
}
namespace
{
class TestTek4663SegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<Gint>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        ASSERT_NO_FATAL_FAILURE(openProfile(GWSTYPE_TEK4663,
            [](std::unique_ptr<gks::TerminalByteSink> sink) {
                return gks::openTek4663WithSink(std::move(sink),
                    "format=" + std::to_string(GetParam()) + ":");
            }));
    }
};

TEST_P(TestTek4663SegmentMotion, shortensTheRouteInTheSelectedCoordinateFormat)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    const std::vector<Gint> moves = GetParam() == 2
        ? numericCommandSequence(stream->output, "\x1b" "AX")
        : tekGraphMoves(stream->output, true, true);
    EXPECT_EQ((std::vector<Gint>{100, 249, 749, 900}), moves);
}

INSTANTIATE_TEST_SUITE_P(Formats, TestTek4663SegmentMotion, testing::Values(2, 3, 4));
}
namespace
{
class TestTekStorageSegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        ASSERT_NO_FATAL_FAILURE(openProfile(GetParam(),
            [](std::unique_ptr<gks::TerminalByteSink> sink) {
                return gks::openTek4014WithSink(std::move(sink), GetParam());
            }, 700));
    }
};

TEST_P(TestTekStorageSegmentMotion, shortensDarkGraphMovesBetweenStoredMarks)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((std::vector<Gint>{70, 175, 525, 630}), tekGraphMoves(stream->output, false));
}

INSTANTIATE_TEST_SUITE_P(Storage, TestTekStorageSegmentMotion,
    testing::Values(GWSTYPE_TEK4010, GWSTYPE_TEK4014));
}
namespace
{
class TestTekEnhancedSegmentMotion : public TestMotionCapture
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        ASSERT_NO_FATAL_FAILURE(openProfile(GWSTYPE_TEK4014_ENHANCED,
            [](std::unique_ptr<gks::TerminalByteSink> sink) {
                return gks::openTek4014WithSink(std::move(sink), GWSTYPE_TEK4014_ENHANCED);
            }, 2000));
    }
};

TEST_F(TestTekEnhancedSegmentMotion, shortensDeflectionAcrossGraphAndPointPlot)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((std::vector<Gint>{200, 500, 1500, 1800}),
        tekGraphMoves(stream->output, true, false, true));
}
}
namespace
{
std::vector<Gint> tekStorageMoves(std::string_view bytes)
{
    std::vector<Gint> moves;
    for (std::size_t offset = 0; offset + 3 < bytes.size(); ++offset)
    {
        const std::string_view command = bytes.substr(offset, 3);
        if (command != "\x1bLF" && command != "\x1bLH")
        {
            continue;
        }
        std::size_t addressOffset = offset + 3;
        std::string address;
        terminal_test::TekAddressCapture decoder;
        if (decoder.append(bytes, addressOffset, true, address, true))
        {
            moves.push_back(tekAddressX(address, true));
        }
    }
    return moves;
}

class TestTek411xSegmentMotion : public TestMotionCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        ASSERT_NO_FATAL_FAILURE(openProfile(GetParam(),
            [this](std::unique_ptr<gks::TerminalByteSink> sink) {
                stream->duplex = false;
                return GetParam() == GWSTYPE_TEK4114 ? gks::openTek4114WithSink(std::move(sink))
                                                    : gks::openTek4116WithSink(std::move(sink));
            }));
    }
};

TEST_P(TestTek411xSegmentMotion, shortensTheRouteForStoredVectorsAndDots)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ((std::vector<Gint>{100, 250, 750, 900}), tekStorageMoves(stream->output));
}

TEST_P(TestTek411xSegmentMotion, preservesTheOrderInAResidentRefreshDefinition)
{
    ASSERT_NO_FATAL_FAILURE(submitMotionExample());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ((std::vector<Gint>{100, 750, 250, 900}), tekStorageMoves(stream->output));
}

INSTANTIATE_TEST_SUITE_P(Storage, TestTek411xSegmentMotion,
    testing::Values(GWSTYPE_TEK4114, GWSTYPE_TEK4116));
}
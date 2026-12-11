#include <gks/gks.h>
#include <gks/hp2648.h>
#include <gks/hp2648a.h>
#include <gks/hp_graphics.h>
#include <gks/request_input.h>

#include <hp_test_stream.h>
#include <hp_vector_capture.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <iterator>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace
{
using terminal_test::TerminalBytes;
using terminal_test::TestTerminalCapture;

struct HpPackedVectorCase
{
    const char *name;
    std::vector<Gpoint> path;
    const char *expected;
};

void PrintTo(const HpPackedVectorCase &test, std::ostream *output)
{
    *output << test.name;
}

class TestHpPackedVector : public testing::TestWithParam<HpPackedVectorCase> {};

TEST_P(TestHpPackedVector, choosesTheShorterCompleteVectorSequence)
{
    std::string output;

    gks::hp::appendCompactVector(GetParam().path, output);

    EXPECT_EQ((TerminalBytes{GetParam().expected}), (TerminalBytes{output}));
}

INSTANTIATE_TEST_SUITE_P(Coordinates, TestHpPackedVector, testing::Values(
    HpPackedVectorCase{"manual short incremental example", {{360, 180}, {348, 186}},
        "\x1b*pia+(%4j4&Z"},
    HpPackedVectorCase{"signed short incremental limits", {{360, 180}, {344, 195}},
        "\x1b*pia+(%4j0/Z"},
    HpPackedVectorCase{"long jump uses packed absolute", {{360, 180}, {400, 220}},
        "\x1b*pia+(%4,0&<Z"},
    HpPackedVectorCase{"signed long relative", {{10000, 11000}, {13000, 8000}},
        "\x1b*pfa10000,11000k\"=8=\"(Z"},
    HpPackedVectorCase{"overflowing signed delta uses ASCII", {{-16384, 10000}, {16383, 11000}},
        "\x1b*pfa-16384,10000 16383,11000Z"},
    HpPackedVectorCase{"short ASCII command wins the tie", {{0, 0}, {1, 0}},
        "\x1b*pfa0,0 1,0Z"}));

TEST(TestHp2648aPackedVector, leavesTheProgrammedRelocatableOriginInPlace)
{
    const std::string origin{"\x1b*m50,100J"};
    std::string output = origin;

    gks::hp::appendCompactVector({{10000, 11000}, {13000, 8000}}, output);

    EXPECT_EQ((TerminalBytes{origin + "\x1b*pfa10000,11000k\"=8=\"(Z"}),
        (TerminalBytes{output}));
}

TEST(TestHp2648aPackedVector, reseedsThePackedVectorAfterAnInterruptedWrite)
{
    std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
    RequestByteStream *terminal = sink.get();
    std::unique_ptr<gks::Workstation> workstation = gks::openHp2648aWithSink(std::move(sink));
    ASSERT_NE(nullptr, workstation);
    const Gtran transform{{0, 719, 0, 359}, {0, 719, 0, 359}};
    const std::vector<Gpoint> points{{360, 180}, {348, 186}};
    terminal->failNextWrite = true;
    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_FALSE(workstation->update());
    terminal->output.clear();

    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal->output.find("\x1b*pia+(%4j4&Z"));
}


class TestHp2648a : public terminal_test::TestHpVectorCapture
{
public:
    TestHp2648a() : TestHpVectorCapture(GWSTYPE_HP2648A) {}

protected:
    void activateWithViewport()
    {
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

class TestHp2648aLinePattern : public TestHp2648a
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648a::SetUp());
        ASSERT_NO_FATAL_FAILURE(activateWithViewport());
        ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    }

    Gint definePattern(Gint mask, Gint repeat)
    {
        const Ghp2648alinepattern pattern{GLN_DASHED, mask, repeat};
        Gescin input{};
        input.workstation = {wsId, &pattern, sizeof(pattern)};
        return gescape(GESC_HP2648A_SET_LINE_PATTERN, &input, 0, nullptr, nullptr);
    }

    void drawLine()
    {
        Gpoint points[]{{0, 0.10f}, {0.75f, 0.10f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }
};

TEST_F(TestHp2648aLinePattern, programsTheDocumentedMaskAndScale)
{
    ASSERT_EQ(GERROR_NONE, definePattern(170, 2));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.substr(before).find("\x1b*m170 2C"));
}

TEST_F(TestHp2648aLinePattern, reusesTheMaskWhileItRemainsActive)
{
    ASSERT_EQ(GERROR_NONE, definePattern(170, 2));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_EQ(std::string::npos, readOutput().bytes.substr(before).find("\x1b*m170 2C"));
}

TEST_F(TestHp2648aLinePattern, rejectsARepeatBeyondTheFirmwareLimit)
{
    const Gint status = definePattern(170, 17);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

TEST_F(TestHp2648aLinePattern, replaysTheLineWithItsUpdatedDefinition)
{
    ASSERT_EQ(GERROR_NONE, definePattern(170, 2));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, definePattern(192, 3));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_NE(std::string::npos, readOutput().bytes.substr(before).find("\x1b*m192 3C"));
}

class TestHp2648aNativeInput : public testing::Test
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        workstation = gks::openHp2648aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
        input = workstation->requestInput();
        ASSERT_NE(nullptr, input);
        stream->output.clear();
    }

    static gks::InputPrompt locator(Gesw echo = GECHO)
    {
        return {echo, {0, 719, 0, 359}, {}, GFN_REQUEST_LOCATOR,
            false, GREQUEST, Gpoint{12, 34}, 0, 4};
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    gks::RequestInput *input = nullptr;
};

TEST_F(TestHp2648aNativeInput, anchorsRubberBandWithThePenRaised)
{
    const gks::InputPrompt prompt = locator();

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ((TerminalBytes{"\x1b*m1B\x1b*pfa12,34Z\x1b*pA\x1b*dM\x1b*d12,34O\x1b*dK\x1b*s4^\x11"}),
        (TerminalBytes{stream->output}));
}

TEST_F(TestHp2648aNativeInput, neverEnablesRubberBandWithoutEcho)
{
    const gks::InputPrompt prompt = locator(GNOECHO);

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*dM"));
}

TEST_F(TestHp2648aNativeInput, neverEnablesRubberBandForAClippedEchoArea)
{
    gks::InputPrompt prompt = locator();
    prompt.area = {10, 100, 20, 100};

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*dM"));
}

TEST_F(TestHp2648aNativeInput, cancelsThePreviewWithoutCommittingAVector)
{
    ASSERT_TRUE(input->begin(locator()));
    stream->replies = {"\x03"};
    ASSERT_EQ(gks::InputEventKind::Break, input->read().kind);
    stream->output.clear();

    input->end();

    EXPECT_EQ((TerminalBytes{"\x1b*dN\x1b*dL"}), (TerminalBytes{stream->output}));
}

TEST_F(TestHp2648aNativeInput, disablesAnUncertainRubberBandDuringRecovery)
{
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = 36;
    ASSERT_FALSE(input->begin(locator()));
    stream->output.clear();

    input->end();

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*dN\x1b*dL"));
}

class TestHp2648aRectangleEcho : public TestHp2648aNativeInput
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648aNativeInput::SetUp());
        ASSERT_TRUE(workstation->clear(GALWAYS));
        gks::CellArray cells{{{0.11f, 0.37f}, {0.14f, 0.32f}}, {1, 1}, 1, {1}, {}};
        workstation->cellArray(cells, transform);
        ASSERT_TRUE(workstation->update());
        gks::InputPrompt prompt = locator();
        prompt.area = {10, 90, 0, 100};
        prompt.promptEchoType = 5;
        ASSERT_TRUE(input->begin(prompt));
        stream->output.clear();
    }

    gks::InputEcho clippedOutline() const
    {
        gks::InputEcho echo{{10, 90, 0, 100}};
        echo.paths.push_back({{{12, 34}, {8, 34}, {8, 33}, {12, 33}, {12, 34}},
            {GLN_SOLID, 1, 1}});
        return echo;
    }

    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const std::string pixels = "\x1b*pfa10,33db11,33 12,33 10,34 11,34 12,34Z";
};

TEST_F(TestHp2648aRectangleEcho, complementsEachClippedOutlinePixelOnce)
{
    input->setEcho(GFN_REQUEST_LOCATOR, clippedOutline());

    EXPECT_EQ((TerminalBytes{"\x1b*m3a11B" + pixels + "\x1b*pA\x1b*m2a1B"}),
        (TerminalBytes{stream->output}));
}

TEST_F(TestHp2648aRectangleEcho, removesTheSameOutlineOnCancellation)
{
    input->setEcho(GFN_REQUEST_LOCATOR, clippedOutline());
    stream->output.clear();

    input->end();

    EXPECT_EQ((TerminalBytes{"\x1b*dL\x1b*m3a11B" + pixels + "\x1b*pA\x1b*m2a1B"}),
        (TerminalBytes{stream->output}));
}

TEST_F(TestHp2648aRectangleEcho, removesTheOutlineBeforeDrawingAPrimitive)
{
    input->setEcho(GFN_REQUEST_LOCATOR, clippedOutline());
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({0.2f, 0.34f}, transform, nullptr, GMK_DOT, 1, 1, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ((TerminalBytes{"\x1b*m3a11B" + pixels + "\x1b*pA\x1b*m2a1B\x1b*pfa20,34D"}),
        (TerminalBytes{stream->output}));
}

TEST_F(TestHp2648aRectangleEcho, restoresKnownInkAfterAnInterruptedComplement)
{
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = 20;
    input->setEcho(GFN_REQUEST_LOCATOR, clippedOutline());
    stream->output.clear();

    input->end();

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*m1a1B\x1b*pfa10,33D"));
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*m2A\x1b*pfa11,33D"))
        << testing::PrintToString(TerminalBytes{stream->output});
}

TEST_F(TestHp2648aRectangleEcho, leavesUnknownRasterPixelsUntouched)
{
    ASSERT_TRUE(workstation->drawMarker({0.2f, 0.34f}, transform, nullptr, GMK_DOT, 1, 1, 0));
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    input->setEcho(GFN_REQUEST_LOCATOR, clippedOutline());

    EXPECT_TRUE(stream->output.empty());
}

class TestHp2648aZoom : public TestHp2648a
{
protected:
    Gint setZoom(const Ghp2648azoom &view) const
    {
        Gescin input{};
        input.workstation = {wsId, &view, sizeof(view)};
        return gescape(GESC_HP2648A_SET_ZOOM, &input, 0, nullptr, nullptr);
    }

    const Ghp2648azoom zoomed{1, 8, {100, 200}};
};

TEST_F(TestHp2648aZoom, enablesZoomAtTheRequestedMemoryCenter)
{
    const Gint status = setZoom(zoomed);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*d8i100,200jG"}), readOutput());
}

TEST_F(TestHp2648aZoom, pansWithoutReselectingMagnification)
{
    ASSERT_EQ(GERROR_NONE, setZoom(zoomed));
    const std::size_t offset = readOutput().bytes.size();

    const Gint status = setZoom({1, 8, {719, 359}});

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*d719,359J"}), (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648aZoom, changesMagnificationWithoutRepositioning)
{
    ASSERT_EQ(GERROR_NONE, setZoom(zoomed));
    const std::size_t offset = readOutput().bytes.size();

    const Gint status = setZoom({1, 16, zoomed.center});

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*d16I"}), (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648aZoom, suppressesUnchangedDisplayControls)
{
    ASSERT_EQ(GERROR_NONE, setZoom(zoomed));
    const TerminalBytes before = readOutput();

    const Gint status = setZoom(zoomed);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(before, readOutput());
}

TEST_F(TestHp2648aZoom, explicitlyUnzooms)
{
    ASSERT_EQ(GERROR_NONE, setZoom(zoomed));
    const std::size_t offset = readOutput().bytes.size();

    const Gint status = setZoom({0, 0, {-1, -1}});

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*dH"}), (TerminalBytes{readOutput().bytes.substr(offset)}));
}

class TestHp2648aZoomMagnification : public TestHp2648aZoom, public testing::WithParamInterface<Gint> {};

TEST_P(TestHp2648aZoomMagnification, rejectsMagnificationOutsideTheSupportedRange)
{
    const TerminalBytes before = readOutput();

    const Gint status = setZoom({1, GetParam(), zoomed.center});

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(before, readOutput());
}

INSTANTIATE_TEST_SUITE_P(OutsideRange, TestHp2648aZoomMagnification, testing::Values(0, 17));

TEST_F(TestHp2648aZoom, rejectsCentersOutsideGraphicsMemory)
{
    const TerminalBytes before = readOutput();

    const Gint status = setZoom({1, 8, {720, 200}});

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(before, readOutput());
}

TEST_F(TestHp2648aZoom, rejectsUnknownEnableValues)
{
    const Gint status = setZoom({2, 8, zoomed.center});

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

TEST_F(TestHp2648aZoom, clearsTheFullRasterWithoutChangingTheView)
{
    ASSERT_EQ(GERROR_NONE, setZoom(zoomed));
    const std::size_t offset = readOutput().bytes.size();

    const Gint status = gclearws(wsId, GALWAYS);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*m1a1b0,0 719,359E"}), (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648aZoom, replaysAtMemoryCoordinatesWhileZoomed)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    ASSERT_EQ(GERROR_NONE, setZoom(zoomed));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*m1a0,0 719,359E\x1b*m2A\x1b*pfa0,0 64,64Z"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648a, enablesGraphicsDisplayOnOpen)
{
    const TerminalBytes output = readOutput();

    EXPECT_EQ((TerminalBytes{"\x1b*dC"}), output);
}

TEST_F(TestHp2648a, reportsVisibleRasterSize)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_HP2648A, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(720, size.raster.x);
    EXPECT_EQ(360, size.raster.y);
}

TEST_F(TestHp2648a, reportsMonochromeFacilities)
{
    Gcofac facilities{};
    Gint count = 0;

    const Gint status = ginqcolorfacil(GWSTYPE_HP2648A, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(2, count);
    EXPECT_EQ(GMONOCHROME, facilities.coavail);
}

TEST_F(TestHp2648a, flushesClippedVectorsOnUpdate)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Gpoint points[]{{-0.5f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ((TerminalBytes{"\x1b*dC"}), readOutput());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m2a1B\x1b*pfa0,25 50,25 50,75Z"}), readOutput());
}

TEST_F(TestHp2648a, reusesDrawingModeAndPatternForAnotherLine)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1b*pfa0,0 100,100Z"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648a, clearsTheFullRasterWithAnUnknownZoom)
{
    const Gint status = gclearws(wsId, GALWAYS);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m1a1b0,0 719,359E"}), readOutput());
}

TEST_F(TestHp2648aNativeInput, retriesTheEntireRasterEraseAfterAShortWrite)
{
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = 16;
    ASSERT_FALSE(workstation->clear(GALWAYS));
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m1a1b0,0 719,359E"}),
        (TerminalBytes{stream->output}));
}

TEST_F(TestHp2648aNativeInput, recoversPixelReadbackAtTheFarCornerAfterAnErase)
{
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = 16;
    ASSERT_FALSE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->clear(GALWAYS));
    Gint color = -1;

    ASSERT_TRUE(workstation->readPixels({719, 359}, {1, 1}, &color, 1));

    EXPECT_EQ(0, color);
}

TEST_F(TestHp2648a, disablesGraphicsDisplayOnClose)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*dD"}), readOutput());
}

TEST_F(TestHp2648a, clearsBeforeReplayingRemappedVectors)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*m1a0,0 719,359E\x1b*m2A\x1b*pfa0,0 64,64Z"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

class TestHp2648aCellArray : public TestHp2648a
{
protected:
    Grect rectangle{{0, 0.5f}, {0.5f, 0}};
    Gidim dimensions{1, 1};
    Gint colors[4]{1, 0, 0, 1};

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648a::SetUp());
        Glimit viewport{0, 8, 0, 8};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void submit()
    {
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_F(TestHp2648aCellArray, readsMonochromeForeground)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    const Gpoint sample{0.25f, 0.25f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1, color);
}

TEST_F(TestHp2648aCellArray, readsBackgroundAfterErasingGraphics)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    const Gpoint sample{0.25f, 0.25f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0, color);
}

TEST_F(TestHp2648aCellArray, readsReplayedCellAtItsNewLocation)
{
    Glimit initialViewport{0, 8, 0, 8};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &initialViewport));
    ASSERT_NO_FATAL_FAILURE(submit());
    Glimit smallerViewport{0, 4, 0, 4};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &smallerViewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint sample{0.75f, 0.25f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &sample, &color);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0, color);
}

TEST_F(TestHp2648aCellArray, clipsReversedCellsToRectanglesSpansAndAPoint)
{
    rectangle = {{0.75f, 0.25f}, {-0.25f, 0.75f}};
    dimensions = {2, 2};
    Glimit clip{0.125f, 0.625f, 0.25f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m2a1b2,3 5,4E"
        "\x1b*m1A\x1b*pfa1,3 1,4Z"
        "\x1b*pfa2,5 5,5Z"
        "\x1b*m2A\x1b*pfa1,5D"}), readOutput());
}

TEST_F(TestHp2648aCellArray, clearsTheBackgroundCellOverExistingGraphics)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    const std::size_t offset = readOutput().bytes.size();
    colors[0] = 0;
    rectangle = {{0.125f, 0.375f}, {0.375f, 0.125f}};

    ASSERT_NO_FATAL_FAILURE(submit());

    EXPECT_EQ((TerminalBytes{"\x1b*m1a1,2 2,3E"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648aCellArray, replaysTheRetainedRectangleAtTheNewViewport)
{
    ASSERT_NO_FATAL_FAILURE(submit());
    const std::size_t offset = readOutput().bytes.size();
    colors[0] = 0;
    Glimit viewport{0, 4, 0, 4};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*m1a0,0 719,359E\x1b*m2a0,1 1,2E"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

class TestHp2648aText : public TestHp2648a
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648a::SetUp());
        ASSERT_NO_FATAL_FAILURE(activateWithViewport());
        Gtxfp font{1, GP_STRING};
        Gtxalign alignment{GAH_CENTER, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    }

    Gpoint anchor{0.5f, 0.25f};
};

TEST_F(TestHp2648aText, drawsCenteredNativeLabel)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m2a1b1m1np4Q\x1b*pfa50,25Z\x1b*lAB\r"}),
        readOutput());
}

struct Hp2648aLabelDirection
{
    Gpoint up;
    Gint selector;
    Gpoint end;
};

void PrintTo(const Hp2648aLabelDirection &value, std::ostream *out)
{
    *out << (value.selector - 1) * 90 << " degrees";
}

class TestHp2648aRotatedText : public TestHp2648aText,
    public testing::WithParamInterface<Hp2648aLabelDirection>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648aText::SetUp());
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
        Gpoint up = GetParam().up;
        ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    }
};

TEST_P(TestHp2648aRotatedText, drawsTheNativeRightAngleLabel)
{
    const std::string expected = std::to_string(GetParam().selector) + "np1Q\x1b*pfa50,25Z\x1b*lAB\r";

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(expected));
}

TEST_P(TestHp2648aRotatedText, reportsTheRotatedConcatenationPoint)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(GetParam().end.x, extent.concat.x);
    EXPECT_FLOAT_EQ(GetParam().end.y, extent.concat.y);
}

INSTANTIATE_TEST_SUITE_P(RightAngles, TestHp2648aRotatedText, testing::Values(
    Hp2648aLabelDirection{{-1, 0}, 2, {0.50f, 0.39f}},
    Hp2648aLabelDirection{{0, -1}, 3, {0.36f, 0.25f}},
    Hp2648aLabelDirection{{1, 0}, 4, {0.50f, 0.11f}}));


struct Hp2648aTextOrigin
{
    Gtxalign alignment;
    Gint selector;
    Gpoint lowerLeft;
};

void PrintTo(const Hp2648aTextOrigin &value, std::ostream *out)
{
    *out << "origin " << value.selector;
}

class TestHp2648aTextOrigin : public TestHp2648aText,
    public testing::WithParamInterface<Hp2648aTextOrigin>
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648aText::SetUp());
        Gtxalign alignment = GetParam().alignment;
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    }
};

TEST_P(TestHp2648aTextOrigin, mapsTheNineNativeOrigins)
{
    const std::string expected = std::to_string(GetParam().selector) + "Q\x1b*pfa50,25Z\x1b*lAB\r";

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(expected));
}

TEST_P(TestHp2648aTextOrigin, reportsTheExtentFromTheSelectedNativeOrigin)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(GetParam().lowerLeft.x, extent.corner_1.x);
    EXPECT_FLOAT_EQ(GetParam().lowerLeft.y, extent.corner_1.y);
}

INSTANTIATE_TEST_SUITE_P(NativeOrigins, TestHp2648aTextOrigin, testing::Values(
    Hp2648aTextOrigin{{GAH_LEFT, GAV_BOTTOM}, 1, {0.50f, 0.25f}},
    Hp2648aTextOrigin{{GAH_LEFT, GAV_HALF}, 2, {0.50f, 0.20f}},
    Hp2648aTextOrigin{{GAH_LEFT, GAV_TOP}, 3, {0.50f, 0.15f}},
    Hp2648aTextOrigin{{GAH_CENTER, GAV_BOTTOM}, 4, {0.43f, 0.25f}},
    Hp2648aTextOrigin{{GAH_CENTER, GAV_HALF}, 5, {0.43f, 0.20f}},
    Hp2648aTextOrigin{{GAH_CENTER, GAV_TOP}, 6, {0.43f, 0.15f}},
    Hp2648aTextOrigin{{GAH_RIGHT, GAV_BOTTOM}, 7, {0.36f, 0.25f}},
    Hp2648aTextOrigin{{GAH_RIGHT, GAV_HALF}, 8, {0.36f, 0.20f}},
    Hp2648aTextOrigin{{GAH_RIGHT, GAV_TOP}, 9, {0.36f, 0.15f}}),
    [](const testing::TestParamInfo<Hp2648aTextOrigin> &info)
    {
        return "Origin" + std::to_string(info.param.selector);
    });

TEST_F(TestHp2648aText, measuresTheBaselineOffsetFromTheNativeBottomOrigin)
{
    Gtxalign alignment{GAH_RIGHT, GAV_BASE};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.36f, extent.corner_1.x);
    EXPECT_FLOAT_EQ(0.23f, extent.corner_1.y);
    EXPECT_FLOAT_EQ(0.50f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.25f, extent.concat.y);
}


TEST_F(TestHp2648aText, reportsRealizedLabelExtent)
{
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "AB", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.43f, extent.corner_1.x);
    EXPECT_FLOAT_EQ(0.25f, extent.corner_1.y);
    EXPECT_FLOAT_EQ(0.57f, extent.corner_3.x);
    EXPECT_FLOAT_EQ(0.35f, extent.corner_3.y);
    EXPECT_FLOAT_EQ(0.57f, extent.concat.x);
}

class TestHp2648aSlantedText : public TestHp2648aText
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648aText::SetUp());
        Gtxfp font{GTXF_HP2648A_SLANTED, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    }
};

TEST_F(TestHp2648aSlantedText, selectsTheFixedSlantAndReusesIt)
{
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::string first = readOutput().bytes;
    const std::size_t offset = first.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, first.find("o1Q"));
    EXPECT_EQ("\x1b*pfa50,25Z\x1b*lAB\r", readOutput().bytes.substr(offset));
}

TEST_F(TestHp2648aSlantedText, restoresUprightGraphicsTextAfterASlantedLabel)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.substr(offset).find("\x1b*mP"));
}

TEST_F(TestHp2648aSlantedText, reportsTheFortyFiveDegreeSlantOverhang)
{
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.64f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.71f, extent.corner_3.x);
}


TEST_F(TestHp2648aSlantedText, fallsBackWhenTheSlantOverhangCrossesTheClip)
{
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gpoint nearEdge{0.80f, 0.25f};

    ASSERT_EQ(GERROR_NONE, gtext(&nearEdge, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes;
    EXPECT_EQ(std::string::npos, output.find("\x1b*l"));
    EXPECT_NE(std::string::npos, output.find("\x1b*pfa"));
}


TEST_F(TestHp2648aText, fallsBackToClippedStrokeText)
{
    anchor.x = 0.98f;
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const TerminalBytes output = readOutput();
    EXPECT_EQ(0u, output.bytes.find("\x1b*dC\x1b*m2a1B\x1b*pfa"));
    EXPECT_EQ(std::string::npos, output.bytes.find("\x1b*l"));
}

TEST_F(TestHp2648aText, replaysNativeLabelAtNewPosition)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    Glimit viewport{10, 110, 10, 110};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*m1a0,0 719,359E\x1b*m2A\x1b*pfa60,35Z\x1b*lAB\r"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

class TestHp2648aDotBatch : public TestHp2648a
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648a::SetUp());
        ASSERT_NO_FATAL_FAILURE(activateWithViewport());
        ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    }

    Gpoint dots[2]{{0.2f, 0.3f}, {0.6f, 0.7f}};
};

TEST_F(TestHp2648aDotBatch, plotsTheFirstAndLastVisibleDot)
{
    Gpoint points[]{{-0.05f, 0.1f}, dots[0], dots[1], {1.05f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m2a11B\x1b*pfa20,30db60,70Z"}), readOutput());
}

TEST_F(TestHp2648aDotBatch, usesBackgroundModeForTheWholeBatch)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(0));

    ASSERT_EQ(GERROR_NONE, gpolymarker(numOf(dots), dots));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m1a11B\x1b*pfa20,30db60,70Z"}), readOutput());
}

TEST_F(TestHp2648aDotBatch, restoresTheVectorPatternForTheNextLine)
{
    ASSERT_EQ(GERROR_NONE, gpolymarker(numOf(dots), dots));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t start = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(dots), dots));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1b*m1B\x1b*pfa20,30 60,70Z"}),
        (TerminalBytes{readOutput().bytes.substr(start)}));
}

TEST_F(TestHp2648aDotBatch, replaysTheBatchAtTheNewViewport)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(23));
    ASSERT_EQ(GERROR_NONE, gpolymarker(numOf(dots), dots));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t start = readOutput().bytes.size();
    Glimit viewport{0, 50, 0, 50};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.substr(start).find("\x1b*pfa10,15db30,35Z"));
}

TEST_F(TestHp2648a, clipsHollowBoundaryWithoutClosingAlongClipEdge)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    Gpoint points[]{{-0.5f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.75f}, {-0.5f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m2a1B\x1b*pfa0,25 50,25 50,75 0,75Z"}),
        readOutput());
}

class TestHp2648aSolidFill : public TestHp2648a
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648a::SetUp());
        ASSERT_NO_FATAL_FAILURE(activateWithViewport());
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    }

    void fillClippedRectangle()
    {
        Gpoint vertices[]{{-0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.75f}, {-0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(numOf(vertices), vertices));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_F(TestHp2648aSolidFill, clipsTheNativeSolidRectangleToInclusiveCorners)
{
    ASSERT_NO_FATAL_FAILURE(fillClippedRectangle());

    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m2a1b0,25 50,75E"}), readOutput());
}

TEST_F(TestHp2648aSolidFill, erasesTheSolidRectangleWithTheBackgroundMode)
{
    ASSERT_NO_FATAL_FAILURE(fillClippedRectangle());
    const std::size_t offset = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(0));

    ASSERT_NO_FATAL_FAILURE(fillClippedRectangle());

    EXPECT_EQ((TerminalBytes{"\x1b*m1a0,25 50,75E"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648aSolidFill, fillsTheInteriorOfANonrectangularPolygon)
{
    Gpoint triangle[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.5f, 0.75f}};
    const Gpoint inside{0.5f, 0.5f};
    Gint color = -1;
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(triangle), triangle));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &inside, &color));

    EXPECT_EQ(1, color);
}

TEST_F(TestHp2648aSolidFill, replaysTheSolidRectangleAtTheNewViewport)
{
    ASSERT_NO_FATAL_FAILURE(fillClippedRectangle());
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.substr(offset).find("0,16 32,48E"));
}

TEST_F(TestHp2648a, reportsSolidHollowAndPatternFillFacilities)
{
    Gint count = 0;
    Gflinter styles[4]{};
    Gflfac facilities{0, styles, nullptr, 0};

    const Gint status = ginqfillfacil(GWSTYPE_HP2648A, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(3, facilities.n_interiors);
    EXPECT_EQ(GHOLLOW, styles[0]);
    EXPECT_EQ(GSOLID, styles[1]);
    EXPECT_EQ(GPATTERN, styles[2]);
}

class TestHp2648aIndexedFill : public TestHp2648a
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2648a::SetUp());
        ASSERT_NO_FATAL_FAILURE(activateWithViewport());
        Gpoint size{0.08f, 0.08f};
        Gpoint reference{0.02f, 0.03f};
        Gint colors[64]{};
        colors[0] = 1;
        colors[25] = 1;
        Gptbundl tile{{8, 8}, colors};
        ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, numOf(colors), &tile));
        ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
        ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    }

    void fillTile()
    {
        Gpoint vertices[]{{-0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.75f}, {-0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(numOf(vertices), vertices));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

TEST_F(TestHp2648aIndexedFill, downloadsBottomUpRowsAtTheCorrectPhase)
{
    ASSERT_NO_FATAL_FAILURE(fillTile());

    EXPECT_NE(std::string::npos,
        readOutput().bytes.find("16 0 0 32 0 0 0 0D\x1b*m4a3b0,25 50,75E"));
}

TEST_F(TestHp2648aIndexedFill, reusesTheAreaRegisterForIdenticalTiles)
{
    ASSERT_NO_FATAL_FAILURE(fillTile());
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(fillTile());

    EXPECT_EQ((TerminalBytes{"\x1b*m0,25 50,75E"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648aIndexedFill, reportsBothColorsWrittenByJam)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_NO_FATAL_FAILURE(fillTile());
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_NO_FATAL_FAILURE(fillTile());
    const Gpoint foreground{0.02f, 0.27f};
    const Gpoint background{0.03f, 0.27f};
    Gint on = -1;
    Gint off = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &foreground, &on));
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &background, &off));

    EXPECT_EQ(1, on);
    EXPECT_EQ(0, off);
}

TEST_F(TestHp2648aIndexedFill, fillsRunsForATileWithAnIncompatibleDevicePeriod)
{
    Gpoint size{0.10f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));

    ASSERT_NO_FATAL_FAILURE(fillTile());

    const std::string output = readOutput().bytes;
    EXPECT_EQ(std::string::npos, output.find("\x1b*m4a3b"));
    EXPECT_NE(std::string::npos, output.find("\x1b*pfa0,75 1,75Z"));
}

TEST_F(TestHp2648aIndexedFill, replaysThePatternAfterErasingTheFullRaster)
{
    ASSERT_NO_FATAL_FAILURE(fillTile());
    const std::size_t offset = readOutput().bytes.size();
    Glimit viewport{8, 108, 8, 108};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{"\x1b*m1a1b0,0 719,359E\x1b*m4a3b8,33 58,83E"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648a, replaysHollowBoundaryAtNewScale)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*m1a0,0 719,359E\x1b*m2A\x1b*pfa16,16 48,16 48,48 16,16Z"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

TEST_F(TestHp2648a, reportsNativeStringAndStrokeFonts)
{
    Gtxfp fonts[13]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    const Gint status = ginqtextfacil(GWSTYPE_HP2648A, numOf(fonts), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_GE(count, numOf(fonts));
    ASSERT_EQ(numOf(fonts), facilities.fps);
    EXPECT_EQ(1, fonts[0].font);
    EXPECT_EQ(GP_STROKE, fonts[0].prec);
    EXPECT_EQ(1, fonts[10].font);
    EXPECT_EQ(GP_STRING, fonts[10].prec);
    EXPECT_EQ(GTXF_HP2648A_SLANTED, fonts[12].font);
}

TEST_F(TestHp2648a, usesHollowForUnsupportedHatchInterior)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHATCH));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m2a1B\x1b*pfa25,25 75,25 75,75 25,25Z"}),
        readOutput());
}

struct HpLinePattern
{
    const char *name;
    Gint type;
    const char *selection;
};

class TestHp2648aPattern : public TestHp2648a,
    public testing::WithParamInterface<HpLinePattern>
{
};

TEST_P(TestHp2648aPattern, selectsNativePattern)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    const HpLinePattern &pattern = GetParam();
    ASSERT_EQ(GERROR_NONE, gsetlinetype(pattern.type));
    Gpoint points[]{{0, 0}, {1, 1}};

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((TerminalBytes{std::string{"\x1b*dC"} + pattern.selection
        + "\x1b*pfa0,0 100,100Z"}), readOutput());
}

INSTANTIATE_TEST_SUITE_P(Standard, TestHp2648aPattern,
    testing::Values(HpLinePattern{"Dashed", GLN_DASHED, "\x1b*m2a4B"},
        HpLinePattern{"Dotted", GLN_DOTTED, "\x1b*m2a7B"},
        HpLinePattern{"DashDot", GLN_DASHDOT, "\x1b*m2a8B"}),
    [](const testing::TestParamInfo<HpLinePattern> &info) { return info.param.name; });

INSTANTIATE_TEST_SUITE_P(Additional, TestHp2648aPattern,
    testing::Values(HpLinePattern{"Preset2", GLN_HP2648A_PRESET_2, "\x1b*m2a5B"},
        HpLinePattern{"Preset3", GLN_HP2648A_PRESET_3, "\x1b*m2a6B"},
        HpLinePattern{"Preset6", GLN_HP2648A_PRESET_6, "\x1b*m2a9B"},
        HpLinePattern{"Preset7", GLN_HP2648A_PRESET_7, "\x1b*m2a10B"}),
    [](const testing::TestParamInfo<HpLinePattern> &info) { return info.param.name; });

TEST_F(TestHp2648a, reusesTheExpandedPatternAcrossClippedPaths)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP2648A_PRESET_7));
    Gpoint points[]{{-1, 0.5f}, {2, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string vector = "\x1b*pfa0,50 100,50Z";
    EXPECT_EQ((TerminalBytes{"\x1b*dC\x1b*m2a10B" + vector + vector}), readOutput());
}

TEST_F(TestHp2648a, reportsAllNativeLineTypes)
{
    Gint types[8]{};
    Gint count = 0;
    Glnfac facilities{};
    facilities.types = {numOf(types), types};

    const Gint status = ginqlinefacil(GWSTYPE_HP2648A, numOf(types), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(numOf(types), count);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
        GLN_HP2648A_PRESET_2, GLN_HP2648A_PRESET_3, GLN_HP2648A_PRESET_6, GLN_HP2648A_PRESET_7}),
        (std::vector<Gint>{std::begin(types), std::end(types)}));
}

TEST_F(TestHp2648a, replaysTheExpandedPatternAtTheNewViewport)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP2648A_PRESET_7));
    ASSERT_EQ(GERROR_NONE, gcreateseg(24));
    Gpoint points[]{{0.2f, 0.3f}, {0.6f, 0.7f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t start = readOutput().bytes.size();
    Glimit viewport{0, 50, 0, 50};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos,
        readOutput().bytes.substr(start).find("\x1b*m2a10B\x1b*pfa10,15 30,35Z"));
}

TEST_F(TestHp2648a, replaysRetainedPatternAndDrawingMode)
{
    ASSERT_NO_FATAL_FAILURE(activateWithViewport());
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(0));
    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t offset = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(1));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((TerminalBytes{"\x1b*m1b0,0 719,359E\x1b*m4B\x1b*pfa0,0 64,64Z"}),
        (TerminalBytes{readOutput().bytes.substr(offset)}));
}

} // namespace

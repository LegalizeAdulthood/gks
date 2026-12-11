#include <gks/aed512.h>
#include <gks/aed_color.h>
#include <gks/aed_profile.h>
#include <gks/aed_wire.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>

namespace
{
class TestAed512Type : public TestGKSOpen {};

TEST_F(TestAed512Type, advertisesTheNtscRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_AED512, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(483, size.raster.y);
}

TEST_F(TestAed512Type, keepsTheVisibleRasterInSuperoam)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_AED512_SUPEROAM, &size));

    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(483, size.raster.y);
}

TEST_F(TestAed512Type, reportsFourSimultaneousSuperoamColors)
{
    Gcofac colors{};
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqcolorfacil(GWSTYPE_AED512_SUPEROAM, 0, &count, &colors));

    EXPECT_EQ(4, colors.colors);
}

TEST_F(TestAed512Type, registersAnOutputInputWorkstation)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_AED512, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTIN, category);
}

TEST_F(TestAed512Type, opensAFileConnection)
{
    const char *path = "terminal-capture-aed512-lifecycle.bin";
    constexpr Gint id = 21;

    ASSERT_EQ(GERROR_NONE, gopenws(id, path, GWSTYPE_AED512));
    ASSERT_EQ(GERROR_NONE, gclosews(id));

    {
        std::ifstream input(path, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        EXPECT_EQ(31u + 3u + 255u * 3u + 6u, bytes.size() - 1u);
        EXPECT_EQ('\r', bytes.back());
    }

    std::filesystem::remove(path);
}

class TestAed512 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = true;
        stream = sink.get();
        workstation = gks::openAed512WithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

class TestAedRelativeCoordinates : public testing::TestWithParam<Gwstype>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        switch (GetParam())
        {
        case GWSTYPE_AED512: workstation = gks::openAed512WithSink(std::move(sink)); break;
        case GWSTYPE_AED512_SUPEROAM: workstation = gks::openAed512SuperoamWithSink(std::move(sink)); break;
        case GWSTYPE_AED767: workstation = gks::openAed767WithSink(std::move(sink)); break;
        case GWSTYPE_AED1024: workstation = gks::openAed1024WithSink(std::move(sink)); break;
        }
        ASSERT_NE(nullptr, workstation);
        stream->output.clear();
    }

    void draw(const std::vector<Gpoint> &points)
    {
        const Gtran pixels{{0, 300, 0, 300}, {0, 300, 0, 300}};
        workstation->polyline(points, pixels, GLN_SOLID, 1, 1, nullptr);
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_P(TestAedRelativeCoordinates, drawsAtTheSignedByteLimits)
{
    using terminal_test::TerminalBytes;
    const std::string expected{"Q\0\x28\x80l\x7f\x80", 7};

    draw({{40, 128}, {167, 0}});
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(expected))
        << testing::PrintToString(TerminalBytes{stream->output});
}

TEST_P(TestAedRelativeCoordinates, movesFromTheKnownAccessPosition)
{
    using terminal_test::TerminalBytes;
    draw({{40, 40}, {100, 100}});
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    draw({{227, 100}, {228, 100}});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ((TerminalBytes{std::string("i\x7f\0l\x01\0", 6)}),
        (TerminalBytes{stream->output}));
}

TEST_P(TestAedRelativeCoordinates, reseedsTheAccessPositionAfterAPartialWrite)
{
    draw({{40, 40}, {50, 50}});
    ASSERT_TRUE(workstation->update());
    stream->failNextWrite = true;
    draw({{51, 51}, {60, 60}});
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    draw({{61, 61}, {65, 65}});
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(std::string("Q\0==l\x04\x04", 7)))
        << testing::PrintToString(terminal_test::TerminalBytes{stream->output});
}

TEST_P(TestAedRelativeCoordinates, restartsARelativeRunAfterAnAbsoluteJump)
{
    const std::string vectors{"Q\0\0\x08m\x08\0\x04\0\x04\0\x04\0\0\0"
        "A\0\xdc\x08m\x04\0\x04\0\x04\0\x04\0\0\0", 30};

    draw({{-4, 8}, {8, 8}, {12, 8}, {16, 8}, {20, 8},
        {220, 8}, {224, 8}, {228, 8}, {232, 8}, {236, 8}});
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(vectors))
        << testing::PrintToString(terminal_test::TerminalBytes{stream->output});
}

TEST_P(TestAedRelativeCoordinates, usesIndividualVectorsWhenABatchCostsMore)
{
    const std::string vectors{"Q\0\x04\x08l\x04\0l\x04\0", 10};

    draw({{4, 8}, {8, 8}, {12, 8}});
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(vectors))
        << testing::PrintToString(terminal_test::TerminalBytes{stream->output});
}

TEST_P(TestAedRelativeCoordinates, usesTheQualifiedRectangleFormAtThePositiveLimit)
{
    const Gtran pixels{{0, 300, 0, 300}, {0, 300, 0, 300}};
    const gks::FillArea area{{{40, 40}, {167, 40}, {167, 50}, {40, 50}},
        std::nullopt, GSOLID, 1, 1, {}, {}, {}, {}};

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    const std::string expected = GetParam() == GWSTYPE_AED1024
        ? std::string("Q\0((,\x7f\x0a", 7) : std::string("Q\0((o\0\xa7\x32", 8);
    EXPECT_NE(std::string::npos, stream->output.find(expected))
        << testing::PrintToString(terminal_test::TerminalBytes{stream->output});
}

TEST_P(TestAedRelativeCoordinates, keepsTheAbsoluteRectangleWhenTheDeltaIsTooLarge)
{
    const Gtran pixels{{0, 300, 0, 300}, {0, 300, 0, 300}};
    const gks::FillArea area{{{40, 40}, {168, 40}, {168, 50}, {40, 50}},
        std::nullopt, GSOLID, 1, 1, {}, {}, {}, {}};

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(std::string("Q\0((o\0\xa8\x32", 8)))
        << testing::PrintToString(terminal_test::TerminalBytes{stream->output});
}

INSTANTIATE_TEST_SUITE_P(Devices, TestAedRelativeCoordinates,
    testing::Values(GWSTYPE_AED512, GWSTYPE_AED512_SUPEROAM, GWSTYPE_AED767, GWSTYPE_AED1024));

class TestAed512Superoam : public testing::Test
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openAed512SuperoamWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestAed512Superoam, selectsTwoPlaneMemoryAndItsMasks)
{
    EXPECT_EQ(std::string("\x1bG1888NHS-\x01&E\x01\x01g\x01\0\xe2[\0L\x03M\x03\x03\x03\x03",
        28), stream->output.substr(0, 28));
}

TEST_F(TestAed512Superoam, readsAnIndexBeyondTheVisibleWindow)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    const Gtran transform{{0, 1023, 0, 1023}, {0, 1023, 0, 1023}};
    ASSERT_TRUE(workstation->drawMarker({900, 850}, transform, nullptr, GMK_DOT, 1, 3, 0));
    ASSERT_TRUE(workstation->update());
    Gint value = -1;

    ASSERT_TRUE(workstation->readPixels({900, 850}, {1, 1}, &value, 1));

    EXPECT_EQ(3, value);
}

TEST_F(TestAed512, entersTheInterpreterOnADuplexConnection)
{
    EXPECT_EQ(std::string("\x1bG1888NHS-\0&E\x01\x01g\x01\0\xe2[\0L\xffM\xff\xff\xff\xff" "1\xff\xff", 31),
        stream->output.substr(0, 31));
}

TEST(TestAedWire, separatesTheAed512VisibleRasterFromMemory)
{
    const gks::aed::Profile profile = gks::aed::profile512(gks::aed512NtscHeight);

    EXPECT_EQ(483, profile.raster.y);
    EXPECT_EQ(512, profile.memory.y);
}

TEST(TestAedWire, selectsTheCcirRaster)
{
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    Hp2393aStream *stream = sink.get();

    const std::unique_ptr<gks::Workstation> ws =
        gks::openAed512WithSink(std::move(sink), gks::aed512CcirHeight);

    ASSERT_TRUE(ws);
    EXPECT_EQ(512, ws->rasterSize()->y);
    EXPECT_EQ(std::string("g\x01\0\xff", 4), stream->output.substr(15, 4));
}

TEST_F(TestAed512, exitsWithoutClearingTheDisplay)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\r", stream->output);
}

TEST_F(TestAed512, realizesPaletteComponentsAtEightBits)
{
    const Gcobundl color{0.5f, 0, 1};

    const Gcobundl realized = gks::realizeAedColor(color);

    EXPECT_FLOAT_EQ(128.0f / 255.0f, realized.red);
}

TEST_F(TestAed512, coalescesContiguousPaletteChanges)
{
    stream->output.clear();

    workstation->setColor(254, {0, 0, 1});
    workstation->setColor(255, {1, 0.5f, 0});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("K\xfe\x02\0\0\xff\xff\x80\0", 9), stream->output);
}

TEST_F(TestAed512, recoversPaletteChangesAfterAnInterruptedWrite)
{
    stream->output.clear();
    stream->failNextWrite = true;
    const std::string update("K\0\x01\xff\0\0", 6);

    workstation->setColor(0, {1, 0, 0});
    ASSERT_FALSE(workstation->update());
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(update, stream->output.substr(0, update.size()));
    EXPECT_EQ(update, stream->output.substr(37));
}

TEST_F(TestAed512, clearsAllPlanesWithoutReselectingDisplayState)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("~~", stream->output);
}

TEST_F(TestAed512, reusesTheCurrentPositionAndColor)
{
    stream->output.clear();

    workstation->polyline({{0, 0}, {1, 1}}, transform, GLN_SOLID, 200, 1, nullptr);
    workstation->polyline({{1, 1}, {0, 0}}, transform, GLN_SOLID, 200, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\xc8Q\0\0\0l\x64\x64l\x9c\x9c", 12), stream->output);
}

TEST_F(TestAed512, batchesConnectedRelativeVectors)
{
    stream->output.clear();

    workstation->polyline({{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}},
        transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x01Q\0\0\0m\x64\0\0\x64\x9c\0\0\x9c\0\0", 17),
        stream->output);
}

TEST_F(TestAed512, sendsTheManualAlternatingDotPatternOnlyOnce)
{
    stream->output.clear();

    workstation->polyline({{0, 0}, {1, 0}}, transform, GLN_DOTTED, 1, 1, nullptr);
    workstation->polyline({{1, 0}, {0, 0}}, transform, GLN_DOTTED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x01" "1\xaa\xffQ\0\0\0l\x64\0l\x9c\0", 15),
        stream->output);
}

TEST_F(TestAed512, usesSolidStrokesForUnsupportedNativeWidths)
{
    stream->output.clear();

    workstation->polyline({{0.1f, 0.5f}, {0.9f, 0.5f}}, transform,
        GLN_SOLID, 1, 3, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(std::string("l\x50\0", 3)));
}

TEST_F(TestAed512, plotsNativeDotsInTheRequestedIndexWithoutMovingCap)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({0.5f, 0.5f}, transform, nullptr, GMK_DOT, 1, 255, 0));
    ASSERT_TRUE(workstation->drawMarker({0.5f, 0.5f}, transform, nullptr, GMK_DOT, 1, 15, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\0\x32\x32T\xffT\x0f", 8), stream->output);
}

TEST_F(TestAed512, drawsANativeCircleAtTheMarkerCenter)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({0.5f, 0.5f}, transform, nullptr,
        GMK_CIRCLE, 1, 2, 3));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\0\x32\x32" "C\x02O\x03", 8), stream->output);
}

TEST_F(TestAed512, writesNativePrintableLabels)
{
    const gks::Text label{{0.2f, 0.2f}, {0.08f, 0}, {0, 0.08f}, "A",
        std::nullopt, {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 2, 1, 0};
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x02^15\x06\x09LQ\0\x14\x14\rA\x1b", 15), stream->output);
}

TEST_F(TestAed512, reportsTheNativeLabelAdvance)
{
    const gks::Text label{{0.2f, 0.2f}, {0.08f, 0}, {0, 0.08f}, "AB",
        std::nullopt, {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 2, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, transform, extent));

    EXPECT_FLOAT_EQ(0.32f, extent.concat.x);
}

TEST_F(TestAed512, fillsAnInclusiveNativeRectangle)
{
    const gks::FillArea area{{{0.25f, 0.25f}, {0.50f, 0.25f}, {0.50f, 0.50f}, {0.25f, 0.50f}},
        std::nullopt, GSOLID, 1, 255, {}, {}, {}, {}};
    stream->output.clear();

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\xffQ\0\x19\x19o\0\x32\x32", 10), stream->output);
}

TEST_F(TestAed512, fillsOtherPolygonsWithSharedScanlines)
{
    const gks::FillArea area{{{0.25f, 0.25f}, {0.50f, 0.25f}, {0.50f, 0.50f}},
        std::nullopt, GSOLID, 1, 2, {}, {}, {}, {}};
    stream->output.clear();

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find('l'));
}

TEST_F(TestAed512, writesCountedRowsWithBinaryPaletteIndices)
{
    const Gtran pixels{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::CellArray cells{{{0, 3}, {3, 2}}, {3, 1}, 3, {0, 27, 255}, {}};
    stream->output.clear();

    workstation->cellArray(cells, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\0\0\x03u\0\x03\0\x1b\xff", 10), stream->output);
}

TEST_F(TestAed512, usesRunsForRepeatedPaletteIndices)
{
    const Gtran pixels{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::CellArray cells{{{0, 3}, {40, 2}}, {1, 1}, 1, {200}, {}};
    stream->output.clear();

    workstation->cellArray(cells, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\0\0\x03s\x28\xc8\0", 8), stream->output);
}

TEST_F(TestAed512, splitsAFullByteRunBeforeTheReservedCountMarker)
{
    const Gtran pixels{{0, 511, 0, 511}, {0, 511, 0, 511}};
    const gks::CellArray cells{{{10, 3}, {280, 2}}, {1, 1}, 1, {200}, {}};
    stream->output.clear();

    workstation->cellArray(cells, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\0\x0a\x03s\xfe\xc8\x10\xc8\0", 10), stream->output);
}

TEST_F(TestAed512, readsOneBinaryPixelAndLeavesTheNextByteQueued)
{
    Gint pixel = -1;
    stream->replies.emplace_back("\xff" "K", 2);
    stream->output.clear();

    ASSERT_TRUE(workstation->readPixels({511, 482}, {1, 1}, &pixel, 1));

    EXPECT_EQ(255, pixel);
    EXPECT_EQ(std::string("Q\x11\xff\xe2Y", 5), stream->output);
    ASSERT_FALSE(stream->replies.empty());
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed512, preservesThePixelOnAClosedReply)
{
    Gint pixel = -1;

    EXPECT_FALSE(workstation->readPixels({0, 0}, {1, 1}, &pixel, 1));

    EXPECT_EQ(-1, pixel);
}

TEST_F(TestAed512, reportsKnownClearPixelsForWriteOnlyConnections)
{
    stream->duplex = false;
    ASSERT_TRUE(workstation->clear(GALWAYS));
    Gint pixel = -1;

    ASSERT_TRUE(workstation->readPixels({0, 0}, {1, 1}, &pixel, 1));

    EXPECT_EQ(0, pixel);
}

TEST_F(TestAed512, readsScanRowsInTopDownOrder)
{
    std::array<Gint, 6> pixels{};
    stream->replies.emplace_back("\xff\0", 2);
    stream->replies.emplace_back("\x1b\x7fK", 3);
    stream->output.clear();

    ASSERT_TRUE(workstation->readPixels({0, 1}, {2, 2}, pixels.data(), 3));

    EXPECT_EQ((std::array<Gint, 6>{255, 0, 0, 27, 127, 0}), pixels);
    EXPECT_EQ(std::string("Q\0\0\x01r\0\x01\0t", 9), stream->output);
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed512, readsTheTerminatorAfterAnEntireRun)
{
    std::array<Gint, 12> pixels{};
    stream->replies.emplace_back("\x0c\xff\0K", 4);
    stream->output.clear();

    ASSERT_TRUE(workstation->readPixels({0, 0}, {12, 1}, pixels.data(), 12));

    EXPECT_TRUE(std::all_of(pixels.begin(), pixels.end(), [](Gint pixel) {return pixel == 255;}));
    EXPECT_EQ(std::string("Q\0\0\0r\0\x0b\0a", 9), stream->output);
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed512, rejectsATruncatedRasterWithoutPublishingPartialPixels)
{
    std::array<Gint, 2> pixels{5, 6};
    stream->replies.emplace_back(1, '\0');

    EXPECT_FALSE(workstation->readPixels({0, 0}, {2, 1}, pixels.data(), 2));

    EXPECT_EQ((std::array<Gint, 2>{5, 6}), pixels);
}

class TestAed512Requests : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 21;
    Hp2393aStream *stream = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            sink->duplex = true;
            stream = sink.get();
            return gks::openAed512WithSink(std::move(sink));
        });
        const Gint status = gopenws(wsId, nullptr, GWSTYPE_AED512);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        Glimit viewport{0, 96, 0, 96};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        TestGKSOpen::TearDown();
    }

    static std::string position(Gipoint value)
    {
        std::string bytes;
        gks::aed::appendPoint(bytes, value);
        return bytes;
    }
};

TEST_F(TestAed512Requests, returnsTheEchoedJoystickPosition)
{
    stream->replies = {"a", position({48, 48})};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.y);
    EXPECT_NE(std::string::npos, stream->output.find("Ujd5"));
}

TEST_F(TestAed512Requests, selectsNativeLocatorCrosshairEcho)
{
    const Gloc initial{0, {0.5f, 0.5f}};
    const Gdefloc setup{3, {0, 96, 0, 96}, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    stream->replies = {"a", position({48, 48})};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, stream->output.find(std::string("]+\0\xff", 4)));
}

TEST_F(TestAed512Requests, restoresTheCursorShapeWhenEventEchoEnds)
{
    const Gloc initial{0, {0.5f, 0.5f}};
    const Gdefloc setup{3, {0, 96, 0, 96}, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));

    EXPECT_EQ(std::string("d5]X\0\xff", 6), stream->output);
}

TEST_F(TestAed512Requests, collectsMultipleStrokePositions)
{
    stream->replies = {"a", position({30, 40}), ".", position({48, 48})};
    Gpoint points[3]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, 3, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(2u, result.count);
}

TEST_F(TestAed512Requests, acceptsKeyboardValuator)
{
    stream->replies = {"0.25\r"};
    Gqval result{};

    ASSERT_EQ(GERROR_NONE, greqval(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.25f, result.value);
}

TEST_F(TestAed512Requests, acceptsKeyboardChoice)
{
    stream->replies = {"3\r"};
    Gchoice result{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &result));

    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(3, result.choice);
}

TEST_F(TestAed512Requests, acceptsKeyboardString)
{
    stream->replies = {"ab\r"};
    char result[3]{};
    Gistat status = GNONE;

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, result, sizeof(result), &status));

    ASSERT_EQ(GOK, status);
    EXPECT_STREQ("ab", result);
}

TEST_F(TestAed512Requests, picksTheRetainedSegment)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
    stream->replies = {"a", position({48, 48})};
    Gqpick result{};

    ASSERT_EQ(GERROR_NONE, greqpick(wsId, 1, &result));

    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(1, result.pick.segment);
}

TEST_F(TestAed512Requests, cancelsAnEchoedRequest)
{
    stream->replies = {"\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(GNONE, result.status);
    EXPECT_NE(std::string::npos, stream->output.find("Ud5"));
}

TEST_F(TestAed512Requests, samplesAFragmentedJoystickPosition)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    const std::string response = position({48, 48});
    stream->replies = {response.substr(0, 1), response.substr(1)};
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_FLOAT_EQ(0.5f, result.position.x);
    EXPECT_FLOAT_EQ(0.5f, result.position.y);
}

TEST_F(TestAed512Requests, queuesLocatorPositionBeforePublishingTheTrigger)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));
    stream->replies = {"a", position({48, 48})};
    Gevent event{};
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));

    ASSERT_EQ(GLOCATOR, event.inputClass);
    ASSERT_EQ(GERROR_NONE, ggetloc(&result));
    EXPECT_FLOAT_EQ(0.5f, result.position.x);
}

TEST_F(TestAed512Requests, rearmsContinuousInputAfterDrawing)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));
    Gloc result{};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint path[]{{0, 0}, {1, 1}};
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, path));
    stream->replies = {position({48, 48})};
    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_EQ(0u, stream->output.find("d5"));
    EXPECT_NE(std::string::npos, stream->output.find('U'));
}

class TestAed512Tablet : public testing::Test
{
protected:
    Hp2393aStream *tablet = nullptr;
    std::unique_ptr<gks::Workstation> ws;
    gks::RequestInput *input = nullptr;

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        tablet = sink.get();
        tablet->duplex = true;
        ws = gks::openAed512WithSink(std::move(sink), 483, gks::aed::TabletMapping{100, 200, 7, 8});
        ASSERT_TRUE(ws);
        input = ws->requestInput();
        ASSERT_TRUE(input);
        tablet->output.clear();
    }

    void TearDown() override
    {
        if (input)
        {
            input->end();
        }
    }
};

TEST_F(TestAed512Tablet, ignoresUnmappedCoordinatesBeforeReadingAPenHit)
{
    tablet->replies = {std::string("\x1d\x11\0\x15\0\x10", 6),
        std::string("\x1d\x01\0\x30", 4), std::string("\0\x30", 2)};
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    const gks::InputEvent position = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(48, position.position.x);
    EXPECT_FLOAT_EQ(48, position.position.y);
}

TEST_F(TestAed512Tablet, enablesTabletReportsOnlyForAnInputSession)
{
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    input->end();

    EXPECT_EQ(std::string("2\0\x64\0\xc8\x07\x08" "3\x1d" "3\0", 11), tablet->output);
}

TEST_F(TestAed512Tablet, usesTheNativeTabletReadForSampling)
{
    tablet->replies = {std::string("\x1d\0\0\x30\0\x30", 6)};
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);

    EXPECT_EQ(gks::InputEventKind::Position, input->poll().kind);
    EXPECT_NE(std::string::npos, tablet->output.find('|'));
}

TEST_F(TestAed512Tablet, switchesBackToAsynchronousReportsAfterSampling)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);
    input->poll();
    tablet->output.clear();

    input->stopContinuousInput();

    EXPECT_EQ(std::string("\x85\0" "3\0", 4), tablet->output);
}

class TestAed512LineTexture : public TestAed512
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestAed512::SetUp());
        stream->output.clear();
    }

    const Gtran pixels{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const std::vector<Gpoint> corner{{10, 10}, {26, 10}, {26, 26}};
};

TEST_F(TestAed512LineTexture, usesOneDashedStyleAcrossWholePeriods)
{
    workstation->polyline(corner, pixels, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(std::string("1\x0f\x55", 3)));
    EXPECT_EQ(stream->output.find(std::string("1\x0f\x55", 3)),
        stream->output.rfind(std::string("1\x0f\x55", 3)));
}

TEST_F(TestAed512LineTexture, preservesTheDottedPhaseAtAnEvenCorner)
{
    workstation->polyline(corner, pixels, GLN_DOTTED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(std::string("1\xaa\xff", 3)));
}

TEST_F(TestAed512LineTexture, usesSharedStrokesWhenTheCornerIsBetweenPeriods)
{
    const std::vector<Gpoint> betweenPeriods{{10, 10}, {25, 10}, {25, 26}};

    workstation->polyline(betweenPeriods, pixels, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find(std::string("1\x0f\x55", 3)));
}

TEST_F(TestAed512LineTexture, usesSharedStrokesWhenTheClipCutsThePath)
{
    const Glimit clip{11, 90, 0, 100};

    workstation->polyline(corner, pixels, GLN_DASHED, 1, 1, &clip);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find(std::string("1\x0f\x55", 3)));
}

class TestAed512LabelSpacing : public TestAed512
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestAed512::SetUp());
        stream->output.clear();
    }

    const Gtran pixels{{0, 100, 0, 100}, {0, 100, 0, 100}};
    gks::Text label{{10, 20}, {8, 0}, {0, 8}, "AB", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0.25f};
};

TEST_F(TestAed512LabelSpacing, setsTheMatchedHorizontalStep)
{
    workstation->drawText(label, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(std::string("^15\x08\x09L", 6)));
}

TEST_F(TestAed512LabelSpacing, usesTheRealizedAdvanceForExtent)
{
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, pixels, extent));

    EXPECT_FLOAT_EQ(26, extent.concat.x);
}

TEST_F(TestAed512LabelSpacing, fallsBackForAFractionalHorizontalStep)
{
    label.spacing = 0.125f / 2;

    workstation->drawText(label, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("\rAB"));
}

TEST_F(TestAed512, establishesTheCompletePaletteWithTwoBoundedTransfers)
{
    constexpr std::size_t firstTable = 31;
    constexpr std::size_t secondTable = firstTable + 3 + 255 * 3;

    EXPECT_EQ(std::string("K\0\xff\0\0\0\xff\0\0", 9), stream->output.substr(firstTable, 9));
    EXPECT_EQ(std::string("K\xff\x01\0\0\0", 6), stream->output.substr(secondTable, 6));
}

TEST_F(TestAed512, retainsKnownPixelsOutsideAnUnverifiedVector)
{
    stream->duplex = false;
    ASSERT_TRUE(workstation->clear(GALWAYS));
    Gint pixel = -1;

    workstation->polyline({{0, 0}, {1, 1}}, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());
    ASSERT_TRUE(workstation->readPixels({511, 482}, {1, 1}, &pixel, 1));

    EXPECT_EQ(0, pixel);
}

TEST_F(TestAed512Requests, suspendsIdleCursorTrackingForPixelInquiry)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    stream->output.clear();
    stream->replies.emplace_back(1, '\xfe');
    const Gpoint point{0.5f, 0.5f};
    Gint index = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &point, &index));

    EXPECT_EQ(254, index);
    EXPECT_EQ(std::string("d5Q\0\x30\x30Y", 7), stream->output);
}

TEST_F(TestAed512Type, advertisesThePredefinedIndexedColors)
{
    Gcobundl value{};

    ASSERT_EQ(GERROR_NONE, ginqpredcolorrep(GWSTYPE_AED512, 5, &value));

    EXPECT_FLOAT_EQ(1, value.red);
    EXPECT_FLOAT_EQ(0, value.green);
    EXPECT_FLOAT_EQ(1, value.blue);
}

TEST_F(TestAed512Requests, replaysRetainedVectorsAfterAGksClear)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint points[]{{0.25f, 0.25f}, {0.50f, 0.50f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_NE(std::string::npos, stream->output.find(std::string("~i\xe8\xe8l\x18\x18", 7)))
        << testing::PrintToString(terminal_test::TerminalBytes{stream->output});
}

TEST_F(TestAed512, mapsTheRawJoystickWhenEchoIsDisabled)
{
    gks::RequestInput *input = workstation->requestInput();
    stream->replies = {"a", std::string("\x01\0\xff", 3)};
    stream->output.clear();

    ASSERT_TRUE(input->begin({GNOECHO, {0, 100, 0, 100}}));
    const gks::InputEvent position = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(0, position.position.x);
    EXPECT_FLOAT_EQ(100, position.position.y);
    EXPECT_EQ("q", stream->output);

    input->end();
}

struct AedEventCase
{
    Gint (*setMode)(Gint wsId, Gint device, Gimode mode, Gesw echo);
    Giclass inputClass;
    const char *name;
    const char *keys;
    bool positional;
};

void PrintTo(const AedEventCase &input, std::ostream *output)
{
    *output << input.name;
}

class TestAed512Events : public TestAed512Requests,
    public testing::WithParamInterface<AedEventCase> {};

TEST_P(TestAed512Events, publishesTheSubscribedClass)
{
    const AedEventCase &input = GetParam();
    ASSERT_EQ(GERROR_NONE, input.setMode(wsId, 1, GEVENT, GECHO));
    stream->replies = {input.keys};
    if (input.positional)
    {
        stream->replies.push_back(position({48, 48}));
    }
    Gevent event{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));

    EXPECT_EQ(input.inputClass, event.inputClass);
}

INSTANTIATE_TEST_SUITE_P(Classes, TestAed512Events, testing::Values(
    AedEventCase{gsetstrokemode, GISTROKE, "Stroke", ".", true},
    AedEventCase{gsetvalmode, GVALUATOR, "Valuator", "0.25\r", false},
    AedEventCase{gsetchoicemode, GCHOICE, "Choice", "3\r", false},
    AedEventCase{gsetpickmode, GPICK, "Pick", ".", true},
    AedEventCase{gsetstringmode, GISTRING, "String", "words\r", false}),
    [](const testing::TestParamInfo<AedEventCase> &info) { return info.param.name; });

TEST(TestAedWire, packsTheManualMoveExample)
{
    std::string bytes = "Q";

    gks::aed::appendPoint(bytes, {100, 250});

    EXPECT_EQ(std::string("Q\x00\x64\xfa", 4), bytes);
}

TEST(TestAedWire, preservesCoordinateHighNibbles)
{
    std::string bytes;

    gks::aed::appendPoint(bytes, {511, 482});

    EXPECT_EQ(std::string("\x11\xff\xe2", 3), bytes);
}

TEST(TestAedWire, decodesPackedPositionOnlyAfterAllBytesArrive)
{
    const std::string bytes("\x11\xff\xe2", 3);

    const std::optional<Gipoint> position = gks::aed::decodePoint(bytes);

    ASSERT_TRUE(position);
    EXPECT_EQ(511, position->x);
    EXPECT_EQ(482, position->y);
}

TEST(TestAedWire, rejectsAFragmentOfAPosition)
{
    EXPECT_FALSE(gks::aed::decodePoint(std::string("\x11\xff", 2)));
}

TEST(TestAedWire, writesCountsAndPixelsWithoutEscaping)
{
    std::string bytes;

    gks::aed::appendWord(bytes, 256);
    gks::aed::appendByte(bytes, 27);
    gks::aed::appendByte(bytes, 255);

    EXPECT_EQ(std::string("\x01\x00\x1b\xff", 4), bytes);
}
}

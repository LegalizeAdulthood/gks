#include <gks/aed1024.h>
#include <gks/aed_wire.h>
#include <gks/terminal_escapes.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <ostream>

namespace
{
class TestAed1024Type : public TestGKSOpen {};

TEST_F(TestAed1024Type, advertisesTheStandardVisibleRaster)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_AED1024, &size));

    EXPECT_EQ(1024, size.raster.x);
    EXPECT_EQ(767, size.raster.y);
}

TEST_F(TestAed1024Type, advertisesOutputAndInput)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_AED1024, &category));

    EXPECT_EQ(GOUTIN, category);
}

TEST(TestAed1024Connection, selectsTheAlternateWindowOnAFileConnection)
{
    const char *path = "terminal-capture-aed1024-alternate.bin";

    std::unique_ptr<gks::Workstation> ws =
        gks::openAed1024("raster=1024x768:terminal-capture-aed1024-alternate.bin");

    ASSERT_TRUE(ws);
    ASSERT_TRUE(ws->rasterSize());
    EXPECT_EQ(768, ws->rasterSize()->y);

    EXPECT_TRUE(ws->close());
    ws.reset();
    std::filesystem::remove(path);
}

TEST(TestAed1024Connection, rejectsTheMemoryHeightAsAVisibleWindow)
{
    EXPECT_FALSE(gks::openAed1024("raster=1024x1024:terminal-capture-aed1024-invalid.bin"));
}

class TestAed1024 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran pixels{{0, 1023, 0, 766}, {0, 1023, 0, 766}};

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        workstation = open(std::move(sink));
        ASSERT_TRUE(workstation);
    }

    virtual std::unique_ptr<gks::Workstation> open(std::unique_ptr<gks::TerminalByteSink> sink)
    {
        return gks::openAed1024WithSink(std::move(sink));
    }
};

TEST_F(TestAed1024, establishesSolidIndexedGraphicsWithoutTheGreenGrid)
{
    const std::string expected("\x1bG1888NHS&E\x01\x01g\x02\0\xfe"
        "[\0L\xffM\xff\xff\xff\xff\x82\0\"\0\x83\0" "1\xff\xff", 35);

    EXPECT_EQ(expected, stream->output.substr(0, expected.size()));
}

TEST_F(TestAed1024, restoresGraphicsDefaultsAfterAnInterruptedWrite)
{
    stream->failNextWrite = true;
    workstation->setColor(255, {1, 1, 1});
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_NE(std::string::npos, stream->output.find(std::string("\x83\0" "1\xff\xff~", 6)));
}

TEST_F(TestAed1024, leavesTheFramebufferIntactOnClose)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\r", stream->output);
}

TEST_F(TestAed1024, selectsANativeScaledCirclePastTheAed767Edge)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({950, 665}, pixels, nullptr, GMK_CIRCLE, 2, 4, 6));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\x32\xb6\x99" "C\x04O\x06", 8), stream->output);
}

TEST_F(TestAed1024, leavesClippedCirclesToSharedStrokes)
{
    const Glimit clip{948, 960, 650, 690};
    stream->output.clear();

    EXPECT_FALSE(workstation->drawMarker({950, 665}, pixels, &clip, GMK_CIRCLE, 2, 4, 6));

    ASSERT_TRUE(workstation->update());
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestAed1024, clipsAndConnectsNativeVectorsAtTheRightEdge)
{
    stream->output.clear();

    workstation->polyline({{1000, 600}, {1040, 600}}, pixels, GLN_SOLID, 9, 1, nullptr);
    workstation->polyline({{1023, 600}, {1010, 650}}, pixels, GLN_SOLID, 9, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x09Q\x32\xe8\x58" "A\x32\xff\x58" "A\x32\xf2\x8a", 14),
        stream->output);
}

TEST_F(TestAed1024, batchesSameColorDotsAcrossTheAed767Edge)
{
    const std::array<Gpoint, 3> dots{{{760, 520}, {768, 521}, {770, 523}}};
    stream->output.clear();

    EXPECT_EQ(dots.size(), workstation->drawDotBatch(dots.data(), dots.size(), pixels, nullptr, 9));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\x22\xf8\x08T\x09" "C\x09k\x08\x01\x02\x02\0\0", 15), stream->output);
}

TEST_F(TestAed1024, splitsNativeDotBatchesAtTheClip)
{
    const std::array<Gpoint, 4> dots{{{760, 520}, {768, 521}, {770, 523}, {800, 524}}};
    const Glimit clip{700, 780, 400, 600};
    stream->output.clear();

    const std::size_t count = workstation->drawDotBatch(dots.data(), dots.size(), pixels, &clip, 9);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(3u, count);
}

TEST_F(TestAed1024, continuesVectorsFromTheEndOfTheDotBatch)
{
    const std::array<Gpoint, 3> dots{{{760, 520}, {768, 521}, {770, 523}}};
    ASSERT_EQ(dots.size(), workstation->drawDotBatch(dots.data(), dots.size(), pixels, nullptr, 9));
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->polyline({dots.back(), {772, 524}}, pixels, GLN_SOLID, 9, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("A\x32\x04\x0c", 4), stream->output);
}

TEST_F(TestAed1024, reusesTheBitmapDefinitionForAMarker)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->drawMarker({900, 555}, pixels, nullptr, GMK_PLUS, 1, 2, 3));
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({920, 555}, pixels, nullptr, GMK_PLUS, 1, 2, 3));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find(std::string("7\x01", 2)));
    EXPECT_NE(std::string::npos, stream->output.find(std::string("8\x01\0\0\0", 5)));
}

TEST_F(TestAed1024, redefinesAUsedGlyphAfterAnInterruptedWrite)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->drawMarker({900, 555}, pixels, nullptr, GMK_PLUS, 1, 2, 3));
    ASSERT_TRUE(workstation->update());
    stream->failNextWrite = true;
    workstation->setColor(2, {0.2f, 0.3f, 0.4f});
    ASSERT_FALSE(workstation->update());
    ASSERT_TRUE(workstation->clear(GALWAYS));
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({920, 555}, pixels, nullptr, GMK_PLUS, 1, 2, 3));
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(std::string("7\x01", 2)));
}

TEST_F(TestAed1024, anchorsNativeTextAtTheSelectedMargin)
{
    const gks::Text label{{900, 550}, {8, 0}, {0, 8}, "AB", std::nullopt,
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 2, 1, 0};
    stream->output.clear();
    Gextent extent{};

    workstation->drawText(label, pixels);
    ASSERT_TRUE(workstation->update());
    ASSERT_TRUE(workstation->textExtent(label, pixels, extent));

    EXPECT_FLOAT_EQ(912, extent.concat.x);
    EXPECT_NE(std::string::npos, stream->output.find("G3DDDNMAR900.1023.SEN1888N"));
    EXPECT_NE(std::string::npos, stream->output.find("\rAB\x1bG3DDDNMAR0.0.SEN1888N"));
}

TEST_F(TestAed1024, drawsEligibleStrokeTextThroughCachedGlyphs)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    const gks::Text label{{900, 550}, {8, 0}, {0, 8}, "AA", std::nullopt,
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STROKE}, 2, 1, 0};
    stream->output.clear();

    workstation->drawText(label, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find(std::string("8\x01\0\0\0", 5)));
}

TEST_F(TestAed1024, usesStrokesWhenTheAnchorIsOutsideTheNativeMarginRange)
{
    const gks::Text label{{0, 550}, {8, 0}, {0, 8}, "AB", std::nullopt,
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 2, 1, 0};
    stream->output.clear();

    workstation->drawText(label, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("\rAB"));
    EXPECT_FALSE(stream->output.empty());
}

class TestAed1024Gks : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 23;
    Hp2393aStream *stream = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            stream->duplex = true;
            return gks::openAed1024WithSink(std::move(sink));
        });
        const Gint opened = gopenws(wsId, nullptr, GWSTYPE_AED1024);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, opened);
        stream->output.clear();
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
};

class TestAed1024FramebufferCopy : public TestAed1024Gks
{
protected:
    Gint copy(const Gpixelcopy &request)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_DISPLAY_COPY_PIXELS, &input, 0, nullptr, nullptr);
    }
};

TEST_F(TestAed1024FramebufferCopy, sendsTheDocumentedCopyAndAreaCommands)
{
    const Gpixelcopy request{{10, 20}, {40, 50}, {4, 5}};
    std::string expected("Q\0\x0a\x10r\0\x0d\x14+\0\x28\x2e", 12);

    ASSERT_EQ(GERROR_NONE, copy(request));

    EXPECT_NE(std::string::npos, stream->output.find(expected));
}

TEST_F(TestAed1024FramebufferCopy, rejectsAnOverlappingCopy)
{
    const Gpixelcopy request{{10, 20}, {11, 20}, {4, 5}};

    const Gint status = copy(request);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestAed1024FramebufferCopy, rejectsAnAreaLargerThanTheNativeLimit)
{
    const Gpixelcopy request{{0, 300}, {300, 300}, {257, 100}};

    const Gint status = copy(request);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_TRUE(stream->output.empty());
}

class TestAed1024PaletteBlink : public TestAed1024Gks
{
protected:
    Gint blink(const Gaedblink &request)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_AED_SET_PALETTE_BLINK, &input, 0, nullptr, nullptr);
    }
};

TEST_F(TestAed1024PaletteBlink, sendsTheBaseAndAlternateFieldDurations)
{
    const Gaedblink request{3, {1, 0.5f, 0}, 9, 90};

    ASSERT_EQ(GERROR_NONE, blink(request));

    EXPECT_EQ(std::string("4\x03\xff\x80\x00\x09\x5a", 7), stream->output);
}

TEST_F(TestAed1024PaletteBlink, preservesTheBasePaletteDuringColorInquiry)
{
    Gcobundl base{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &base));
    ASSERT_EQ(GERROR_NONE, blink({3, {1, 0, 0}, 1, 6}));
    Gcobundl actual{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 3, GREALIZED, &actual));

    EXPECT_FLOAT_EQ(0, actual.red);
    EXPECT_FLOAT_EQ(0, actual.green);
    EXPECT_FLOAT_EQ(1, actual.blue);
}

TEST_F(TestAed1024PaletteBlink, restoresSteadyPresentationUsingTheBaseMix)
{
    Gcobundl base{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &base));
    ASSERT_EQ(GERROR_NONE, blink({3, {1, 0, 0}, 1, 6}));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, blink({3, {}, 0, 0}));

    EXPECT_EQ(std::string("4\x03\0\0\xff\x01\x01", 7), stream->output);
}

class TestAed1024Grid : public TestAed1024Gks
{
protected:
    Gint setGrid(Gint visible, Gint snapStep)
    {
        const Gaedgrid request{visible, snapStep};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_AED_SET_GRID, &input, 0, nullptr, nullptr);
    }
};

TEST_F(TestAed1024Grid, enablesTheNativeGrid)
{
    const std::string expected("\x83\x01", 2);

    ASSERT_EQ(GERROR_NONE, setGrid(1, 1));

    EXPECT_EQ(expected, stream->output);
}

TEST_F(TestAed1024Grid, setsTheCursorConstraintWithoutEnablingTheGrid)
{
    const std::string expected("]X\x07\xff", 4);

    ASSERT_EQ(GERROR_NONE, setGrid(0, 8));

    EXPECT_EQ(expected, stream->output);
}

class TestAed1024Planes : public TestAed1024Gks
{
protected:
    Gint setPlanes(Gint writable, Gint visible)
    {
        const Gaedplanes request{writable, visible};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_AED_SET_PLANES, &input, 0, nullptr, nullptr);
    }
};

TEST_F(TestAed1024Planes, appliesIndependentWriteAndDisplayMasks)
{
    const std::string expected("L\x80M\x7f\x7f\x7f\x7f", 7);

    ASSERT_EQ(GERROR_NONE, setPlanes(128, 127));

    EXPECT_EQ(expected, stream->output);
}

TEST_F(TestAed1024Planes, restoresAllPlanes)
{
    ASSERT_EQ(GERROR_NONE, setPlanes(128, 127));
    stream->output.clear();
    const std::string expected("L\xffM\xff\xff\xff\xff", 7);

    ASSERT_EQ(GERROR_NONE, setPlanes(255, 255));

    EXPECT_EQ(expected, stream->output);
}

TEST_F(TestAed1024Gks, presentsAsapPaletteChangesWithoutRedrawing)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint line[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    stream->output.clear();
    Gcobundl color{1, 0.5f, 0};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 255, &color));

    EXPECT_EQ(std::string("K\xff\x01\xff\x80\0", 6), stream->output);
}

TEST_F(TestAed1024Gks, readsFragmentedRealizedRgbAtTheHighIndex)
{
    stream->replies = {std::string("\xff", 1), std::string("\x80\0K", 3)};
    Gcobundl actual{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 255, GREALIZED, &actual));

    EXPECT_FLOAT_EQ(128.0f / 255, actual.green);
    EXPECT_EQ(std::string("\x81\xff\x01", 3), stream->output);
    ASSERT_FALSE(stream->replies.empty());
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed1024Gks, realizesTheTrackedColorOnAWriteOnlyConnection)
{
    stream->duplex = false;
    Gcobundl color{0.5f, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 255, &color));
    stream->output.clear();
    Gcobundl actual{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 255, GREALIZED, &actual));

    EXPECT_FLOAT_EQ(128.0f / 255, actual.red);
    EXPECT_TRUE(stream->output.empty());
}

class TestAed1024Polygon : public TestAed1024
{
protected:
    std::unique_ptr<gks::Workstation> open(std::unique_ptr<gks::TerminalByteSink> sink) override
    {
        return gks::openAed1024WithSink(std::move(sink), gks::aed1024StandardRaster.y, true);
    }

    gks::FillArea polygon{{{900, 600}, {920, 600}, {910, 610}, {920, 620}, {900, 620}},
        std::nullopt, GSOLID, 1, 4, {}, {}, {}, {}};
};

TEST_F(TestAed1024Polygon, selectsAKnownSafeScratchColorForNativeConcaveFills)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->drawMarker({905, 605}, pixels, nullptr, GMK_DOT, 1, 255, 0));
    stream->output.clear();

    workstation->fillArea(polygon, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("DFP254.5.900.600.920.600."));
}

TEST_F(TestAed1024Polygon, usesScanlinesWithUnknownScratchCoverage)
{
    stream->output.clear();

    workstation->fillArea(polygon, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("DFP"));
    EXPECT_NE(std::string::npos, stream->output.find('A'));
}

TEST_F(TestAed1024Polygon, usesScanlinesForAClippedPolygon)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    polygon.clip = Glimit{905, 920, 600, 620};
    stream->output.clear();

    workstation->fillArea(polygon, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("DFP"));
    EXPECT_NE(std::string::npos, stream->output.find('A'));
}

TEST_F(TestAed1024, fillsRectanglesNativelyAtTheRightEdge)
{
    const gks::FillArea area{{{1000, 740}, {1023, 740}, {1023, 766}, {1000, 766}},
        std::nullopt, GSOLID, 1, 6, {}, {}, {}, {}};
    stream->output.clear();

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x06Q\x32\xe8\xe4o\x32\xff\xfe", 10), stream->output);
}

class TestAed1024Stipple : public TestAed1024
{
protected:
    std::shared_ptr<gks::IndexedPattern> tile = std::make_shared<gks::IndexedPattern>(
        gks::IndexedPattern{{8, 1}, {4, 0, 0, 0, 0, 0, 0, 0}});
    gks::FillArea area{{{766, 600}, {779, 600}, {779, 611}, {766, 611}}, std::nullopt,
        GPATTERN, 1, 4, {8, 0}, {0, 8}, {3, 0}, tile};
};

TEST_F(TestAed1024Stipple, realizesAUniformZeroTileWithOneRectangle)
{
    std::fill(tile->colors.begin(), tile->colors.end(), 0);
    stream->output.clear();

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\0Q\x22\xfe\x58o\x32\x0b\x62", 10), stream->output);
}

TEST_F(TestAed1024Stipple, appliesTheRequestedPhaseAcrossTheQuadrant)
{
    stream->duplex = false;
    Gint indices[2]{};

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());
    ASSERT_TRUE(workstation->readPixels({771, 605}, {2, 1}, indices, 2));

    EXPECT_EQ(4, indices[0]);
    EXPECT_EQ(0, indices[1]);
}

TEST_F(TestAed1024Stipple, reusesThePatternDefinitionAndRestoresSolid)
{
    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find('\x7f'));
    ASSERT_GE(stream->output.size(), 2u);
    EXPECT_EQ(std::string("\"\0", 2), stream->output.substr(stream->output.size() - 2));
}

TEST_F(TestAed1024, batchesIdenticalMulticolorRowsIntoOneAreaTransfer)
{
    const Gtran full{{0, 1024, 0, 767}, {0, 1024, 0, 767}};
    const gks::CellArray cells{{{0, 700}, {1024, 698}}, {2, 1}, 2, {7, 9}, {}};
    stream->output.clear();

    workstation->cellArray(cells, full);
    ASSERT_TRUE(workstation->update());

    const std::string header("Q\x02\0\xbc" "r\x32\xff\xbb\\", 9);
    EXPECT_EQ(header, stream->output.substr(0, header.size()));
    EXPECT_EQ(34u, stream->output.size());
}

TEST_F(TestAed1024, positionsNormalBitmapTextWithAnExplicitLeftMargin)
{
    const Gtran transform{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::Text label{{10, 20}, {12, 0}, {0, 12}, "AB", {},
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("MAR10.1023.SEN1888N"));
    EXPECT_NE(std::string::npos, stream->output.find(std::string("^17\x08\x0dL", 6)));
}

TEST_F(TestAed1024, emitsARawCountedRowOf1024Pixels)
{
    const Gtran full{{0, 1024, 0, 767}, {0, 1024, 0, 767}};
    gks::CellArray cells{{{0, 700}, {1024, 699}}, {1024, 1}, 1024,
        std::vector<Gint>(1024), {}};
    for (std::size_t index = 1; index < cells.colors.size(); index += 2)
    {
        cells.colors[index] = 255;
    }
    stream->output.clear();

    workstation->cellArray(cells, full);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\x02\0\xbcu\x04\0", 7), stream->output.substr(0, 7));
    EXPECT_EQ(1031u, stream->output.size());
    EXPECT_EQ('\xff', stream->output.back());
}

TEST_F(TestAed1024, readsKnownVariedRegionsAsRawScans)
{
    const gks::CellArray cells{{{1000, 760}, {1010, 759}}, {10, 1}, 10,
        {0, 255, 0, 255, 0, 255, 0, 255, 0, 255}, {}};
    workstation->cellArray(cells, pixels);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();
    stream->replies = {std::string("\0\xff\0\xff", 4), std::string("\0\xff\0\xff\0\xffK", 7)};
    std::array<Gint, 10> indices{};

    ASSERT_TRUE(workstation->readPixels({1000, 760}, {10, 1}, indices.data(), indices.size()));

    EXPECT_EQ((std::array<Gint, 10>{0, 255, 0, 255, 0, 255, 0, 255, 0, 255}), indices);
    EXPECT_EQ(std::string("Q\x32\xe8\xf8r\x32\xf1\xf8t", 9), stream->output);
    ASSERT_FALSE(stream->replies.empty());
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed1024, readsTheRightEdgeOfTheAlternateWindow)
{
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    Hp2393aStream *alternate = sink.get();
    alternate->duplex = true;
    const std::unique_ptr<gks::Workstation> ws = gks::openAed1024WithSink(std::move(sink), 768);
    ASSERT_TRUE(ws);
    alternate->output.clear();
    alternate->replies = {std::string(1, '\xff')};
    Gint color = -1;

    ASSERT_TRUE(ws->readPixels({1023, 767}, {1, 1}, &color, 1));

    EXPECT_EQ(255, color);
    EXPECT_EQ(std::string("Q\x32\xff\xffY", 5), alternate->output);
}

TEST_F(TestAed1024, rejectsRowsOutsideTheVisibleWindow)
{
    Gint color = -1;
    stream->output.clear();

    EXPECT_FALSE(workstation->readPixels({1023, 767}, {1, 1}, &color, 1));

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestAed1024, queriesNativeKeyboardCapWithoutDisplayingACursor)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->replies = {"a", std::string("\x32", 1), std::string("\xb6\x99", 2)};
    stream->output.clear();
    ASSERT_TRUE(input->begin({GNOECHO, {}, {}, GFN_REQUEST_LOCATOR,
        false, GREQUEST, Gpoint{900, 600}}));

    const gks::InputEvent position = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(950, position.position.x);
    EXPECT_FLOAT_EQ(665, position.position.y);
    EXPECT_EQ(std::string("Q\x32\x84\x58j", 5), stream->output);

    input->end();
}

TEST_F(TestAed1024, cancelsAndRemovesTheEchoedKeyboardCursor)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->replies = {"\x03"};
    stream->output.clear();
    ASSERT_TRUE(input->begin({GECHO, {}, {}, GFN_REQUEST_LOCATOR,
        false, GREQUEST, Gpoint{950, 665}}));

    const gks::InputEvent event = input->read();
    input->end();

    EXPECT_EQ(gks::InputEventKind::Break, event.kind);
    EXPECT_EQ(std::string("p\x32\xb6\x99Ud5", 7), stream->output);
}

class TestAed1024Bitpad : public TestAed1024
{
protected:
    std::unique_ptr<gks::Workstation> open(std::unique_ptr<gks::TerminalByteSink> sink) override
    {
        return gks::openAed1024WithSink(std::move(sink), gks::aed1024StandardRaster.y, false,
            gks::aed::TabletMapping{100, 200, 7, 8}, gks::aed::TabletMode{true});
    }
};

TEST_F(TestAed1024Bitpad, configuresBitpadHitPolicyAndMappingBeforeEnablingReports)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->output.clear();

    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    EXPECT_EQ(std::string("\x86\x01" "2\0\x64\0\xc8\x07\x08" "3\x1d", 11), stream->output);

    input->end();
}

TEST_F(TestAed1024Bitpad, mapsAFragmentedHighCoordinateReportAfterRejectingOutOfAreaInput)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->replies = {std::string("\x1d\x11\0\x15\0\x10", 6),
        std::string("\x1d\x01\x03", 3), std::string("\xb6\x02\x99", 3)};
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    const gks::InputEvent position = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(950, position.position.x);
    EXPECT_FLOAT_EQ(665, position.position.y);

    input->end();
}

TEST_F(TestAed1024Bitpad, selectsPolledReportingForSamples)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->output.clear();
    stream->replies = {std::string("\x1d\0\x03\xb6\x02\x99", 6)};
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);

    const gks::InputEvent position = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_NE(std::string::npos, stream->output.find(std::string("\x85\x1d|", 3)));

    input->stopContinuousInput();
}

class TestAed1024Mouse : public TestAed1024
{
protected:
    std::unique_ptr<gks::Workstation> open(std::unique_ptr<gks::TerminalByteSink> sink) override
    {
        return gks::openAed1024WithSink(std::move(sink), gks::aed1024StandardRaster.y, false,
            gks::aed::TabletMapping{100, 200, 7, 8},
            gks::aed::TabletMode{true, gks::aed::TabletSource::Mouse});
    }
};

TEST_F(TestAed1024Mouse, selectsMouseAndMultipleHitsUsingSeparateBits)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->output.clear();

    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    EXPECT_EQ(std::string("\x86\x03", 2), stream->output.substr(0, 2));

    input->end();
}

TEST_F(TestAed1024Mouse, reportsThePositionBeforeTheButtonTrigger)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->replies = {std::string("\x1d\x01\x03", 3), std::string("\xb6\x02\x99", 3)};
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    const gks::InputEvent position = input->read();
    const gks::InputEvent trigger = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(950, position.position.x);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);

    input->end();
}

TEST_F(TestAed1024Mouse, completesAStrokeOnTheButtonRelease)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->replies = {std::string("\x1d\x01\x03\xb6\x02\x99", 6),
        std::string("\x1d\0\x03\xb7\x02\x9a", 6)};
    ASSERT_TRUE(input->begin({GNOECHO, {}, {}, GFN_REQUEST_STROKE}));

    const gks::InputEvent first = input->read();
    const gks::InputEvent last = input->read();
    const gks::InputEvent trigger = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, first.kind);
    EXPECT_EQ(gks::InputEventKind::Position, last.kind);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);

    input->end();
}

TEST_F(TestAed1024, preservesCapAcrossAKeyboardOnlyInputRequest)
{
    ASSERT_TRUE(workstation->drawMarker({900, 600}, pixels, nullptr, GMK_DOT, 1, 7, 0));
    ASSERT_TRUE(workstation->update());
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->replies = {"\r"};
    ASSERT_TRUE(input->begin({GNOECHO, {}, {}, GFN_REQUEST_STRING}));
    ASSERT_EQ(gks::InputEventKind::Trigger, input->read().kind);
    input->end();
    stream->output.clear();

    workstation->polyline({{900, 600}, {905, 605}}, pixels, GLN_SOLID, 7, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x07" "A\x32\x89\x5d", 6), stream->output);
}

TEST_F(TestAed1024Gks, editsKeyboardTextAcrossFragmentedReads)
{
    stream->replies = {"ab", std::string("\x7f", 1), "c\r"};
    Gchar value[8]{};
    Gistat status{};

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, value, sizeof(value), &status));

    EXPECT_EQ(GOK, status);
    EXPECT_STREQ("ac", value);
}

TEST_F(TestAed1024Gks, deliversTwoKeyboardTriggersFromOneReadInOrder)
{
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GNOECHO));
    stream->replies = {"3\r4\r"};
    Gevent event{};
    Gchoice first{};
    Gchoice second{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    ASSERT_EQ(GERROR_NONE, ggetchoice(&first));
    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    ASSERT_EQ(GERROR_NONE, ggetchoice(&second));

    EXPECT_EQ(3, first.choice);
    EXPECT_EQ(4, second.choice);
}

struct AedInputCase
{
    Giclass type;
    const char *name;
    Gint (*setMode)(Gint wsId, Gint device, Gimode mode, Gesw echo);
    const char *keys;
};

void PrintTo(const AedInputCase &input, std::ostream *output)
{
    *output << input.name;
}

class TestAed1024Input : public TestAed1024Gks, public testing::WithParamInterface<AedInputCase>
{
protected:
    void enqueue(Gimode mode)
    {
        const AedInputCase &input = GetParam();
        if (input.type == GPICK)
        {
            ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
            ASSERT_EQ(GERROR_NONE, gcreateseg(1));
            Gpoint path[]{{0, 0}, {1, 1}};
            ASSERT_EQ(GERROR_NONE, gpolyline(2, path));
            ASSERT_EQ(GERROR_NONE, gcloseseg());
            ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
        }
        ASSERT_EQ(GERROR_NONE, input.setMode(wsId, 1, mode, GECHO));
        if (input.keys)
        {
            const std::string keys(input.keys);
            stream->replies = {mode == GSAMPLE ? keys : keys + '\r'};
            return;
        }
        if (mode != GSAMPLE)
        {
            stream->replies.push_back(".");
        }
        std::string reply;
        gks::aed::appendPoint(reply, {700, 700});
        stream->replies.push_back(reply.substr(0, 1));
        stream->replies.push_back(reply.substr(1));
    }

    bool requestedMeasure(Giclass type)
    {
        switch (type)
        {
        case GLOCATOR:
        {
            Gqloc value{};
            return greqloc(wsId, 1, &value) == GERROR_NONE && value.status == GOK
                && value.loc.position.x > 0.9f;
        }
        case GISTROKE:
        {
            Gpoint point[2]{};
            Gqstroke value{};
            return greqstroke(wsId, 1, point, 2, &value) == GERROR_NONE
                && value.status == GOK && value.count == 1;
        }
        case GVALUATOR:
        {
            Gqval value{};
            return greqval(wsId, 1, &value) == GERROR_NONE
                && value.status == GOK && value.value == 0.25f;
        }
        case GCHOICE:
        {
            Gchoice value{};
            return greqchoice(wsId, 1, &value) == GERROR_NONE && value.choice == 3;
        }
        case GPICK:
        {
            Gqpick value{};
            return greqpick(wsId, 1, &value) == GERROR_NONE
                && value.status == GP_OK && value.pick.segment == 1;
        }
        case GISTRING:
        {
            char value[3]{};
            Gistat status{};
            return greqstring(wsId, 1, value, sizeof(value), &status) == GERROR_NONE
                && status == GOK && std::string_view(value) == "ab";
        }
        default:
            return false;
        }
    }

    bool sampledMeasure(Giclass type)
    {
        switch (type)
        {
        case GLOCATOR:
        {
            Gloc value{};
            return gsampleloc(wsId, 1, &value) == GERROR_NONE && value.position.x > 0.9f;
        }
        case GISTROKE:
        {
            Gpoint point[2]{};
            Gqstroke value{};
            return gsamplestroke(wsId, 1, point, 2, &value) == GERROR_NONE && value.count == 1;
        }
        case GVALUATOR:
        {
            Gfloat value{};
            return gsampleval(wsId, 1, &value) == GERROR_NONE && value == 0.25f;
        }
        case GCHOICE:
        {
            Gchoice value{};
            return gsamplechoice(wsId, 1, &value) == GERROR_NONE && value.choice == 3;
        }
        case GPICK:
        {
            Gqpick value{};
            return gsamplepick(wsId, 1, &value) == GERROR_NONE
                && value.status == GP_OK && value.pick.segment == 1;
        }
        case GISTRING:
        {
            char value[3]{};
            return gsamplestring(wsId, 1, value, sizeof(value)) == GERROR_NONE
                && std::string_view(value) == "ab";
        }
        default:
            return false;
        }
    }
};

TEST_P(TestAed1024Input, requestsTheLogicalMeasure)
{
    enqueue(GREQUEST);

    EXPECT_TRUE(requestedMeasure(GetParam().type));
}

TEST_P(TestAed1024Input, samplesTheLogicalMeasure)
{
    enqueue(GSAMPLE);

    EXPECT_TRUE(sampledMeasure(GetParam().type));
}

TEST_P(TestAed1024Input, queuesTheSubscribedClass)
{
    enqueue(GEVENT);
    Gevent event{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));

    EXPECT_EQ(GetParam().type, event.inputClass);
}

INSTANTIATE_TEST_SUITE_P(Classes, TestAed1024Input, testing::Values(
    AedInputCase{GLOCATOR, "Locator", gsetlocmode, nullptr},
    AedInputCase{GISTROKE, "Stroke", gsetstrokemode, nullptr},
    AedInputCase{GVALUATOR, "Valuator", gsetvalmode, "0.25"},
    AedInputCase{GCHOICE, "Choice", gsetchoicemode, "3"},
    AedInputCase{GPICK, "Pick", gsetpickmode, nullptr},
    AedInputCase{GISTRING, "String", gsetstringmode, "ab"}),
    [](const testing::TestParamInfo<AedInputCase> &info) { return info.param.name; });

TEST_F(TestAed1024Mouse, rearmsTheNextPressAfterAnOutOfAreaRelease)
{
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    stream->replies = {std::string("\x1d\x01\x03\xb6\x02\x99", 6),
        std::string("\x1d\x10\0\0\0\0", 6), std::string("\x1d\x01\x03\xb7\x02\x99", 6)};
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);
    ASSERT_EQ(gks::InputEventKind::Trigger, input->read().kind);
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);

    const gks::InputEvent trigger = input->read();

    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);

    input->end();
}

TEST_F(TestAed1024Gks, replaysRetainedDotBatchesThroughTheWorkstation)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{760, 1023, 0, 263};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint dots[]{{0.02f, 0.5f}, {0.04f, 0.5f}, {0.06f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolymarker(3, dots));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    ASSERT_FALSE(stream->output.empty());
    EXPECT_EQ('~', stream->output.front());
    EXPECT_NE(std::string::npos, stream->output.find(std::string("k\x06\0\x05\0\0\0", 7)));
}

TEST_F(TestAed1024Type, exposesAllEightPlaneColorIndices)
{
    Gcofac colors{};
    Gint indices = 0;

    ASSERT_EQ(GERROR_NONE, ginqcolorfacil(GWSTYPE_AED1024, 0, &indices, &colors));

    EXPECT_EQ(256, indices);
    EXPECT_EQ(GCOLOR, colors.coavail);
}

TEST_F(TestAed1024, returnsTheVisibleRasterForADuplexConnection)
{
    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(1024, size->x);
    EXPECT_EQ(767, size->y);
}
}

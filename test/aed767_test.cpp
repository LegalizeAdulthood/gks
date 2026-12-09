#include <gks/aed767.h>
#include <gks/aed_profile.h>
#include <gks/aed_color.h>
#include <gks/aed_wire.h>
#include <gks/display_escapes.h>
#include <gks/terminal_escapes.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>

namespace
{
TEST(TestAed767Profile, providesTheSharedIndexedGraphicsCapabilities)
{
    const gks::aed::Profile profile = gks::aed::profile767(gks::aed767StandardRaster, false);

    EXPECT_TRUE(profile.indexedExtensions);
}

class TestAed767Type : public TestGKSOpen {};

TEST_F(TestAed767Type, advertisesTheStandardVisibleRaster)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_AED767, &size));

    EXPECT_EQ(768, size.raster.x);
    EXPECT_EQ(575, size.raster.y);
}

TEST_F(TestAed767Type, advertisesOutputAndInput)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_AED767, &category));

    EXPECT_EQ(GOUTIN, category);
}

TEST(TestAed767Connection, selectsADocumentedAlternateRaster)
{
    const char *path = "terminal-capture-aed767-alternate.bin";

    std::unique_ptr<gks::Workstation> ws =
        gks::openAed767("raster=640x483:terminal-capture-aed767-alternate.bin");

    ASSERT_TRUE(ws);
    ASSERT_TRUE(ws->rasterSize());
    EXPECT_EQ(640, ws->rasterSize()->x);
    EXPECT_EQ(483, ws->rasterSize()->y);

    EXPECT_TRUE(ws->close());
    ws.reset();
    std::filesystem::remove(path);
}

TEST(TestAed767Connection, rejectsUndocumentedWindowDimensions)
{
    EXPECT_FALSE(gks::openAed767("raster=1024x1024:terminal-capture-aed767-invalid.bin"));
}

class TestAed767 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran pixels{{0, 767, 0, 574}, {0, 767, 0, 574}};

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = true;
        stream = sink.get();
        workstation = gks::openAed767WithSink(std::move(sink), gks::aed767StandardRaster,
            usesLegacyDfp());
        ASSERT_TRUE(workstation);
    }

    virtual bool usesLegacyDfp() const { return false; }
};

TEST_F(TestAed767, establishesItsOwnDisplayAndGraphicsState)
{
    const std::string expected("\x1bG1888NHS&E\x01\x01g\x02\0\x3e"
        "[\0L\xffM\xff\xff\xff\xff\x82\0\"\0" "1\xff\xff", 33);

    EXPECT_EQ(expected, stream->output.substr(0, expected.size()));
}

TEST_F(TestAed767, closesWithoutAnErase)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\r", stream->output);
}

TEST_F(TestAed767, restoresSolidGraphicsAfterAnInterruptedWrite)
{
    stream->output.clear();
    stream->failNextWrite = true;
    workstation->setColor(255, {1, 1, 1});
    ASSERT_FALSE(workstation->update());

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_NE(std::string::npos, stream->output.find(std::string("\x82\0\"\0" "1\xff\xff~", 8)));
}

TEST_F(TestAed767, clipsAThinVectorAcrossTheQuadrantBoundary)
{
    const Glimit clip{510, 514, 0, 574};
    stream->output.clear();

    workstation->polyline({{508, 520}, {516, 520}}, pixels, GLN_SOLID, 4, 1, &clip);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x04Q\x12\xfe\x08" "A\x22\x02\x08", 10), stream->output);
}

TEST_F(TestAed767, reusesThePositionForHighCoordinateDots)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({767, 574}, pixels, nullptr, GMK_DOT, 1, 255, 0));
    ASSERT_TRUE(workstation->drawMarker({767, 574}, pixels, nullptr, GMK_DOT, 1, 7, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\x22\xff\x3eT\xffT\x07", 8), stream->output);
}

TEST_F(TestAed767, usesTheNativeTextAdvanceAcrossQuadrants)
{
    const gks::Text label{{510, 520}, {8, 0}, {0, 8}, "AB", std::nullopt,
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 2, 1, 0};
    stream->output.clear();
    Gextent extent{};

    workstation->drawText(label, pixels);
    ASSERT_TRUE(workstation->update());
    ASSERT_TRUE(workstation->textExtent(label, pixels, extent));

    EXPECT_FLOAT_EQ(522, extent.concat.x);
    EXPECT_NE(std::string::npos, stream->output.find("\rAB\x1b"));
}

TEST_F(TestAed767, quantizesColorsToTheSharedPalettePrecision)
{
    const Gcobundl color{1, 0.5f, 0};

    const Gcobundl realized = gks::realizeAedColor(color);

    EXPECT_FLOAT_EQ(128.0f / 255, realized.green);
}

TEST_F(TestAed767, recolorsExistingPixelsWithoutReplaying)
{
    ASSERT_TRUE(workstation->drawMarker({512, 512}, pixels, nullptr, GMK_DOT, 1, 255, 0));
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->setColor(255, {1, 0.5f, 0});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("K\xff\x01\xff\x80\0", 6), stream->output);
}

TEST_F(TestAed767, suppressesAnEquivalentRealizedPaletteUpdate)
{
    workstation->setColor(0, {0.5f, 0, 0});
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->setColor(0, {0.501f, 0, 0});
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestAed767, keepsPalettesIndependentBetweenConnections)
{
    workstation->setColor(0, {1, 0, 0});
    ASSERT_TRUE(workstation->update());
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    Hp2393aStream *otherStream = sink.get();

    const std::unique_ptr<gks::Workstation> other = gks::openAed767WithSink(std::move(sink));

    ASSERT_TRUE(other);
    EXPECT_EQ(std::string("K\0\xff\0\0\0", 6), otherStream->output.substr(33, 6));
}

class TestAed767Gks : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 22;
    Hp2393aStream *stream = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            stream->duplex = true;
            return gks::openAed767WithSink(std::move(sink));
        });
        const Gint opened = gopenws(wsId, nullptr, GWSTYPE_AED767);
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

TEST_F(TestAed767Gks, acceptsAntialiasingWithAReservedRamp)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    const Gaedantialias options{7, 0, 128};
    Gescin input{};
    input.workstation = {wsId, &options, sizeof(options)};

    const Gint status = gescape(GESC_AED_SET_ANTIALIASING, &input, 0, nullptr, nullptr);

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_F(TestAed767Gks, antialiasesASolidPolylineOverTheReservedBackground)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    const Gaedantialias options{7, 0, 128};
    Gescin input{};
    input.workstation = {wsId, &options, sizeof(options)};
    ASSERT_EQ(GERROR_NONE, gescape(GESC_AED_SET_ANTIALIASING, &input, 0, nullptr, nullptr));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(7));
    Gpoint points[]{{0.1f, 0.1f}, {0.2f, 0.15f}};
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));

    EXPECT_NE(std::string::npos, stream->output.find(std::string("\x82\x01", 2)));
}

TEST_F(TestAed767Gks, releasesAUsedAntialiasRampWhenClearingThePicture)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    const Gaedantialias options{7, 0, 128};
    Gescin input{};
    input.workstation = {wsId, &options, sizeof(options)};
    ASSERT_EQ(GERROR_NONE, gescape(GESC_AED_SET_ANTIALIASING, &input, 0, nullptr, nullptr));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(7));
    Gpoint points[]{{0.1f, 0.1f}, {0.2f, 0.15f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    const Gaedantialias disabled{};
    input.workstation.data = &disabled;
    ASSERT_EQ(GERROR_NONE, gescape(GESC_AED_SET_ANTIALIASING, &input, 0, nullptr, nullptr));
    Gcobundl red{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 128, &red));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    EXPECT_NE(std::string::npos, stream->output.find(std::string("K\x80\x10\xff\0\0", 6)));
}

TEST_F(TestAed767Gks, pansTheFramebufferWithoutDrawing)
{
    const Gdisplayview view{{10, 580}, {1, 1}};
    Gescin input{};
    input.workstation = {wsId, &view, sizeof(view)};

    ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_SET_VIEW, &input, 0, nullptr, nullptr));

    std::string expected{"&g"};
    gks::aed::appendPoint(expected, view.upperLeft);
    EXPECT_EQ(expected, stream->output);
}

TEST_F(TestAed767Gks, setsIndependentIntegerZoom)
{
    const Gdisplayview view{{10, 580}, {3, 2}};
    Gescin input{};
    input.workstation = {wsId, &view, sizeof(view)};

    ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_SET_VIEW, &input, 0, nullptr, nullptr));

    std::string expected{"&E\x03\x02g"};
    gks::aed::appendPoint(expected, view.upperLeft);
    EXPECT_EQ(expected, stream->output);
}

TEST_F(TestAed767Gks, mapsUnechoedJoystickAxesThroughTheZoomedView)
{
    const Gdisplayview view{{10, 580}, {2, 2}};
    Gescin input{};
    input.workstation = {wsId, &view, sizeof(view)};
    ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_SET_VIEW, &input, 0, nullptr, nullptr));
    Glimit viewport{0, 400, 0, 400};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));
    std::string axes;
    gks::aed::appendPoint(axes, {511, 0});
    stream->replies = {"a", axes};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.9825f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.7325f, result.loc.position.y);
}

TEST_F(TestAed767Gks, inquiresRealizedRgbFromTheTerminal)
{
    stream->replies = {std::string("\xff", 1), std::string("\x80\0K", 3)};
    Gcobundl value{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 255, GREALIZED, &value));

    EXPECT_FLOAT_EQ(1, value.red);
    EXPECT_FLOAT_EQ(128.0f / 255, value.green);
    EXPECT_FLOAT_EQ(0, value.blue);
    EXPECT_EQ(std::string("\x81\xff\x01", 3), stream->output);
    ASSERT_FALSE(stream->replies.empty());
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed767Gks, preservesTheSetColorWhenRealizedRgbDiffers)
{
    stream->replies = {std::string("\xff\x80\x40", 3)};
    Gcobundl value{};
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 255, GREALIZED, &value));

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 255, GSET, &value));

    EXPECT_FLOAT_EQ(0, value.red);
}

TEST_F(TestAed767Gks, preservesTheInquiryOutputForATruncatedRgbReply)
{
    stream->replies = {std::string("\xff", 1)};
    Gcobundl value{0, 1, 0};

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, ginqcolorrepvalue(wsId, 1, GREALIZED, &value));

    EXPECT_FLOAT_EQ(1, value.green);
}

TEST_F(TestAed767, splitsNativePaletteReadsAtOneByteCounts)
{
    std::array<Gcobundl, 256> values{};
    stream->replies = {std::string(765, '\0'), std::string("\xff\x80\x40", 3)};
    stream->output.clear();

    EXPECT_EQ(gks::ColorRead::Complete, workstation->readColors(0, values.size(), values.data()));

    EXPECT_EQ(std::string("\x81\0\xff\x81\xff\x01", 6), stream->output);
    EXPECT_FLOAT_EQ(64.0f / 255, values.back().blue);
}

class TestAed767LegacyDfp : public TestAed767
{
protected:
    bool usesLegacyDfp() const override { return true; }

    gks::FillArea polygon{{{510, 510}, {520, 510}, {515, 515}, {520, 520}, {510, 520}},
        std::nullopt, GSOLID, 1, 7, {}, {}, {}, {}};
};

TEST_F(TestAed767LegacyDfp, closesAConcavePolygonInTheTerminal)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    stream->output.clear();

    workstation->fillArea(polygon, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("C\x07G3DDDNDFP255.5.510.510.520.510.515.515."
        "520.520.510.520.SEN1888N"), stream->output);
}

TEST_F(TestAed767LegacyDfp, choosesAnUnusedScratchIndex)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->drawMarker({511, 511}, pixels, nullptr, GMK_DOT, 1, 255, 0));
    stream->output.clear();

    workstation->fillArea(polygon, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("DFP254."));
}

TEST_F(TestAed767LegacyDfp, usesScanlinesWhenThePixelCoverageIsUnknown)
{
    stream->output.clear();

    workstation->fillArea(polygon, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("DFP"));
    EXPECT_NE(std::string::npos, stream->output.find('A'));
}

TEST_F(TestAed767LegacyDfp, usesScanlinesWhenThePolygonIsClipped)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    polygon.clip = Glimit{512, 520, 510, 520};
    stream->output.clear();

    workstation->fillArea(polygon, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("DFP"));
    EXPECT_NE(std::string::npos, stream->output.find('A'));
}

class TestAed767Stipple : public TestAed767
{
protected:
    gks::FillArea area{{{510, 510}, {519, 510}, {519, 518}, {510, 518}}, std::nullopt,
        GPATTERN, 1, 4, {8, 0}, {0, 8}, {0, 0},
        std::make_shared<gks::IndexedPattern>(gks::IndexedPattern{{8, 1},
            {4, 0, 0, 0, 0, 0, 0, 0}})};
};

TEST(TestAed767Connection, encodesAnAsymmetricStippleOnAQualifiedConnection)
{
    const std::filesystem::path path{"aed767-asymmetric-stipple.bin"};
    const std::string connection = "stipple=bottom-up:" + std::filesystem::absolute(path).string();
    std::unique_ptr<gks::Workstation> workstation = gks::openAed767(connection.c_str());
    ASSERT_TRUE(workstation);
    std::shared_ptr<gks::IndexedPattern> tile = std::make_shared<gks::IndexedPattern>(
        gks::IndexedPattern{{8, 8}, std::vector<Gint>(64)});
    tile->colors[0] = 4;
    tile->colors[9] = 4;
    const gks::FillArea area{{{510, 510}, {520, 510}, {520, 519}, {510, 519}},
        Glimit{512, 520, 512, 519}, GPATTERN, 1, 4, {8, 0}, {0, 8}, {0, 0}, tile};
    const Gtran pixels{{0, 767, 0, 574}, {0, 767, 0, 574}};

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());
    workstation.reset();

    {
        std::ifstream input(path, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        const std::string definition{"\x7f\x01\x80\0\0\0\0\0\0\x40", 10};
        EXPECT_NE(std::string::npos, bytes.find(definition));
    }

    std::filesystem::remove(path);
}

TEST_F(TestAed767Stipple, encodesMarksFromTheHighBitAtTheMemoryOrigin)
{
    stream->output.clear();

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    const std::string definition = std::string("\x7f\x01", 2) + std::string(8, '\x80');
    EXPECT_NE(std::string::npos, stream->output.find(definition));
}

TEST_F(TestAed767Stipple, reusesTheDefinedPatternSlot)
{
    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find('\x7f'));
}

TEST_F(TestAed767Stipple, restoresSolidFillAfterAStipple)
{
    stream->output.clear();

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    ASSERT_GE(stream->output.size(), 2u);
    EXPECT_EQ(std::string("\"\0", 2), stream->output.substr(stream->output.size() - 2));
}

TEST_F(TestAed767Stipple, recordsTheSolidBackgroundAndPatternPixels)
{
    stream->duplex = false;
    Gint indices[2]{};

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());
    ASSERT_TRUE(workstation->readPixels({512, 512}, {2, 1}, indices, 2));

    EXPECT_EQ(4, indices[0]);
    EXPECT_EQ(0, indices[1]);
}

TEST_F(TestAed767, batchesUniformRowsAcrossBothQuadrantBoundaries)
{
    const gks::CellArray cells{{{500, 512}, {540, 510}}, {1, 1}, 1, {200}, {}};
    stream->output.clear();

    workstation->cellArray(cells, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\x12\xf4\0r\x21\x1b\xff\\\x50\xc8\0", 12), stream->output);
}

TEST_F(TestAed767, writesRawIndexedBytesAcrossTheHorizontalBoundary)
{
    const gks::CellArray cells{{{510, 520}, {514, 519}}, {4, 1}, 4, {0, 255, 27, 128}, {}};
    stream->output.clear();

    workstation->cellArray(cells, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string("Q\x12\xfe\x08u\0\x04\0\xff\x1b\x80", 11), stream->output);
}

TEST_F(TestAed767, retainsExactCellCoverageOnWriteOnlyConnections)
{
    const gks::CellArray cells{{{510, 520}, {514, 519}}, {4, 1}, 4, {0, 255, 27, 128}, {}};
    stream->duplex = false;
    std::array<Gint, 4> indices{};

    workstation->cellArray(cells, pixels);
    ASSERT_TRUE(workstation->update());
    ASSERT_TRUE(workstation->readPixels({510, 520}, {4, 1}, indices.data(), indices.size()));

    EXPECT_EQ((std::array<Gint, 4>{0, 255, 27, 128}), indices);
}

TEST_F(TestAed767, discardsMalformedRunsThroughTheTerminator)
{
    std::array<Gint, 10> indices{};
    indices.fill(-1);
    stream->replies = {std::string("\x0b\xff\0K", 4)};

    EXPECT_FALSE(workstation->readPixels({510, 512}, {10, 1}, indices.data(), indices.size()));

    EXPECT_TRUE(std::all_of(indices.begin(), indices.end(), [](Gint pixel) { return pixel == -1; }));
    ASSERT_FALSE(stream->replies.empty());
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed767, restoresKnownCapAfterReadingTheOppositeRasterEdge)
{
    ASSERT_TRUE(workstation->drawMarker({0, 0}, pixels, nullptr, GMK_DOT, 1, 1, 0));
    ASSERT_TRUE(workstation->update());
    stream->output.clear();
    stream->replies = {std::string("\xffK", 2)};
    Gint index = -1;

    ASSERT_TRUE(workstation->readPixels({767, 574}, {1, 1}, &index, 1));

    EXPECT_EQ(255, index);
    EXPECT_EQ(std::string("Q\x22\xff\x3eYQ\0\0\0", 9), stream->output);
    ASSERT_FALSE(stream->replies.empty());
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed767, readsFragmentedScanRowsAcrossBothQuadrantBoundaries)
{
    std::array<Gint, 4> indices{};
    stream->replies = {std::string("\0\xff", 2), std::string("\x1b\x80K", 3)};
    stream->output.clear();

    ASSERT_TRUE(workstation->readPixels({511, 512}, {2, 2}, indices.data(), 2));

    EXPECT_EQ((std::array<Gint, 4>{0, 255, 27, 128}), indices);
    EXPECT_EQ(std::string("Q\x12\xff\0r\x21\0\xfft", 9), stream->output);
    ASSERT_FALSE(stream->replies.empty());
    EXPECT_EQ("K", stream->replies.front());
}

TEST_F(TestAed767, acceptsNativeCursorCoordinatesBeyond511)
{
    gks::RequestInput *input = workstation->requestInput();
    stream->replies = {"a", std::string("\x22", 1), std::string("\x8a\x1c", 2)};
    stream->output.clear();
    ASSERT_TRUE(input->begin({GECHO, {}, {}, GFN_REQUEST_LOCATOR, false, GREQUEST, Gpoint{600, 550}}));

    const gks::InputEvent position = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(650, position.position.x);
    EXPECT_FLOAT_EQ(540, position.position.y);

    input->end();
}

TEST_F(TestAed767, cleansUpTheNativeEchoCursor)
{
    gks::RequestInput *input = workstation->requestInput();
    stream->replies = {"\x03"};
    stream->output.clear();
    ASSERT_TRUE(input->begin({GECHO, {}, {}, GFN_REQUEST_LOCATOR, false, GREQUEST, Gpoint{600, 550}}));
    ASSERT_EQ(gks::InputEventKind::Break, input->read().kind);

    input->end();

    EXPECT_EQ(std::string("p\x22\x58\x26Ud5", 7), stream->output);
}

TEST_F(TestAed767, scalesRawJoystickAxesToTheEchoAreaWithoutEcho)
{
    gks::RequestInput *input = workstation->requestInput();
    stream->replies = {"a", std::string("\x11\xff\0", 3)};
    stream->output.clear();
    ASSERT_TRUE(input->begin({GNOECHO, {40, 650, 20, 530}}));

    const gks::InputEvent position = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_FLOAT_EQ(650, position.position.x);
    EXPECT_FLOAT_EQ(20.0f + 256.0f / 511 * 510.0f, position.position.y);
    EXPECT_EQ("q", stream->output);

    input->end();
}

TEST_F(TestAed767Gks, queuesSuccessiveSerialTriggersFromOneRead)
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

class TestAed767Input : public TestAed767Gks, public testing::WithParamInterface<AedInputCase>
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
        gks::aed::appendPoint(reply, {530, 530});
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

TEST_P(TestAed767Input, requestsTheLogicalMeasure)
{
    enqueue(GREQUEST);

    EXPECT_TRUE(requestedMeasure(GetParam().type));
}

TEST_P(TestAed767Input, samplesTheLogicalMeasure)
{
    enqueue(GSAMPLE);

    EXPECT_TRUE(sampledMeasure(GetParam().type));
}

TEST_P(TestAed767Input, queuesTheSubscribedClass)
{
    enqueue(GEVENT);
    Gevent event{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));

    EXPECT_EQ(GetParam().type, event.inputClass);
}

INSTANTIATE_TEST_SUITE_P(Classes, TestAed767Input, testing::Values(
    AedInputCase{GLOCATOR, "Locator", gsetlocmode, nullptr},
    AedInputCase{GISTROKE, "Stroke", gsetstrokemode, nullptr},
    AedInputCase{GVALUATOR, "Valuator", gsetvalmode, "0.25"},
    AedInputCase{GCHOICE, "Choice", gsetchoicemode, "3"},
    AedInputCase{GPICK, "Pick", gsetpickmode, nullptr},
    AedInputCase{GISTRING, "String", gsetstringmode, "ab"}),
    [](const testing::TestParamInfo<AedInputCase> &info) { return info.param.name; });

class TestAed767Tablet : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    gks::RequestInput *input = nullptr;

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = true;
        stream = sink.get();
        workstation = gks::openAed767WithSink(std::move(sink), gks::aed767StandardRaster,
            false, gks::aed::TabletMapping{100, 200, 7, 8});
        ASSERT_TRUE(workstation);
        input = workstation->requestInput();
        ASSERT_TRUE(input);
        stream->output.clear();
    }

    void TearDown() override
    {
        if (input)
        {
            input->end();
        }
    }
};

TEST_F(TestAed767Tablet, acceptsMappedPenHitsBeyond511)
{
    stream->replies = {std::string("\x1d\x11\0\x15\0\x10", 6),
        std::string("\x1d\x01\x02", 3), std::string("\x8a\x02\x1c", 3)};
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    const gks::InputEvent sample = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, sample.kind);
    EXPECT_FLOAT_EQ(650, sample.position.x);
    EXPECT_FLOAT_EQ(540, sample.position.y);
}

TEST_F(TestAed767Tablet, calibratesOnlyOnceAcrossSuccessfulSessions)
{
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    input->end();

    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    const std::string expected("2\0\x64\0\xc8\x07\x08" "3\x1d" "3\0" "3\x1d", 13);
    EXPECT_EQ(expected, stream->output);
}

TEST_F(TestAed767Tablet, requestsTabletReportsOnDemandInSampleMode)
{
    stream->replies = {std::string("\x1d\0\x02\x8a\x02\x1c", 6)};
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_FLOAT_EQ(650, event.position.x);
    EXPECT_NE(std::string::npos, stream->output.find('|'));
}

TEST_F(TestAed767Tablet, enablesPolledReportsForEchoOffSamples)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);

    input->poll();

    EXPECT_EQ(std::string("2\0\x64\0\xc8\x07\x08\x85\x1d|", 10), stream->output);
}

TEST_F(TestAed767, keepsUntransmittedCapOutOfNativePixelQueries)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->drawMarker({520, 520}, pixels, nullptr, GMK_DOT, 1, 255, 0));
    stream->replies = {std::string(1, '\xff')};
    stream->output.clear();
    Gint index = -1;

    ASSERT_TRUE(workstation->readPixels({520, 520}, {1, 1}, &index, 1));

    EXPECT_EQ(0, index);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestAed767Gks, updatesAnAsapPaletteWithoutReplayingRetainedGeometry)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint points[]{{0.89f, 0.89f}, {0.99f, 0.99f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    stream->output.clear();
    Gcobundl color{1, 0.5f, 0};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 255, &color));

    EXPECT_EQ(std::string("K\xff\x01\xff\x80\0", 6), stream->output);
}

TEST_F(TestAed767Gks, replaysRetainedIndexedCellArrays)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Grect rect{{510.25f / 574, 520.25f / 574}, {512.25f / 574, 519.25f / 574}};
    Gidim dimensions{2, 1};
    Gint indices[]{27, 255};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rect, &dimensions, indices));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    ASSERT_FALSE(stream->output.empty());
    EXPECT_EQ('~', stream->output.front());
    EXPECT_NE(std::string::npos, stream->output.find(std::string("\x1b\xff", 2)));
}

TEST_F(TestAed767Type, advertisesTheEightPlaneColorTable)
{
    Gcofac colors{};
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqcolorfacil(GWSTYPE_AED767, 0, &count, &colors));

    EXPECT_EQ(256, count);
    EXPECT_EQ(GCOLOR, colors.coavail);
}

TEST_F(TestAed767, returnsTheVisibleRasterForADuplexConnection)
{
    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(768, size->x);
    EXPECT_EQ(575, size->y);
}
}

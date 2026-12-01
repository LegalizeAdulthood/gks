#include <cgm/reader.h>
#include <gks/cgm_coordinates.h>
#include <gks/cgm_input.h>
#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/metafile.h>

#include <TestGKSOpen.h>

#include <cgm_input_fixture.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <sstream>

namespace
{
std::string encodingName(const testing::TestParamInfo<cgm::Encoding> &parameter)
{
    return parameter.param == cgm::Encoding::Binary ? "Binary" : "ClearText";
}

class TestCgmReader : public testing::TestWithParam<cgm::Encoding>
{
protected:
    cgm_test::Metafile file{GetParam()};
};

TEST_P(TestCgmReader, decodesSignedCoordinatesAtNondefaultPrecision)
{
    file.add(3, 1, "VDCIntegerPrec -8388607 8388607", {0, 24});
    file.add(4, 1, "Line -258,0 100,250", {255, 254, 254, 0, 0, 0, 0, 0, 100, 0, 0, 250}, 6);
    std::istringstream stream(file.complete());
    const std::unique_ptr<cgm::MetafileReader> reader = cgm::createReader(stream, GetParam());
    std::optional<cgm::Element> element;

    do
    {
        element = reader->next();
    } while (element && !std::holds_alternative<cgm::IntegerPolyline>(*element));

    ASSERT_TRUE(element.has_value());
    const cgm::IntegerPolyline &line = std::get<cgm::IntegerPolyline>(*element);
    ASSERT_EQ(2u, line.points.size());
    EXPECT_EQ(-258, line.points.front().x);
    EXPECT_EQ(250, line.points.back().y);
}

TEST_P(TestCgmReader, rejectsATruncatedMetafile)
{
    std::istringstream stream(file.inPicture());
    const std::unique_ptr<cgm::MetafileReader> reader = cgm::createReader(stream, GetParam());

    try
    {
        while (reader->next())
        {
        }
        ADD_FAILURE() << "Expected a terminal read error";
    }
    catch (const cgm::ReadError &error)
    {
        EXPECT_EQ(cgm::ReadErrorKind::Truncated, error.kind);
    }
}

INSTANTIATE_TEST_SUITE_P(Encodings, TestCgmReader,
    testing::Values(cgm::Encoding::Binary, cgm::Encoding::ClearText), encodingName);
class CgmRecording : public gks::Workstation
{
public:
    void polyline(const std::vector<Gpoint> &points, const Gtran &transform, Gint type,
        Gint index, Gfloat width, const Glimit *clip) override
    {
        lines.push_back({points, type, index, width, clip ? std::optional<Glimit>(*clip) : std::nullopt});
        transforms.push_back(transform);
    }

    bool drawMarker(const Gpoint &center, [[maybe_unused]] const Gtran &transform,
        const Glimit *clip, Gint type, Gfloat size, Gint color, Gfloat radius) override
    {
        if (!acceptMarkers)
        {
            return false;
        }
        markers.push_back({{center}, clip ? std::optional<Glimit>(*clip) : std::nullopt, type, size, color});
        markerRadius = radius;
        return true;
    }

    void drawText(const gks::Text &text, [[maybe_unused]] const Gtran &transform) override
    {
        labels.push_back(text);
    }

    void fillArea(const gks::FillArea &area, [[maybe_unused]] const Gtran &transform) override
    {
        fills.push_back(area);
    }

    void cellArray(const gks::CellArray &array, [[maybe_unused]] const Gtran &transform) override
    {
        arrays.push_back(array);
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        palette[index] = color;
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        ++clears;
        return true;
    }

    std::vector<gks::RetainedPolyline> lines;
    std::vector<gks::RetainedPolymarker> markers;
    std::vector<gks::Text> labels;
    std::vector<gks::FillArea> fills;
    std::vector<gks::CellArray> arrays;
    Gfloat markerRadius = 0;
    bool acceptMarkers = true;
    std::vector<Gtran> transforms;
    std::map<Gint, Gcobundl> palette;
    int clears = 0;
};

class TestCgmInput : public TestGKSOpen, public testing::WithParamInterface<cgm::Encoding>
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *info = testing::UnitTest::GetInstance()->current_test_info();
        path = std::string(info->name()) + (binary() ? "-binary.cgm" : "-text.cgm");
        std::replace(path.begin(), path.end(), '/', '_');
    }

    void TearDown() override
    {
        for (Gint id : outputs)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(id));
            EXPECT_EQ(GERROR_NONE, gclosews(id));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(source));
        }
        std::filesystem::remove(path);
        std::filesystem::remove(path + ".replayed");
        TestGKSOpen::TearDown();
    }

    void save(std::string_view bytes) const
    {
        std::ofstream output(path, std::ios::binary);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        ASSERT_TRUE(output.good());
    }

    void saveMessage()
    {
        file.add(7, 1, "Message NoAction 'abc'", {0, 0, 3, 'a', 'b', 'c'});
        save(file.complete());
    }

    bool binary() const { return GetParam() == cgm::Encoding::Binary; }

    Gwstype type() const
    {
        return binary() ? GWSTYPE_CGM_BINARY_INPUT : GWSTYPE_CGM_CLEAR_TEXT_INPUT;
    }

    Gint open()
    {
        const Gint status = gopenws(source, path.c_str(), type());
        opened = status == GERROR_NONE;
        return status;
    }

    CgmRecording *record(Gint id = 43, Gwstype type = GWSTYPE_TEK4105)
    {
        CgmRecording *capture = nullptr;
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<CgmRecording> recording = std::make_unique<CgmRecording>();
            capture = recording.get();
            return recording;
        });
        const Gint status = gopenws(id, "cgm-recording", type);
        gks::setWorkstationFactoryForTest({});
        EXPECT_EQ(GERROR_NONE, status);
        if (status != GERROR_NONE)
        {
            return nullptr;
        }
        EXPECT_EQ(GERROR_NONE, gactivatews(id));
        outputs.push_back(id);
        return capture;
    }

    Gint replayOne()
    {
        Ggksmit item{};
        if (const Gint status = ggetgksm(source, &item))
        {
            return status;
        }
        std::string payload(static_cast<std::size_t>(item.length), '\0');
        if (const Gint status = greadgksm(source, item.length, payload.data()))
        {
            return status;
        }
        return ginterpret(&item, payload.data());
    }

    static constexpr Gint source = 42;
    cgm_test::Metafile file{GetParam()};
    std::string path;
    bool opened = false;
    std::vector<Gint> outputs;
};

TEST_P(TestCgmInput, registersAMetafileInputCategory)
{
    Gwscat category{};

    const Gint status = ginqwscategory(type(), &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GMI, category);
}

TEST_P(TestCgmInput, rejectsAnEncodingMismatch)
{
    const cgm_test::Metafile other(binary() ? cgm::Encoding::ClearText : cgm::Encoding::Binary);
    save(other.complete());

    const Gint status = open();

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

TEST_P(TestCgmInput, opensAFileForInput)
{
    save(file.complete());

    const Gint status = open();

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_P(TestCgmInput, rejectsAMissingFile)
{
    std::filesystem::remove(path);

    const Gint status = open();

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

TEST_P(TestCgmInput, cannotActivateAnInputWorkstation)
{
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());

    const Gint status = gactivatews(source);

    EXPECT_EQ(GERROR_WS_IS_MI, status);
}

TEST_P(TestCgmInput, rejectsGraphicalOutputToTheInputWorkstation)
{
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());

    const Gint status = gclearws(source, GALWAYS);

    EXPECT_EQ(GERROR_WS_IS_MI, status);
}

TEST_P(TestCgmInput, hasNoInteractiveInputDevices)
{
    Gnumdev devices{};

    const Gint status = ginqnumavailinput(type(), &devices);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

INSTANTIATE_TEST_SUITE_P(Encodings, TestCgmInput,
    testing::Values(cgm::Encoding::Binary, cgm::Encoding::ClearText), encodingName);
TEST_P(TestCgmInput, inspectsTheSameItemUntilItIsRead)
{
    saveMessage();
    ASSERT_EQ(GERROR_NONE, open());

    Ggksmit first{};
    Ggksmit next{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(source, &first));
    ASSERT_EQ(GERROR_NONE, ggetgksm(source, &next));

    EXPECT_EQ(5, first.type);
    EXPECT_EQ(3, first.length);
    EXPECT_EQ(first.type, next.type);
    EXPECT_EQ(first.length, next.length);
}

TEST_P(TestCgmInput, consumesAShortReadAndKeepsTheRequestedPrefix)
{
    saveMessage();
    ASSERT_EQ(GERROR_NONE, open());
    Gchar prefix[2]{};

    ASSERT_EQ(GERROR_NONE, greadgksm(source, 2, prefix));
    Ggksmit next{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(source, &next));

    EXPECT_EQ("ab", std::string(prefix, 2));
    EXPECT_EQ(0, next.type);
}

TEST_P(TestCgmInput, readsTheWholePayload)
{
    saveMessage();
    ASSERT_EQ(GERROR_NONE, open());
    Gchar message[3]{};

    ASSERT_EQ(GERROR_NONE, greadgksm(source, 3, message));

    EXPECT_EQ("abc", std::string(message, 3));
}

TEST_P(TestCgmInput, consumesOneEndItemAfterASkip)
{
    saveMessage();
    ASSERT_EQ(GERROR_NONE, open());

    ASSERT_EQ(GERROR_NONE, greadgksm(source, 0, nullptr));
    Ggksmit end{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(source, &end));
    ASSERT_EQ(GERROR_NONE, greadgksm(source, 0, nullptr));

    EXPECT_EQ(0, end.type);
    EXPECT_EQ(0, end.length);
    EXPECT_EQ(GERROR_NO_MORE_ITEMS, ggetgksm(source, &end));
}

TEST_P(TestCgmInput, leavesGksOperatingStateUndisturbedDuringReading)
{
    saveMessage();
    ASSERT_EQ(GERROR_NONE, open());

    Ggksmit item{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(source, &item));
    ASSERT_EQ(GERROR_NONE, greadgksm(source, 0, nullptr));

    Gopst operatingState{};
    ASSERT_EQ(GERROR_NONE, ginqopst(&operatingState));
    EXPECT_EQ(GWSOP, operatingState);
}
TEST_P(TestCgmInput, latchesATruncatedReadWithoutChangingTheItem)
{
    save(file.inPicture());
    ASSERT_EQ(GERROR_NONE, open());
    Ggksmit item{99, 17};

    const Gint first = ggetgksm(source, &item);
    const Gint repeat = greadgksm(source, 0, nullptr);

    EXPECT_EQ(GERROR_INVALID_ITEM, first);
    EXPECT_EQ(first, repeat);
    EXPECT_EQ(99, item.type);
    EXPECT_EQ(17, item.length);
}

TEST_P(TestCgmInput, rejectsAnUnsupportedEscape)
{
    file.add(6, 1, "Escape 42 'x'", {0, 42, 1, 'x'});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());

    Ggksmit item{};
    const Gint status = ggetgksm(source, &item);

    EXPECT_EQ(GERROR_CANT_INTERPRET_ITEM, status);
}

TEST_P(TestCgmInput, reportsStreamFailureAsWorkstationIO)
{
    std::unique_ptr<std::istringstream> stream =
        std::make_unique<std::istringstream>(file.complete());
    std::istringstream *const handle = stream.get();
    const std::unique_ptr<gks::Workstation> input =
        gks::openCgmInputStream(std::move(stream), GetParam());
    ASSERT_TRUE(input);
    handle->setstate(std::ios::badbit);
    Ggksmit item{};

    const GError status = input->inspectMetafileItem(item);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
}

TEST_P(TestCgmInput, preservesTheDecoderLocationForLimitFailures)
{
    file.add(7, 1, "Message NoAction '1234567890123456789012345678901234'",
        {0, 0, 30, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '1', '2', '3',
            '4', '5', '6', '7', '8', '9', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0'}, 8);
    cgm::ReadLimits limits{};
    limits.elementBytes = 20;
    std::unique_ptr<std::istringstream> stream =
        std::make_unique<std::istringstream>(file.complete());
    const std::unique_ptr<gks::Workstation> input =
        gks::openCgmInputStream(std::move(stream), GetParam(), limits);
    ASSERT_TRUE(input);
    Ggksmit item{};

    const GError status = input->inspectMetafileItem(item);

    EXPECT_EQ(GERROR_GKS_STORAGE_OVERFLOW, status);
    const std::optional<gks::CgmReadDiagnostic> diagnostic = gks::cgmReadDiagnostic(*input);
    ASSERT_TRUE(diagnostic.has_value());
    EXPECT_GT(diagnostic->location.offset, 0u);
}
TEST_P(TestCgmInput, exposesAClearAtTheStartOfTheNextPicture)
{
    file.end();
    file.begin();
    file.body();
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    Ggksmit item{};

    ASSERT_EQ(GERROR_NONE, ggetgksm(source, &item));

    EXPECT_EQ(1, item.type);
}

TEST(TestCgmCoordinates, fitsSignedReversedExtentsWithoutStretching)
{
    gks::CgmCoordinates coordinates;
    const cgm::IntegerVdcRectangle extent{{{200, -200}, {-200, 0}}};

    ASSERT_TRUE(coordinates.setExtent(extent));
    const std::optional<Gpoint> mappedFirst = coordinates.position(cgm::Point<std::int64_t>{200, -200});
    const std::optional<Gpoint> mappedLast = coordinates.position(cgm::Point<std::int64_t>{-200, 0});
    ASSERT_TRUE(mappedFirst);
    ASSERT_TRUE(mappedLast);
    const Gpoint first = *mappedFirst;
    const Gpoint last = *mappedLast;

    EXPECT_FLOAT_EQ(0, first.x);
    EXPECT_FLOAT_EQ(0.25f, first.y);
    EXPECT_FLOAT_EQ(1, last.x);
    EXPECT_FLOAT_EQ(0.75f, last.y);
}

TEST(TestCgmCoordinates, normalizesClipCornersIndependentlyOfAxisDirection)
{
    gks::CgmCoordinates coordinates;
    ASSERT_TRUE(coordinates.setExtent(cgm::IntegerVdcRectangle{{{200, 0}, {0, 200}}}));

    const std::optional<Glimit> bounds =
        coordinates.rectangle(cgm::IntegerVdcRectangle{{{50, 40}, {100, 80}}});

    ASSERT_TRUE(bounds.has_value());
    EXPECT_FLOAT_EQ(0.5f, bounds->xmin);
    EXPECT_FLOAT_EQ(0.75f, bounds->xmax);
    EXPECT_FLOAT_EQ(0.2f, bounds->ymin);
    EXPECT_FLOAT_EQ(0.4f, bounds->ymax);
}
TEST_P(TestCgmInput, appliesThePictureBackgroundAsAColorItem)
{
    cgm_test::Metafile picture(GetParam(), false);
    picture.begin();
    picture.add(2, 7, "BackColr 64 128 0", {64, 128, 0});
    picture.body();
    save(picture.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const destination = record();
    ASSERT_NE(nullptr, destination);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, destination->palette.count(0));
    EXPECT_FLOAT_EQ(64.0f / 255, destination->palette.at(0).red);
}

TEST_P(TestCgmInput, preservesColorsOfPriorMarksWhenAnIndexIsRedefined)
{
    CgmRecording *const destination = record();
    ASSERT_NE(nullptr, destination);
    const gks::RetainedPolyline primitive{{{0, 0}, {1, 1}}, GLN_SOLID, 0, 1, {}};
    const gks::MetafileItemData red = gks::encodeMetafilePrimitive(primitive, {}, {}, 0, {{1, 0, 0}});
    const gks::MetafileItemData blue = gks::encodeMetafilePrimitive(primitive, {}, {}, 0, {{0, 0, 1}});

    const Ggksmit redItem{static_cast<Gint>(red.type), static_cast<Gint>(red.payload.size())};
    const Ggksmit blueItem{static_cast<Gint>(blue.type), static_cast<Gint>(blue.payload.size())};
    ASSERT_EQ(GERROR_NONE, ginterpret(&redItem, red.payload.data()));
    ASSERT_EQ(GERROR_NONE, ginterpret(&blueItem, blue.payload.data()));

    ASSERT_EQ(2u, destination->lines.size());
    const Gint first = destination->lines[0].colorIndex;
    const Gint second = destination->lines[1].colorIndex;
    EXPECT_NE(first, second);
    Gcobundl original{};
    ASSERT_EQ(GERROR_NONE, ginqcolorrep(43, first, &original));
    EXPECT_FLOAT_EQ(1, original.red);
    EXPECT_FLOAT_EQ(0, original.blue);
}
TEST_P(TestCgmInput, replaysAClippedPolylineWithScaledWidth)
{
    file.add(5, 2, "LineType 2", {0, 2});
    file.add(5, 3, "LineWidth 2", {0, 2, 0, 0});
    file.add(3, 5, "ClipRect 0,0 20000,25000", {0, 0, 0, 0, 78, 32, 97, 168});
    file.add(4, 1, "Line 0,0 16384,16384", {0, 0, 0, 0, 64, 0, 64, 0});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->lines.size());
    const gks::RetainedPolyline &line = target->lines.front();
    EXPECT_EQ(GLN_DASHED, line.lineType);
    EXPECT_FLOAT_EQ(2, line.widthScale);
    EXPECT_NEAR(0.5, line.points.back().x, 0.0001);
    ASSERT_TRUE(line.clip);
    EXPECT_FLOAT_EQ(20000.0f / 32767, line.clip->xmax);
}

TEST_P(TestCgmInput, mapsAbsoluteWidthThroughTheDestinationViewport)
{
    cgm_test::Metafile picture(GetParam(), false);
    picture.begin();
    picture.add(2, 3, "LineWidthMode Abs", {0, 0});
    picture.add(2, 6, "VDCExt 0,0 100,100", {0, 0, 0, 0, 0, 100, 0, 100});
    picture.body();
    picture.add(5, 3, "LineWidth 4", {0, 4});
    picture.add(4, 1, "Line 0,0 50,50", {0, 0, 0, 0, 0, 50, 0, 50});
    save(picture.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(43, &viewport));

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->lines.size());
    EXPECT_FLOAT_EQ(4, target->lines.front().widthScale);
}

TEST_P(TestCgmInput, leavesDisjointPairsUnconnected)
{
    file.add(4, 2, "DisjtLine 0,0 100,100 200,200 300,300",
        {0, 0, 0, 0, 0, 100, 0, 100, 0, 200, 0, 200, 1, 44, 1, 44});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());
    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(2u, target->lines.size());
    EXPECT_EQ(2u, target->lines[0].points.size());
    EXPECT_EQ(2u, target->lines[1].points.size());
}

TEST_P(TestCgmInput, usesIndexedColorAtTheTimeOfEachLine)
{
    file.add(5, 34, "ColrTable 2 255 0 0", {2, 255, 0, 0});
    file.add(5, 4, "LineColr 2", {2});
    file.add(4, 1, "Line 0,0 100,100", {0, 0, 0, 0, 0, 100, 0, 100});
    file.add(5, 34, "ColrTable 2 0 0 255", {2, 0, 0, 255});
    file.add(4, 1, "Line 100,100 200,200", {0, 100, 0, 100, 0, 200, 0, 200});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());
    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(2u, target->lines.size());
    EXPECT_NE(target->lines[0].colorIndex, target->lines[1].colorIndex);
}
TEST_P(TestCgmInput, replaysNativeMarkersWithTheirTypeAndSize)
{
    file.add(5, 6, "MarkerType 2", {0, 2});
    file.add(5, 7, "MarkerSize 2", {0, 2, 0, 0});
    file.add(4, 3, "Marker 16384,16384", {64, 0, 64, 0});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->markers.size());
    EXPECT_EQ(GMK_PLUS, target->markers.front().type);
    EXPECT_FLOAT_EQ(2, target->markers.front().size);
    EXPECT_FLOAT_EQ(6, target->markerRadius);
}

TEST_P(TestCgmInput, mapsAbsoluteMarkerSizeThroughTheDestinationViewport)
{
    cgm_test::Metafile picture(GetParam(), false);
    picture.begin();
    picture.add(2, 4, "MarkerSizeMode Abs", {0, 0});
    picture.add(2, 6, "VDCExt 0,0 100,100", {0, 0, 0, 0, 0, 100, 0, 100});
    picture.body();
    picture.add(5, 6, "MarkerType 4", {0, 4});
    picture.add(5, 7, "MarkerSize 10", {0, 10});
    picture.add(4, 3, "Marker 50,50", {0, 50, 0, 50});
    save(picture.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(43, &viewport));

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->markers.size());
    EXPECT_FLOAT_EQ(5, target->markerRadius);
}

TEST_P(TestCgmInput, fallsBackToClippedMarkerStrokes)
{
    file.add(3, 5, "ClipRect 100,100 20000,25000", {0, 100, 0, 100, 78, 32, 97, 168});
    file.add(5, 6, "MarkerType 2", {0, 2});
    file.add(4, 3, "Marker 100,100", {0, 100, 0, 100});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);
    target->acceptMarkers = false;

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_FALSE(target->lines.empty());
    EXPECT_GE(target->lines.front().points.front().x, 100.0f / 32767);
}
TEST_P(TestCgmInput, joinsTextContinuationsBeforeReplayingTheLabel)
{
    file.add(4, 4, "Text 100,100 NotFinal 'A''B'", {0, 100, 0, 100, 0, 0, 3, 'A', 39, 'B'});
    file.add(4, 6, "ApndText Final 'C'", {0, 1, 1, 'C'});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->labels.size());
    EXPECT_EQ("A'BC", target->labels.front().string);
}

TEST_P(TestCgmInput, preservesTextOrientationAndHeight)
{
    file.add(5, 15, "CharHeight 1000", {3, 232});
    file.add(5, 16, "CharOri -1 0 0 1", {255, 255, 0, 0, 0, 0, 0, 1});
    file.add(5, 17, "TextPath Up", {0, 2});
    file.add(5, 12, "CharExpan 2", {0, 2, 0, 0});
    file.add(5, 13, "CharSpace 0.5", {0, 0, 128, 0});
    file.add(4, 4, "Text 100,100 Final 'T'", {0, 100, 0, 100, 0, 1, 1, 'T'});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->labels.size());
    const gks::Text &label = target->labels.front();
    EXPECT_FLOAT_EQ(-1000.0f / 32767, label.up.x);
    EXPECT_FLOAT_EQ(1000.0f / 32767, label.base.y);
    EXPECT_EQ(GTP_UP, label.path);
    EXPECT_FLOAT_EQ(2, label.expansion);
    EXPECT_FLOAT_EQ(0.5f, label.spacing);
}
TEST_P(TestCgmInput, replaysHollowAndSolidPolygons)
{
    file.add(4, 7, "Polygon 0,0 100,0 100,200", {0, 0, 0, 0, 0, 100, 0, 0, 0, 100, 0, 200});
    file.add(5, 22, "IntStyle Solid", {0, 1});
    file.add(4, 7, "Polygon 100,100 200,100 200,200",
        {0, 100, 0, 100, 0, 200, 0, 100, 0, 200, 0, 200});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());
    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(2u, target->fills.size());
    EXPECT_EQ(GHOLLOW, target->fills[0].interior);
    EXPECT_EQ(GSOLID, target->fills[1].interior);
}

TEST_P(TestCgmInput, mapsHorizontalHatchToTheGksHatchFamily)
{
    file.add(5, 22, "IntStyle Hatch", {0, 3});
    file.add(5, 24, "HatchIndex 1", {0, 1});
    file.add(4, 7, "Polygon 0,0 100,0 100,200", {0, 0, 0, 0, 0, 100, 0, 0, 0, 100, 0, 200});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->fills.size());
    EXPECT_EQ(GHATCH, target->fills.front().interior);
    EXPECT_EQ(-2, target->fills.front().styleIndex);
}

TEST_P(TestCgmInput, preservesTheIndexedPatternBasisAndCells)
{
    file.add(5, 34, "ColrTable 2 255 0 0", {2, 255, 0, 0});
    file.add(5, 32, "PatTable 2 2 1 0 1,2", {0, 2, 0, 2, 0, 1, 0, 0, 1, 2});
    file.add(5, 25, "PatIndex 2", {0, 2});
    file.add(5, 31, "FillRefPt 100,200", {0, 100, 0, 200});
    file.add(5, 33, "PatSize 0,200 100,0", {0, 0, 0, 200, 0, 100, 0, 0});
    file.add(5, 22, "IntStyle Pat", {0, 2});
    file.add(4, 7, "Polygon 0,0 100,0 100,200", {0, 0, 0, 0, 0, 100, 0, 0, 0, 100, 0, 200});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->fills.size());
    const gks::FillArea &area = target->fills.front();
    EXPECT_EQ(GPATTERN, area.interior);
    ASSERT_TRUE(area.indexedPattern);
    ASSERT_EQ(2u, area.indexedPattern->colors.size());
    EXPECT_NE(area.indexedPattern->colors[0], area.indexedPattern->colors[1]);
    EXPECT_FLOAT_EQ(100.0f / 32767, area.patternWidth.x);
    EXPECT_FLOAT_EQ(200.0f / 32767, area.patternHeight.y);
    EXPECT_FLOAT_EQ(100.0f / 32767, area.patternReference.x);
}
TEST_P(TestCgmInput, retainsTheDirectedCellGrid)
{
    file.add(3, 5, "ClipRect 200,100 400,300", {0, 200, 0, 100, 1, 144, 1, 44});
    file.add(4, 9, "CellArray 100,300 400,100 400,300 3 2 255 (1,0,1) (0,1,0)",
        {0, 100, 1, 44, 1, 144, 0, 100, 1, 144, 1, 44,
            0, 3, 0, 2, 0, 8, 0, 1, 1, 0, 1, 0, 0, 1, 0});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->arrays.size());
    const gks::CellArray &grid = target->arrays.front();
    EXPECT_EQ(3u, grid.dimensions.x_dim);
    EXPECT_EQ(2u, grid.dimensions.y_dim);
    EXPECT_FLOAT_EQ(100.0f / 32767, grid.rectangle.ul.x);
    EXPECT_FLOAT_EQ(300.0f / 32767, grid.rectangle.ul.y);
    EXPECT_FLOAT_EQ(400.0f / 32767, grid.rectangle.lr.x);
    EXPECT_FLOAT_EQ(100.0f / 32767, grid.rectangle.lr.y);
    ASSERT_TRUE(grid.clip);
    EXPECT_FLOAT_EQ(200.0f / 32767, grid.clip->xmin);
    EXPECT_NE(grid.colorAt(0, 0), grid.colorAt(0, 1));
    EXPECT_EQ(grid.colorAt(0, 0), grid.colorAt(1, 1));
}

TEST_P(TestCgmInput, expandsCellRunsWithoutChangingTheirRowOrder)
{
    file.add(4, 9, "CellArray 0,0 300,200 300,0 3 2 3 (1,0) (1)",
        {0, 0, 0, 0, 1, 44, 0, 200, 1, 44, 0, 0,
            0, 3, 0, 2, 0, 2, 0, 0, 0, 1, 64, 0, 128, 0, 0, 3, 64, 0});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->arrays.size());
    const gks::CellArray &grid = target->arrays.front();
    EXPECT_NE(grid.colorAt(0, 0), grid.colorAt(1, 0));
    EXPECT_EQ(grid.colorAt(1, 0), grid.colorAt(2, 0));
    EXPECT_EQ(grid.colorAt(0, 0), grid.colorAt(0, 1));
    EXPECT_EQ(grid.colorAt(0, 1), grid.colorAt(2, 1));
}

TEST_P(TestCgmInput, replaysSkewedCellsAsDirectedQuadrilaterals)
{
    file.add(4, 9, "CellArray 0,0 300,200 200,100 2 1 255 (1,0)",
        {0, 0, 0, 0, 1, 44, 0, 200, 0, 200, 0, 100,
            0, 2, 0, 1, 0, 8, 0, 1, 1, 0});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());
    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(2u, target->fills.size());
    const gks::FillArea &first = target->fills[0];
    const gks::FillArea &last = target->fills[1];
    ASSERT_EQ(4u, first.points.size());
    ASSERT_EQ(4u, last.points.size());
    EXPECT_EQ(GSOLID, first.interior);
    EXPECT_FLOAT_EQ(100.0f / 32767, first.points[1].x);
    EXPECT_FLOAT_EQ(50.0f / 32767, first.points[1].y);
    EXPECT_FLOAT_EQ(300.0f / 32767, last.points[2].x);
    EXPECT_FLOAT_EQ(200.0f / 32767, last.points[2].y);
}
TEST_P(TestCgmInput, replaysFiniteRealCoordinatesAtTheirDeclaredExtent)
{
    cgm_test::Metafile real(GetParam(), false);
    real.add(1, 3, "VDCType Real", {0, 1});
    real.begin();
    real.add(2, 6, "VDCExt 0,0 1,1", {0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0});
    real.body();
    real.add(3, 2, "VDCRealPrec -10 10 4", {0, 1, 0, 16, 0, 16});
    real.add(4, 1, "Line .25,.625 .75,.125", {0, 0, 128, 0, 0, 1, 64, 0, 0, 1, 128, 0, 0, 0, 64, 0});
    save(real.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->lines.size());
    ASSERT_EQ(2u, target->lines.front().points.size());
    EXPECT_FLOAT_EQ(0.25f, target->lines[0].points[0].x);
    EXPECT_FLOAT_EQ(0.625f, target->lines[0].points[0].y);
    EXPECT_FLOAT_EQ(0.75f, target->lines[0].points[1].x);
    EXPECT_FLOAT_EQ(0.125f, target->lines[0].points[1].y);
}

TEST_P(TestCgmInput, realizesDirectColorAgainstItsComponentExtent)
{
    cgm_test::Metafile direct(GetParam(), false);
    direct.add(1, 10, "ColrValueExt 10 20 30 110 220 230", {10, 20, 30, 110, 220, 230});
    direct.begin();
    direct.add(2, 2, "ColrMode Direct", {0, 1});
    direct.body();
    direct.add(5, 4, "LineColr 50 80 190", {50, 80, 190});
    direct.add(4, 1, "Line 0,0 100,200", {0, 0, 0, 0, 0, 100, 0, 200});
    save(direct.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record(43, GWSTYPE_TEK4205);
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->lines.size());
    Gcobundl realized{};
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(43, target->lines[0].colorIndex, GREALIZED, &realized));
    EXPECT_FLOAT_EQ(0.4f, realized.red);
    EXPECT_FLOAT_EQ(0.3f, realized.green);
    EXPECT_FLOAT_EQ(0.8f, realized.blue);
}
TEST_P(TestCgmInput, roundTripsMixedPrimitivesAcrossPictures)
{
    const Gwstype writer = binary() ? GWSTYPE_CGM_BINARY : GWSTYPE_CGM_CLEAR_TEXT;
    Gpoint line[]{{0.125f, 0.25f}, {0.75f, 0.875f}};
    Gpoint marker{0.5f, 0.5f};
    Gpoint label{0.25f, 0.25f};
    Gpoint triangle[]{{0.25f, 0.25f}, {0.5f, 0.75f}, {0.75f, 0.25f}};
    Grect rectangle{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim dimensions{2, 1};
    Gint colors[]{1, 2};
    Gtxfp courier{1, GP_STRING};
    constexpr Gint output = 44;
    ASSERT_EQ(GERROR_NONE, gopenws(output, path.c_str(), writer));
    ASSERT_EQ(GERROR_NONE, gactivatews(output));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&courier));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.05f));
    ASSERT_EQ(GERROR_NONE, gtext(&label, "A'B"));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gfillarea(3, triangle));
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    ASSERT_EQ(GERROR_NONE, gclearws(output, GALWAYS));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(output));
    ASSERT_EQ(GERROR_NONE, gclosews(output));
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    std::vector<Gint> itemTypes;
    for (;;)
    {
        Ggksmit item{};
        const Gint status = ggetgksm(source, &item);
        if (status == GERROR_NO_MORE_ITEMS)
        {
            break;
        }
        ASSERT_EQ(GERROR_NONE, status);
        ASSERT_LT(itemTypes.size(), 12u);
        itemTypes.push_back(item.type);
        ASSERT_EQ(GERROR_NONE, replayOne()) << "item type " << item.type;
    }

    const std::vector<Gint> expected{56, 11, 12, 13, 14, 15, 1, 56, 11, 0};
    EXPECT_EQ(expected, itemTypes);
    EXPECT_EQ(1, target->clears);
    ASSERT_EQ(2u, target->lines.size());
    EXPECT_NEAR(0.125f, target->lines.front().points.front().x, 0.0001f);
    EXPECT_NEAR(0.875f, target->lines.back().points.back().y, 0.0001f);
    EXPECT_EQ(1u, target->markers.size());
    ASSERT_EQ(1u, target->labels.size());
    EXPECT_EQ("A'B", target->labels.front().string);
    ASSERT_EQ(1u, target->fills.size());
    EXPECT_EQ(GSOLID, target->fills.front().interior);
    ASSERT_EQ(1u, target->arrays.size());
    EXPECT_NE(target->arrays.front().colorAt(0, 0), target->arrays.front().colorAt(1, 0));
}

TEST_P(TestCgmInput, reportsAnUntranslatedDrawingPrimitive)
{
    file.add(4, 12, "Circle 100,100 20", {0, 100, 0, 100, 0, 20});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    Ggksmit item{};

    const Gint status = ggetgksm(source, &item);

    EXPECT_EQ(GERROR_CANT_INTERPRET_ITEM, status);
}

TEST_P(TestCgmInput, canInterpretACopiedItemAfterClosingItsSource)
{
    file.add(4, 1, "Line 0,0 100,100", {0, 0, 0, 0, 0, 100, 0, 100});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);
    Ggksmit item{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(source, &item));
    std::string data(static_cast<std::size_t>(item.length), '\0');
    ASSERT_EQ(GERROR_NONE, greadgksm(source, item.length, data.data()));
    ASSERT_EQ(GERROR_NONE, gclosews(source));
    opened = false;

    const Gint status = ginterpret(&item, data.data());

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(1u, target->lines.size());
    EXPECT_FLOAT_EQ(100.0f / 32767, target->lines.front().points.back().x);
}
TEST_P(TestCgmInput, canReplayAnIndependentFixtureIntoAFileWorkstation)
{
    file.add(4, 1, "Line 0,0 16384,16384", {0, 0, 0, 0, 64, 0, 64, 0});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    const std::string replayedPath = path + ".replayed";
    const Gwstype writer = binary() ? GWSTYPE_CGM_CLEAR_TEXT : GWSTYPE_CGM_BINARY;
    constexpr Gint output = 44;
    ASSERT_EQ(GERROR_NONE, gopenws(output, replayedPath.c_str(), writer));
    ASSERT_EQ(GERROR_NONE, gactivatews(output));
    outputs.push_back(output);

    ASSERT_EQ(GERROR_NONE, replayOne());
    ASSERT_EQ(GERROR_NONE, gdeactivatews(output));
    ASSERT_EQ(GERROR_NONE, gclosews(output));
    outputs.pop_back();

    std::ifstream stream(replayedPath, std::ios::binary);
    const std::unique_ptr<cgm::MetafileReader> reader = cgm::createReader(stream,
        binary() ? cgm::Encoding::ClearText : cgm::Encoding::Binary);
    std::optional<cgm::Element> element;
    do
    {
        element = reader->next();
    } while (element && !std::holds_alternative<cgm::IntegerPolyline>(*element));
    ASSERT_TRUE(element.has_value());
    const cgm::IntegerPolyline &drawn = std::get<cgm::IntegerPolyline>(*element);
    ASSERT_EQ(2u, drawn.points.size());
    EXPECT_EQ(16384, drawn.points.back().x);
    EXPECT_EQ(16384, drawn.points.back().y);
}
TEST_P(TestCgmInput, selectsAnExplicitPolylineBundleForBundledAspects)
{
    cgm_test::Metafile picture(GetParam(), false, 2);
    picture.begin();
    picture.add(2, 11, "LineRep 2 2 3 1", {0, 2, 0, 2, 0, 3, 0, 0, 1});
    picture.body();
    picture.add(5, 1, "LineIndex 2", {0, 2});
    picture.add(5, 2, "LineType 1", {0, 1});
    picture.add(5, 35, "ASF LineType Bundled, LineWidth Bundled", {0, 0, 0, 1, 0, 1, 0, 1});
    picture.add(4, 1, "Line 0,0 100,100", {0, 0, 0, 0, 0, 100, 0, 100});
    save(picture.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->lines.size());
    EXPECT_EQ(GLN_DASHED, target->lines[0].lineType);
    EXPECT_FLOAT_EQ(3, target->lines[0].widthScale);
}
TEST_P(TestCgmInput, preservesTextLayoutAttributes)
{
    file.add(5, 12, "CharExpan 1.5", {0, 1, 128, 0});
    file.add(5, 13, "CharSpace .25", {0, 0, 64, 0});
    file.add(5, 17, "TextPath Up", {0, 2});
    file.add(5, 18, "TextAlign Ctr Half 0 0", {0, 2, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0});
    file.add(4, 4, "Text 100,200 Final 'A'", {0, 100, 0, 200, 0, 1, 1, 'A'});
    save(file.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->labels.size());
    const gks::Text &label = target->labels.front();
    EXPECT_EQ(GTP_UP, label.path);
    EXPECT_EQ(GAH_CENTER, label.alignment.hor);
    EXPECT_EQ(GAV_HALF, label.alignment.ver);
    EXPECT_FLOAT_EQ(1.5, label.expansion);
    EXPECT_FLOAT_EQ(0.25, label.spacing);
}
TEST_P(TestCgmInput, usesTheUnitSquareWhenRealVdcOmitsItsExtent)
{
    cgm_test::Metafile real(GetParam(), false);
    real.add(1, 3, "VDCType Real", {0, 1});
    real.begin();
    real.body();
    real.add(4, 1, "Line 0,0 .5,.75", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 128, 0, 0, 0, 192, 0});
    save(real.complete());
    ASSERT_EQ(GERROR_NONE, open());
    CgmRecording *const target = record();
    ASSERT_NE(nullptr, target);

    ASSERT_EQ(GERROR_NONE, replayOne());

    ASSERT_EQ(1u, target->lines.size());
    ASSERT_EQ(2u, target->lines.front().points.size());
    EXPECT_FLOAT_EQ(0.5f, target->lines.front().points[1].x);
    EXPECT_FLOAT_EQ(0.75f, target->lines.front().points[1].y);
}
} // namespace

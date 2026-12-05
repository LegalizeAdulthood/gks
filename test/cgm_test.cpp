#include <cgm/cgm.h>
#include <cgm/reader.h>
#include <gks/cgm.h>
#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>
#include <postscript_test_output.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

TEST(TestCgmPackage, linksThePublicWriterFactory)
{
    std::ostringstream stream;

    const std::unique_ptr<cgm::MetafileWriter> writer = cgm::create(stream, cgm::Encoding::Binary);

    EXPECT_NE(nullptr, writer);
}

namespace
{
struct Element
{
    int group;
    int id;
    std::string_view keyword;
};

struct BinaryElement
{
    int group;
    int id;
    std::string data;
};

unsigned word(std::string_view bytes, std::size_t offset)
{
    if (offset + 2 > bytes.size())
    {
        throw std::runtime_error("Truncated CGM word");
    }
    return (static_cast<unsigned char>(bytes[offset]) << 8)
        | static_cast<unsigned char>(bytes[offset + 1]);
}

std::vector<BinaryElement> decodeBinary(std::string_view bytes)
{
    std::vector<BinaryElement> result;
    std::size_t at = 0;
    while (at < bytes.size())
    {
        const unsigned header = word(bytes, at);
        at += 2;
        BinaryElement element{static_cast<int>(header >> 12),
            static_cast<int>((header >> 5) & 127), {}};
        const unsigned shortLength = header & 31;
        unsigned partition = shortLength;
        do
        {
            if (shortLength == 31)
            {
                partition = word(bytes, at);
                at += 2;
            }
            const unsigned count = partition & 0x7FFF;
            if (count + (count & 1) > bytes.size() - at)
            {
                throw std::runtime_error("Truncated CGM partition");
            }
            if ((count & 1) && ((partition & 0x8000) || bytes[at + count] != '\0'))
            {
                throw std::runtime_error("Invalid CGM partition padding");
            }
            element.data.append(bytes.substr(at, count));
            at += count + (count & 1);
        } while (partition & 0x8000);
        result.push_back(std::move(element));
    }
    return result;
}

std::vector<std::string> decodeText(std::string_view bytes)
{
    std::vector<std::string> result;
    std::size_t start = bytes.find_first_not_of(" \r\n\t");
    char delimiter = '\0';
    for (std::size_t i = start; i < bytes.size(); ++i)
    {
        const char c = bytes[i];
        if (delimiter)
        {
            if (c == delimiter)
            {
                if (i + 1 < bytes.size() && bytes[i + 1] == delimiter)
                {
                    ++i;
                }
                else
                {
                    delimiter = '\0';
                }
            }
        }
        else if (c == '\'' || c == '"')
        {
            delimiter = c;
        }
        else if (c == ';')
        {
            result.emplace_back(bytes.substr(start, i - start));
            start = bytes.find_first_not_of(" \r\n\t", i + 1);
            if (start == std::string_view::npos)
            {
                return result;
            }
            i = start - 1;
        }
    }
    if (start != std::string_view::npos)
    {
        throw std::runtime_error("Truncated CGM clear-text element");
    }
    return result;
}

std::vector<int> integers(std::string operands)
{
    std::replace(operands.begin(), operands.end(), ',', ' ');
    std::istringstream stream(operands);
    return {std::istream_iterator<int>(stream), std::istream_iterator<int>()};
}

constexpr Element beginMetafile{0, 1, "BegMF"};
constexpr Element endMetafile{0, 2, "EndMF"};
constexpr Element beginPicture{0, 3, "BegPic"};
constexpr Element beginBody{0, 4, "BegPicBody"};
constexpr Element endPicture{0, 5, "EndPic"};
constexpr Element version{1, 1, "MFVersion"};
constexpr Element elementList{1, 11, "MFElemList"};
constexpr Element polyline{4, 1, "Line"};
constexpr Element vdcExtent{2, 6, "VDCExt"};
constexpr Element vdcPrecision{3, 1, "VDCIntegerPrec"};
constexpr Element colorMode{2, 2, "ColrMode"};
constexpr Element backgroundColor{2, 7, "BackColr"};
constexpr Element colorPrecision{1, 7, "ColrPrec"};
constexpr Element colorIndexPrecision{1, 8, "ColrIndexPrec"};
constexpr Element maxColorIndex{1, 9, "MaxColrIndex"};
constexpr Element colorTable{5, 34, "ColrTable"};
constexpr Element lineType{5, 2, "LineType"};
constexpr Element lineWidthMode{2, 3, "LineWidthMode"};
constexpr Element lineWidth{5, 3, "LineWidth"};
constexpr Element lineColor{5, 4, "LineColr"};
constexpr Element markerSizeMode{2, 4, "MarkerSizeMode"};
constexpr Element polymarker{4, 3, "Marker"};
constexpr Element markerType{5, 6, "MarkerType"};
constexpr Element markerSize{5, 7, "MarkerSize"};
constexpr Element markerColor{5, 8, "MarkerColr"};
constexpr Element textPrimitive{4, 4, "Text"};
constexpr Element textFont{5, 10, "TextFontIndex"};
constexpr Element textOrientation{5, 16, "CharOri"};
constexpr Element polygon{4, 7, "Polygon"};
constexpr Element interiorStyle{5, 22, "IntStyle"};
constexpr Element hatchIndex{5, 24, "HatchIndex"};
constexpr Element patternTable{5, 32, "PatTable"};
constexpr Element patternSize{5, 33, "PatSize"};
constexpr Element cellArray{4, 9, "CellArray"};

class TestCgm : public TestGKSOpen, public testing::WithParamInterface<Gwstype>
{
protected:
    void open()
    {
        ASSERT_EQ(GERROR_NONE, gopenws(id, path.c_str(), GetParam()));
        opened = true;
    }

    void openWithOutput(postscript_test::OutputState &captured)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openCgmOutput(std::make_unique<postscript_test::ScriptedOutput>(captured), encoding());
        });
        const Gint result = gopenws(id, path.c_str(), GetParam());
        gks::setWorkstationFactoryForTest({});
        opened = result == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, result);
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(id));
        active = true;
    }

    void line(Gpoint first = {0.25f, 0.25f}, Gpoint last = {0.75f, 0.75f})
    {
        Gpoint points[]{first, last};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    void fill(Gflinter style, Gint index = 1)
    {
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(style));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(index));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.5f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    }

    Gint close()
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(id));
            active = false;
        }
        opened = false;
        return gclosews(id);
    }

    std::string capture() const
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    std::vector<std::string_view> elementOrder(const std::vector<Element> &catalog) const
    {
        const std::string file = capture();
        std::vector<std::string_view> order;
        if (GetParam() == GWSTYPE_CGM_BINARY)
        {
            for (const BinaryElement &element : decodeBinary(file))
            {
                const auto type = std::find_if(catalog.begin(), catalog.end(), [&](Element candidate)
                {
                    return element.group == candidate.group && element.id == candidate.id;
                });
                if (type != catalog.end())
                {
                    order.push_back(type->keyword);
                }
            }
        }
        else
        {
            for (const std::string &element : decodeText(file))
            {
                const std::string_view keyword = std::string_view(element)
                    .substr(0, element.find_first_of(" \t\r\n"));
                const auto type = std::find_if(catalog.begin(), catalog.end(), [&](Element candidate)
                {
                    return keyword == candidate.keyword;
                });
                if (type != catalog.end())
                {
                    order.push_back(type->keyword);
                }
            }
        }
        return order;
    }

    std::vector<std::string> operands(Element type) const
    {
        return operands(type, capture());
    }

    std::vector<std::string> operands(Element type, std::string_view file) const
    {
        std::vector<std::string> values;
        if (GetParam() == GWSTYPE_CGM_BINARY)
        {
            for (const BinaryElement &element : decodeBinary(file))
            {
                if (element.group == type.group && element.id == type.id)
                {
                    values.push_back(element.data);
                }
            }
        }
        else
        {
            for (const std::string &element : decodeText(file))
            {
                const std::size_t end = element.find_first_of(" \t\r\n");
                if (std::string_view(element).substr(0, end) == type.keyword)
                {
                    values.push_back(end == std::string::npos ? "" : element.substr(end + 1));
                }
            }
        }
        return values;
    }

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        path = std::string(test->name()) + "-" + std::to_string(GetParam()) + ".cgm";
        std::replace(path.begin(), path.end(), '/', '-');
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, close());
        }
        std::filesystem::remove(path);
        TestGKSOpen::TearDown();
    }

    static Gint nameNextPicture(const Gchar *name)
    {
        return postscript_test::fileEscape(id, GESC_CGM_NAME_NEXT_PICTURE, Gcgmpicturename{name});
    }

    std::vector<std::string> pictureNames() const
    {
        std::istringstream stream(capture());
        const std::unique_ptr<cgm::MetafileReader> reader = cgm::createReader(stream, encoding());
        std::vector<std::string> names;
        while (const std::optional<cgm::Element> element = reader->next())
        {
            if (const cgm::BeginPicture *picture = std::get_if<cgm::BeginPicture>(&*element))
            {
                names.push_back(picture->identifier);
            }
        }
        return names;
    }

    cgm::Encoding encoding() const
    {
        return GetParam() == GWSTYPE_CGM_BINARY ? cgm::Encoding::Binary : cgm::Encoding::ClearText;
    }

    static constexpr Gint id = 1;
    std::string path;
    postscript_test::OutputState scripted;
    bool opened = false;
    bool active = false;
};

INSTANTIATE_TEST_SUITE_P(Encodings, TestCgm,
    testing::Values(GWSTYPE_CGM_BINARY, GWSTYPE_CGM_CLEAR_TEXT));

TEST_P(TestCgm, copiesTheRequestedPictureName)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gchar name[] = "A named picture";
    ASSERT_EQ(GERROR_NONE, nameNextPicture(name));
    name[0] = 'X';

    ASSERT_NO_FATAL_FAILURE(line());
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ((std::vector<std::string>{"A named picture"}), pictureNames());
}

TEST_P(TestCgm, keepsTheNextPictureNameAcrossAnEmptyClear)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, nameNextPicture("After empty clear"));
    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));

    ASSERT_NO_FATAL_FAILURE(line());
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ((std::vector<std::string>{"After empty clear"}), pictureNames());
}

TEST_P(TestCgm, usesEachRequestedPictureNameOnce)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, nameNextPicture("First"));
    ASSERT_NO_FATAL_FAILURE(line());
    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));

    ASSERT_NO_FATAL_FAILURE(line());
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ((std::vector<std::string>{"First", "Picture 2"}), pictureNames());
}

TEST_P(TestCgm, keepsAQueuedNameForTheNextPictureWhenReplayingTheCurrentOne)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, nameNextPicture("Original"));
    ASSERT_NO_FATAL_FAILURE(line());
    ASSERT_EQ(GERROR_NONE, nameNextPicture("Next"));
    Glimit limits{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(id, &limits));
    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));

    ASSERT_NO_FATAL_FAILURE(line());
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ((std::vector<std::string>{"Original", "Next"}), pictureNames());
}

TEST_P(TestCgm, isMetafileOutput)
{
    Gwscat category{};

    const Gint result = ginqwscategory(GetParam(), &category);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GMO, category);
}

TEST_P(TestCgm, hasNoInputDevices)
{
    Gnumdev devices{};

    const Gint result = ginqnumavailinput(GetParam(), &devices);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_P(TestCgm, createsTheConnectionFile)
{
    open();

    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_P(TestCgm, rejectsAnUnopenableConnection)
{
    const std::string missing = path + "/missing.cgm";

    const Gint result = gopenws(id, missing.c_str(), GetParam());

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}

TEST_P(TestCgm, routesUserItemsOnlyToGksmInAMixedWorkstationSession)
{
    open();
    activate();
    const std::string gksmPath = path + ".gksm";
    constexpr Gint gksm = 2;
    ASSERT_EQ(GERROR_NONE, gopenws(gksm, gksmPath.c_str(), GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(gksm));

    const Gint result = gwritegksm(id, 120, 1, "x");
    const Gint gksmResult = gwritegksm(gksm, 120, 1, "x");

    EXPECT_EQ(GERROR_WS_NOT_MO, result);
    EXPECT_EQ(GERROR_NONE, gksmResult);

    EXPECT_EQ(GERROR_NONE, gdeactivatews(gksm));
    EXPECT_EQ(GERROR_NONE, gclosews(gksm));
    std::filesystem::remove(gksmPath);
}
TEST_P(TestCgm, closesAnEmptyMetafileWithoutCreatingAPicture)
{
    open();

    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ(1, operands(beginMetafile).size());
    EXPECT_EQ(1, operands(endMetafile).size());
    EXPECT_TRUE(operands(beginPicture).empty());
}

TEST_P(TestCgm, clearsAnEmptyWorkstationWithoutCreatingAPicture)
{
    open();

    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_TRUE(operands(beginPicture).empty());
}

TEST_P(TestCgm, framesASeparatePictureAfterEachNonemptyClear)
{
    open();
    activate();
    line();
    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));
    line();

    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ(2, operands(beginPicture).size());
    EXPECT_EQ(2, operands(beginBody).size());
    EXPECT_EQ(2, operands(endPicture).size());
    EXPECT_EQ(2, operands(polyline).size());
}

TEST_P(TestCgm, declaresTheVersionOneDrawingPlusControlSet)
{
    open();

    ASSERT_EQ(GERROR_NONE, close());

    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ((std::vector<std::string>{std::string("\x00\x01", 2)}), operands(version));
        EXPECT_EQ((std::vector<std::string>{std::string("\x00\x01\xff\xff\x00\x01", 6)}),
            operands(elementList));
    }
    else
    {
        EXPECT_EQ((std::vector<std::string>{"1"}), operands(version));
        ASSERT_EQ(1, operands(elementList).size());
        EXPECT_NE(std::string::npos, operands(elementList).front().find("DRAWINGPLUS"));
    }
}
TEST_P(TestCgm, transformsAndClipsALineToTheRequestedWindow)
{
    open();
    activate();
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    Glimit viewport{100, 1100, 200, 1200};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(id, &window));
    EXPECT_EQ(GERROR_NONE, gsetwsviewport(id, &viewport));
    line({0.0f, 0.25f}, {1.0f, 0.75f});

    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> lines = operands(polyline);
    ASSERT_EQ(1, lines.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        ASSERT_EQ(8, lines.front().size());
        EXPECT_EQ(100, word(lines.front(), 0));
        EXPECT_EQ(450, word(lines.front(), 2));
        EXPECT_EQ(1100, word(lines.front(), 4));
        EXPECT_EQ(950, word(lines.front(), 6));
    }
    else
    {
        EXPECT_EQ("100,450 1100,950", lines.front());
    }
}

TEST_P(TestCgm, declaresTheSignedIntegerDrawingExtent)
{
    open();
    activate();
    line();

    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> extent = operands(vdcExtent);
    ASSERT_EQ(1, extent.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ(std::string("\0\0\0\0\x7f\xff\x7f\xff", 8), extent.front());
        EXPECT_EQ((std::vector<std::string>{std::string("\0\x10", 2)}), operands(vdcPrecision));
    }
    else
    {
        EXPECT_EQ("0,0 32767,32767", extent.front());
        EXPECT_EQ((std::vector<std::string>{"-32767 32767"}), operands(vdcPrecision));
    }
}

TEST_P(TestCgm, retainsAVerticalLineOnTheRightVdcEdge)
{
    open();
    activate();

    line({1, 0}, {1, 1});
    ASSERT_EQ(GERROR_NONE, close());

    ASSERT_EQ(1, operands(polyline).size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ(std::string("\x7f\xff\0\0\x7f\xff\x7f\xff", 8),
            operands(polyline).front());
    }
    else
    {
        EXPECT_EQ("32767,0 32767,32767", operands(polyline).front());
    }
}
TEST_P(TestCgm, declaresAnEightBitIndexedPalette)
{
    open();
    activate();
    line();

    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\x08", 2) : "255"}),
        operands(colorPrecision));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\x08", 2) : "255"}),
        operands(colorIndexPrecision));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\xff", 1) : "255"}),
        operands(maxColorIndex));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\0", 2) : "Indexed"}),
        operands(colorMode));
}

TEST_P(TestCgm, usesIndexZeroAsThePictureBackground)
{
    open();
    activate();
    Gcobundl rgb{0.25f, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(id, 0, &rgb));
    line();

    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\x40\x80\xbf", 3) : "64 128 191"}),
        operands(backgroundColor));
}

TEST_P(TestCgm, emitsOnlyChangedPaletteEntriesAfterTheInitialTable)
{
    open();
    activate();
    line();
    Gcobundl rgb{0.25f, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(id, 255, &rgb));
    line();
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(id, 255, &rgb));
    line();

    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> tables = operands(colorTable);
    ASSERT_EQ(2, tables.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ(1 + 256 * 3, tables.front().size());
        EXPECT_EQ(std::string("\xff\x40\x80\xbf", 4), tables.back());
    }
    else
    {
        EXPECT_EQ("255 64 128 191", tables.back());
    }
}

TEST_P(TestCgm, establishesThePaletteAgainForTheNextPicture)
{
    open();
    activate();
    line();
    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));
    line();

    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> tables = operands(colorTable);
    ASSERT_EQ(2, tables.size());
    EXPECT_EQ(tables.front(), tables.back());
}
TEST_P(TestCgm, realizesTheSelectedPolylineBundle)
{
    open();
    activate();
    const Glnbundl bundle{GLN_DASHED, 3, 2};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(id, 2, &bundle));
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    aspects.ln_width = GBUNDLED;
    aspects.ln_color = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    ASSERT_EQ(GERROR_NONE, gsetlineind(2));
    line();

    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\x02", 2) : "2"}),
        operands(lineType));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\0", 2) : "Abs"}),
        operands(lineWidthMode));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\x03", 2) : "3"}),
        operands(lineWidth));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\x02", 1) : "2"}),
        operands(lineColor));
}

TEST_P(TestCgm, emitsLineAttributesOnlyWhenTheValuesChange)
{
    open();
    activate();
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    line();
    line();
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DOTTED));
    line();

    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ(2, operands(lineType).size());
    EXPECT_EQ(1, operands(lineWidth).size());
    EXPECT_EQ(1, operands(lineColor).size());
}

TEST_P(TestCgm, writesDisjointClippedSubpathsAsSeparatePolylines)
{
    open();
    activate();
    Gpoint points[]{{0.25f, 0.25f}, {1.25f, 0.25f}, {1.25f, 0.75f}, {0.75f, 0.75f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(4, points));
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ(2, operands(polyline).size());
}

TEST_P(TestCgm, breaksTheGksLongDashExtensionIntoSolidRuns)
{
    open();
    activate();
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_LONG_DASHED));

    line({0, 0.5f}, {0.01f, 0.5f});
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_GT(operands(polyline).size(), 1);
    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\x01", 2) : "1"}),
        operands(lineType));
}
TEST_P(TestCgm, writesNativeMarkersWithAbsoluteSize)
{
    open();
    activate();
    Gpoint centers[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(3));

    ASSERT_EQ(GERROR_NONE, gpolymarker(2, centers));
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ(2, operands(polymarker).size());
    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\0", 2) : "Abs"}),
        operands(markerSizeMode));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\x02", 2) : "2"}),
        operands(markerType));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\x0c", 2) : "12"}),
        operands(markerSize));
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\x03", 1) : "3"}),
        operands(markerColor));
}

TEST_P(TestCgm, resumesNativeMarkersAfterClippingOneAtTheEdge)
{
    open();
    activate();
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    Gpoint centers[]{{0, 0.25f}, {0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(2, centers));
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_FALSE(operands(polyline).empty());
    EXPECT_EQ(1, operands(polymarker).size());
}

TEST_P(TestCgm, batchesNativeDots)
{
    open();
    activate();
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint centers[]{{0.25f, 0.25f}, {0.75f, 0.75f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(2, centers));
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ(1, operands(polymarker).size());
}
TEST_P(TestCgm, quotesNativeTextWithoutChangingItsCharacters)
{
    open();
    activate();
    Gtxfp courier{1, GP_STRING};
    Gpoint position{0.2f, 0.2f};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&courier));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.025f));

    ASSERT_EQ(GERROR_NONE, gtext(&position, "A\"B;C"));
    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> labels = operands(textPrimitive);
    ASSERT_EQ(1, labels.size());
    ASSERT_EQ(1, operands(textFont).size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ(std::string("\x05" "A\"B;C", 6), labels.front().substr(6));
    }
    else
    {
        EXPECT_NE(std::string::npos, labels.front().find("\"A\"\"B;C\""));
    }
}

TEST_P(TestCgm, writesTheCompleteLongNativeTextString)
{
    open();
    activate();
    Gtxfp courier{1, GP_STRING};
    Gpoint position{0.02f, 0.5f};
    const std::string label(300, 'a');
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&courier));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.002f));

    ASSERT_EQ(GERROR_NONE, gtext(&position, label.c_str()));
    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> labels = operands(textPrimitive);
    ASSERT_EQ(1, labels.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        ASSERT_EQ(309, labels.front().size());
        EXPECT_EQ(255, static_cast<unsigned char>(labels.front().at(6)));
        EXPECT_EQ(300, word(labels.front(), 7));
        EXPECT_EQ(label, labels.front().substr(9));
    }
    else
    {
        EXPECT_NE(std::string::npos, labels.front().find(label));
    }
}

TEST_P(TestCgm, usesTheRotatedNativeRendererForExtentInquiry)
{
    open();
    Gtxfp courier{1, GP_STRING};
    Gpoint position{0.5f, 0.5f};
    Gpoint up{-1, 0};
    Gtxalign centered{GAH_CENTER, GAV_BASE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&courier));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.5f));
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&centered));

    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(id, &position, "AB", &extent));

    const float halfAdvance = 0.1f * 1.5f * 0.600f / 0.562f;
    EXPECT_NEAR(0.5f, extent.concat.y, 0.00001f);
    EXPECT_NEAR(0.5f - halfAdvance, extent.corner_1.y, 0.00001f);
    EXPECT_NEAR(0.5f + halfAdvance, extent.corner_2.y, 0.00001f);
}

TEST_P(TestCgm, writesSignedNativeTextOrientation)
{
    open();
    activate();
    Gtxfp courier{1, GP_STRING};
    Gpoint position{0.5f, 0.5f};
    Gpoint up{-1, 0};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&courier));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));

    ASSERT_EQ(GERROR_NONE, gtext(&position, "A"));
    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\x80\x01\0\0\0\0\x7f\xff", 8)
        : "-32767 0 0 32767"}), operands(textOrientation));
}

TEST_P(TestCgm, fallsBackToStrokesForAnUnsupportedTextPath)
{
    open();
    activate();
    Gtxfp courier{1, GP_STRING};
    Gpoint position{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&courier));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_UP));

    ASSERT_EQ(GERROR_NONE, gtext(&position, "AB"));
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_TRUE(operands(textPrimitive).empty());
    EXPECT_FALSE(operands(polyline).empty());
}
TEST_P(TestCgm, writesHollowAndSolidPolygons)
{
    open();
    activate();
    fill(GHOLLOW);
    fill(GSOLID);

    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\0", 2) : "Hollow",
        binary ? std::string("\0\1", 2) : "Solid"}), operands(interiorStyle));
    EXPECT_EQ(2, operands(polygon).size());
}

TEST_P(TestCgm, mapsTheGksVerticalHatchToTheCgmVerticalHatch)
{
    open();
    activate();
    fill(GHATCH, -1);

    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\0\2", 2) : "2"}),
        operands(hatchIndex));
    EXPECT_EQ(1, operands(polygon).size());
}

TEST_P(TestCgm, usesGksGeometryForTheWideSpacedHatch)
{
    open();
    activate();
    fill(GHATCH, -10);

    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_TRUE(operands(hatchIndex).empty());
    EXPECT_GT(operands(polyline).size(), 1);
}

TEST_P(TestCgm, encodesAndReusesAnAlignedGksPatternTable)
{
    open();
    activate();
    Gint indices[]{2, 4, 5, 6};
    Gptbundl pattern{{2, 2}, indices};
    Gpoint size{0.125f, 0.25f};
    Gpoint origin{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(id, 2, 4, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    fill(GPATTERN, 2);
    fill(GPATTERN, 2);

    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> tables = operands(patternTable);
    ASSERT_EQ(1, tables.size());
    EXPECT_EQ(1, operands(patternSize).size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        ASSERT_GE(tables.front().size(), 12);
        EXPECT_EQ(2, word(tables.front(), 0));
        EXPECT_EQ(std::string("\2\4\5\6", 4), tables.front().substr(8));
    }
    else
    {
        EXPECT_EQ((std::vector<int>{2, 2, 2, 0, 2, 4, 5, 6}), integers(tables.front()));
    }
}
TEST_P(TestCgm, writesTheDirectedCellCornersAndPadsOnlyTheInteriorOddRow)
{
    open();
    activate();
    Grect area{{0.75f, 0.25f}, {0.25f, 0.75f}};
    Gidim size{3, 2};
    Gint cells[]{2, 3, 4, 5, 6, 7};

    ASSERT_EQ(GERROR_NONE, gcellarray(&area, &size, cells));
    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> arrays = operands(cellArray);
    ASSERT_EQ(1, arrays.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        ASSERT_EQ(27, arrays.front().size());
        const std::vector<unsigned> expected{24575, 8192, 8192, 24575, 8192, 8192, 3, 2, 8, 1};
        for (std::size_t index = 0; index < expected.size(); ++index)
        {
            EXPECT_EQ(expected[index], word(arrays.front(), index * 2));
        }
        EXPECT_EQ(std::string("\2\3\4\0\5\6\7", 7), arrays.front().substr(20));
    }
    else
    {
        EXPECT_EQ((std::vector<int>{24575, 8192, 8192, 24575, 8192, 8192, 3, 2, 255,
            2, 3, 4, 5, 6, 7}), integers(arrays.front()));
    }
}

TEST_P(TestCgm, skipsStoragePaddingBetweenCellRows)
{
    postscript_test::OutputState captured;
    const std::unique_ptr<gks::Workstation> display = gks::openCgmOutput(
        std::make_unique<postscript_test::ScriptedOutput>(captured), encoding());
    ASSERT_TRUE(display);
    const Gtran transform{{0, 1, 0, 1}, {0, 32767, 0, 32767}};
    const gks::CellArray array{{{0.25f, 0.75f}, {0.75f, 0.25f}}, {2, 2}, 3,
        {1, 2, 99, 3, 4, 99}, std::nullopt};

    display->cellArray(array, transform);
    ASSERT_TRUE(display->close());

    const std::vector<std::string> arrays = operands(cellArray, captured.bytes);
    ASSERT_EQ(1, arrays.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ(std::string("\1\2\3\4", 4), arrays.front().substr(20));
    }
    else
    {
        const std::vector<int> values = integers(arrays.front());
        ASSERT_EQ(13, values.size());
        EXPECT_EQ((std::vector<int>{1, 2, 3, 4}),
            std::vector<int>(values.begin() + 9, values.end()));
    }
}

TEST_P(TestCgm, rendersPartiallyClippedCellsAsColorRuns)
{
    open();
    activate();
    Glimit window{0.2f, 0.8f, 0.2f, 0.8f};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(id, &window));
    Grect area{{0.1f, 0.7f}, {0.5f, 0.3f}};
    Gidim size{3, 1};
    Gint cells[]{2, 2, 2};

    ASSERT_EQ(GERROR_NONE, gcellarray(&area, &size, cells));
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_TRUE(operands(cellArray).empty());
    EXPECT_EQ(1, operands(polygon).size());
}

TEST_P(TestCgm, writesOneElementForACellArrayWithMultipleBinaryPartitions)
{
    open();
    activate();
    Grect area{{0, 1}, {1, 0}};
    Gidim size{32767, 2};
    std::vector<Gint> cells(2 * size.x_dim, 47);
    cells.back() = 80;

    ASSERT_EQ(GERROR_NONE, gcellarray(&area, &size, cells.data()));
    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> arrays = operands(cellArray);
    ASSERT_EQ(1, arrays.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ(20 + 32768 + 32767, arrays.front().size());
        EXPECT_EQ(80, static_cast<unsigned char>(arrays.front().back()));
    }
    else
    {
        const std::vector<int> values = integers(arrays.front());
        ASSERT_EQ(9 + 2 * size.x_dim, values.size());
        EXPECT_EQ(80, values.back());
    }
}
TEST_P(TestCgm, keepsADeferredPictureUncommittedAcrossUpdates)
{
    openWithOutput(scripted);
    activate();
    ASSERT_EQ(GERROR_NONE, gsetdeferst(id, GASTI, GSUPPRESSED));
    const std::string descriptors = scripted.bytes;
    line();

    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPOSTPONE));
    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPOSTPONE));

    EXPECT_EQ(descriptors, scripted.bytes);

    ASSERT_EQ(GERROR_NONE, close());
}

TEST_P(TestCgm, replacesThePendingPictureWhenTheViewportChanges)
{
    open();
    activate();
    line({0, 0}, {1, 1});
    Glimit viewport{100, 1100, 200, 1200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(id, &viewport));

    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPERFORM));
    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    const std::vector<std::string> lines = operands(polyline);
    ASSERT_EQ(1, lines.size());
    EXPECT_EQ(binary ? std::string("\0\x64\0\xc8\x04\x4c\x04\xb0", 8)
        : "100,200 1100,1200", lines.front());
}

TEST_P(TestCgm, preservesACompletedPictureDuringLaterRegeneration)
{
    open();
    activate();
    line({0, 0}, {1, 1});
    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));
    line({1, 0}, {0, 1});
    Glimit viewport{100, 1100, 200, 1200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(id, &viewport));

    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPERFORM));
    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> lines = operands(polyline);
    ASSERT_EQ(2, lines.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ(std::string("\0\0\0\0\x7f\xff\x7f\xff", 8), lines.front());
        EXPECT_EQ(std::string("\x04\x4c\0\xc8\0\x64\x04\xb0", 8), lines.back());
    }
    else
    {
        EXPECT_EQ("0,0 32767,32767", lines.front());
        EXPECT_EQ("1100,200 100,1200", lines.back());
    }
}

TEST_P(TestCgm, realizesAPaletteChangeByRegeneratingThePendingPicture)
{
    open();
    activate();
    ASSERT_EQ(GERROR_NONE, gsetdeferst(id, GASAP, GALLOWED));
    line();
    Gcobundl color{0.25f, 0.50f, 0.75f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(id, 1, &color));
    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<std::string> tables = operands(colorTable);
    ASSERT_EQ(1, tables.size());
    if (GetParam() == GWSTYPE_CGM_BINARY)
    {
        EXPECT_EQ(std::string("\x40\x80\xbf", 3), tables.front().substr(4, 3));
    }
    else
    {
        EXPECT_EQ(0, tables.front().find("0 255 255 255 64 128 191"));
    }
}

TEST_P(TestCgm, removesAnInvisibleSegmentFromThePendingPicture)
{
    open();
    activate();
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    line();
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    ASSERT_EQ(GERROR_NONE, gsetvis(10, GINVISIBLE));
    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPERFORM));
    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_TRUE(operands(polyline).empty());
}

TEST_P(TestCgm, rerendersSegmentsInPriorityOrder)
{
    open();
    activate();
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    line();
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gcreateseg(11));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));
    line();
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    ASSERT_EQ(GERROR_NONE, gsetsegpri(10, 1));
    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPERFORM));
    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\3", 1) : "3",
        binary ? std::string("\2", 1) : "2"}), operands(lineColor));
}

TEST_P(TestCgm, replaysASegmentAtItsNewTransformation)
{
    open();
    activate();
    ASSERT_EQ(GERROR_NONE, gcreateseg(10));
    line({0, 0.25f}, {0.5f, 0.25f});
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const Gfloat matrix[2][3]{{1, 0, 0.25f}, {0, 1, 0.25f}};

    ASSERT_EQ(GERROR_NONE, gsetsegtran(10, matrix));
    ASSERT_EQ(GERROR_NONE, gupdatews(id, GPERFORM));
    ASSERT_EQ(GERROR_NONE, close());

    const bool binary = GetParam() == GWSTYPE_CGM_BINARY;
    EXPECT_EQ((std::vector<std::string>{binary ? std::string("\x20\0\x40\0\x5f\xff\x40\0", 8)
        : "8192,16384 24575,16384"}), operands(polyline));
}
TEST_P(TestCgm, reportsAFlushFailureFromTheNormalUpdateEntryPoint)
{
    openWithOutput(scripted);
    activate();
    ASSERT_EQ(GERROR_NONE, gsetdeferst(id, GASTI, GSUPPRESSED));
    line();
    scripted.failFlush = true;

    const Gint status = gupdatews(id, GPOSTPONE);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);

    close();
}

TEST_P(TestCgm, refusesToAppendAfterAPartialPictureWrite)
{
    openWithOutput(scripted);
    activate();
    line();
    scripted.remaining = 6;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(id, GALWAYS));
    const std::string prefix = scripted.bytes;
    scripted.remaining = 65536;

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(id, GALWAYS));
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, close());

    EXPECT_EQ(prefix, scripted.bytes);
}

TEST_P(TestCgm, reportsAndReleasesTheStreamAfterAFailedEndMetafile)
{
    openWithOutput(scripted);
    scripted.remaining = 0;

    const Gint status = close();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_TRUE(scripted.closed);
}

TEST_P(TestCgm, reportsUnderlyingFileCloseFailure)
{
    openWithOutput(scripted);
    scripted.failClose = true;

    const Gint status = close();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}
TEST_P(TestCgm, omitsAPaletteEntryRestoredBeforeTheNextPrimitive)
{
    open();
    activate();
    line();
    Gcobundl previous{};
    ASSERT_EQ(GERROR_NONE, ginqcolorrep(id, 2, &previous));
    Gcobundl temporary{0.25f, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(id, 2, &temporary));
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(id, 2, &previous));
    line();

    ASSERT_EQ(GERROR_NONE, close());

    EXPECT_EQ(1, operands(colorTable).size());
}

TEST_P(TestCgm, emitsTheMixedMetafileElementsInIsoOrder)
{
    open();
    activate();
    line();
    Gpoint marker{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &marker));
    Gtxfp courier{1, GP_STRING};
    Gpoint label{0.2f, 0.2f};
    Gpoint up{-1, 0};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&courier));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.05f));
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    ASSERT_EQ(GERROR_NONE, gtext(&label, "A'B"));
    fill(GSOLID);
    Grect rect{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim size{3, 2};
    Gint colors[]{1, 2, 3, 4, 5, 6};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rect, &size, colors));
    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));
    line();

    ASSERT_EQ(GERROR_NONE, close());

    const std::vector<Element> catalog{beginMetafile, version, elementList, beginPicture,
        colorMode, vdcExtent, backgroundColor, beginBody, vdcPrecision, colorTable,
        polyline, polymarker, textOrientation, textPrimitive, polygon, cellArray, endPicture, endMetafile};
    const std::vector<std::string_view> expected{"BegMF", "MFVersion", "MFElemList",
        "BegPic", "ColrMode", "VDCExt", "BackColr", "BegPicBody", "VDCIntegerPrec", "ColrTable",
        "Line", "Marker", "CharOri", "Text", "Polygon", "CellArray", "EndPic",
        "BegPic", "ColrMode", "VDCExt", "BackColr", "BegPicBody", "VDCIntegerPrec", "ColrTable",
        "Line", "EndPic", "EndMF"};
    EXPECT_EQ(expected, elementOrder(catalog));
}
} // namespace

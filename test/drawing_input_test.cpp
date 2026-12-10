#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/metafile.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iterator>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace
{
class TestDrawingInput : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        path = std::string(test->test_suite_name()) + "-" + test->name() + ".drawing";
        std::replace(path.begin(), path.end(), '/', '_');
    }

    void TearDown() override
    {
        if (output != 0)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(output));
            EXPECT_EQ(GERROR_NONE, gclosews(output));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);
        std::filesystem::remove(path + ".hpgl");
        std::filesystem::remove(path + ".svg");
        TestGKSOpen::TearDown();
    }

    void save(std::string_view contents) const
    {
        std::ofstream file(path, std::ios::binary);
        file << contents;
        ASSERT_TRUE(file.good());
    }

    Gint open(Gwstype type, const std::string &prefix = {})
    {
        const Gint result = gopenws(wsId, (prefix + path).c_str(), type);
        opened = result == GERROR_NONE;
        return result;
    }

    Gint read(Ggksmit &item, std::string &payload) const
    {
        if (const Gint error = ggetgksm(wsId, &item))
        {
            return error;
        }
        payload.resize(static_cast<std::size_t>(item.length));
        return greadgksm(wsId, item.length, payload.data());
    }

    std::optional<gks::MetafilePrimitive> primitive() const
    {
        Ggksmit item{};
        std::string data;
        if (read(item, data) != GERROR_NONE)
        {
            return std::nullopt;
        }
        return gks::decodeMetafilePrimitive(static_cast<gks::MetafileItem>(item.type), data);
    }

    static constexpr Gint wsId = 42;
    Gint output = 0;
    bool opened = false;
    std::string path;
};

class TestDxfInput : public TestDrawingInput
{
protected:
    void saveDxf(std::string_view records) const
    {
        std::istringstream input{std::string(records)};
        std::ostringstream contents;
        for (std::string record; std::getline(input, record);)
        {
            const std::size_t space = record.find(' ');
            if (space != std::string::npos)
            {
                contents << record.substr(0, space) << '\n' << record.substr(space + 1) << '\n';
            }
        }
        save(contents.str());
    }
};

TEST_F(TestDxfInput, registersAsAStandardMetafileInput)
{
    Gwscat category{};

    const Gint result = ginqwscategory(GWSTYPE_DXF_INPUT, &category);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GMI, category);
}

TEST_F(TestDxfInput, fitsAVisibleLineWithoutChangingItsAspectRatio)
{
    ASSERT_NO_FATAL_FAILURE(saveDxf(R"(0 SECTION
2 ENTITIES
0 LINE
10 100
20 200
11 140
21 220
0 ENDSEC
0 EOF
)"));
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_DXF_INPUT));

    const std::optional<gks::MetafilePrimitive> item = primitive();

    ASSERT_TRUE(item);
    const gks::RetainedPolyline &line = std::get<gks::RetainedPolyline>(item->value);
    ASSERT_EQ(2u, line.points.size());
    EXPECT_FLOAT_EQ(1, line.points.back().x - line.points.front().x);
    EXPECT_FLOAT_EQ(0.5f, line.points.back().y - line.points.front().y);
}

TEST_F(TestDxfInput, reportsUnsupportedVisibleGeometry)
{
    ASSERT_NO_FATAL_FAILURE(saveDxf(R"(0 SECTION
2 ENTITIES
0 SPLINE
0 ENDSEC
0 EOF
)"));
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_DXF_INPUT));
    Ggksmit item{};

    const Gint result = ggetgksm(wsId, &item);

    EXPECT_EQ(GERROR_CANT_INTERPRET_ITEM, result);
}

TEST_F(TestDxfInput, reportsATruncatedDrawing)
{
    save("0\nSECTION\n2\nENTITIES\n0\nLINE\n10\n");
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_DXF_INPUT));
    Ggksmit item{};

    const Gint result = ggetgksm(wsId, &item);

    EXPECT_EQ(GERROR_INVALID_ITEM_CONTENT_DATA, result);
}

TEST_F(TestDxfInput, appliesTheBlockBasePointAndInsertTransform)
{
    ASSERT_NO_FATAL_FAILURE(saveDxf(R"(0 SECTION
2 BLOCKS
0 BLOCK
2 Wing
10 5
20 6
0 LINE
10 5
20 6
11 15
21 6
0 ENDBLK
0 ENDSEC
0 SECTION
2 ENTITIES
0 INSERT
2 WING
10 100
20 100
41 2
50 90
0 LINE
10 100
20 100
11 120
21 100
0 ENDSEC
0 EOF
)"));
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_DXF_INPUT));

    const std::optional<gks::MetafilePrimitive> item = primitive();

    ASSERT_TRUE(item);
    const gks::RetainedPolyline &line = std::get<gks::RetainedPolyline>(item->value);
    EXPECT_NEAR(0, line.points.front().x, 0.000001f);
    EXPECT_NEAR(0, line.points.front().y, 0.000001f);
    EXPECT_NEAR(0, line.points.back().x, 0.000001f);
    EXPECT_NEAR(1, line.points.back().y, 0.000001f);
}

class TestDxfBulge : public TestDxfInput, public testing::WithParamInterface<bool> {};

TEST_P(TestDxfBulge, retainsTheCurvatureOfABulgedSegment)
{
    const std::string header = GetParam()
        ? "0 LWPOLYLINE\n90 2\n10 0\n20 0\n42 1\n10 10\n20 0\n"
        : "0 POLYLINE\n0 VERTEX\n10 0\n20 0\n42 1\n0 VERTEX\n10 10\n20 0\n0 SEQEND\n";
    ASSERT_NO_FATAL_FAILURE(saveDxf("0 SECTION\n2 ENTITIES\n" + header + "0 ENDSEC\n0 EOF\n"));
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_DXF_INPUT));

    const std::optional<gks::MetafilePrimitive> item = primitive();

    ASSERT_TRUE(item);
    const gks::RetainedPolyline &line = std::get<gks::RetainedPolyline>(item->value);
    ASSERT_GT(line.points.size(), 2u);
    const Gpoint middle = line.points[line.points.size() / 2];
    EXPECT_NEAR(0.5f, middle.x, 0.000001f);
    EXPECT_NEAR(0, middle.y, 0.000001f);
}

INSTANTIATE_TEST_SUITE_P(Formats, TestDxfBulge, testing::Bool());

TEST_F(TestDxfInput, resolvesLayerColorAndOmitsHiddenEntities)
{
    ASSERT_NO_FATAL_FAILURE(saveDxf(R"(0 SECTION
2 TABLES
0 TABLE
2 LAYER
0 LAYER
2 Hidden
62 -1
0 LAYER
2 Visible
62 3
0 ENDTAB
0 ENDSEC
0 SECTION
2 ENTITIES
0 SPLINE
8 Hidden
0 LINE
8 Visible
10 0
20 0
11 1
21 1
0 ENDSEC
0 EOF
)"));
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_DXF_INPUT));

    const std::optional<gks::MetafilePrimitive> item = primitive();

    ASSERT_TRUE(item);
    ASSERT_EQ(1u, item->colors.size());
    EXPECT_FLOAT_EQ(0, item->colors.front().red);
    EXPECT_FLOAT_EQ(1, item->colors.front().green);
    EXPECT_FLOAT_EQ(0, item->colors.front().blue);
}

TEST_F(TestDxfInput, preservesDeclaredMillimetersInAPlotterCapture)
{
    ASSERT_NO_FATAL_FAILURE(saveDxf(R"(0 SECTION
2 HEADER
9 $INSUNITS
70 4
0 ENDSEC
0 SECTION
2 ENTITIES
0 LINE
10 0
20 0
11 100
21 50
0 ENDSEC
0 EOF
)"));
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_DXF_INPUT, "scale=1:"));
    const std::string capture = path + ".hpgl";
    ASSERT_EQ(GERROR_NONE, gopenws(43, capture.c_str(), GWSTYPE_HPGL));
    ASSERT_EQ(GERROR_NONE, gactivatews(43));
    output = 43;

    for (int i = 0; i < 2; ++i)
    {
        Ggksmit item{};
        std::string payload;
        ASSERT_EQ(GERROR_NONE, read(item, payload));
        ASSERT_EQ(GERROR_NONE, ginterpret(&item, payload.data()));
    }
    ASSERT_EQ(GERROR_NONE, gdeactivatews(output));
    ASSERT_EQ(GERROR_NONE, gclosews(output));
    output = 0;

    std::ifstream file(capture, std::ios::binary);
    const std::string commands{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    EXPECT_NE(std::string::npos, commands.find("4000,2000")) << commands;
}

TEST_F(TestDrawingInput, registersSvgAsAMetafileInput)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_SVG_INPUT, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GMI, category);
}

TEST_F(TestDrawingInput, mapsSvgCurvesThroughGroupAndElementTransforms)
{
    save(R"svg(<svg width="200" height="100" viewBox="0 0 100 50">
      <g transform="translate(10 5)">
        <path transform="scale(2)" d="M0 0 Q10 10 20 0 T40 0"
              style="fill:none;stroke:#f00;stroke-width:2"/>
      </g>
    </svg>)svg");
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_SVG_INPUT));

    const std::optional<gks::MetafilePrimitive> item = primitive();

    ASSERT_TRUE(item);
    const gks::RetainedPolyline &line = std::get<gks::RetainedPolyline>(item->value);
    ASSERT_GT(line.points.size(), 3u);
    EXPECT_NEAR(0.1f, line.points.front().x, 0.000001f);
    EXPECT_NEAR(0.45f, line.points.front().y, 0.000001f);
    EXPECT_NEAR(0.9f, line.points.back().x, 0.000001f);
    EXPECT_NEAR(0.45f, line.points.back().y, 0.000001f);
}

TEST_F(TestDrawingInput, honorsSvgViewBoxAlignmentWhenAspectRatiosDiffer)
{
    save(R"svg(<svg width="200" height="100" viewBox="0 0 100 100"
             preserveAspectRatio="xMaxYMid meet">
      <line x2="100" y2="100" stroke="SteelBlue"/>
    </svg>)svg");
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_SVG_INPUT));

    const std::optional<gks::MetafilePrimitive> item = primitive();

    ASSERT_TRUE(item);
    const gks::RetainedPolyline &line = std::get<gks::RetainedPolyline>(item->value);
    EXPECT_FLOAT_EQ(0.5f, line.points.front().x);
    EXPECT_FLOAT_EQ(1.0f, line.points.back().x);
    EXPECT_FLOAT_EQ(0.5f, line.points.front().y);
    EXPECT_FLOAT_EQ(0.0f, line.points.back().y);
}

TEST_F(TestDrawingInput, retainsCurvatureOfSvgEllipticalArcs)
{
    save(R"svg(<svg viewBox="0 0 100 50">
      <path d="M10 25 A15 10 0 0 1 40 25" fill="none" stroke="black"/>
    </svg>)svg");
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_SVG_INPUT));

    const std::optional<gks::MetafilePrimitive> item = primitive();

    ASSERT_TRUE(item);
    const gks::RetainedPolyline &line = std::get<gks::RetainedPolyline>(item->value);
    ASSERT_GT(line.points.size(), 3u);
    const Gpoint middle = line.points[line.points.size() / 2];
    EXPECT_NEAR(0.25f, middle.x, 0.01f);
    EXPECT_NEAR(0.35f, middle.y, 0.001f);
}

TEST_F(TestDrawingInput, mapsRectangularSvgClipPathsToNormalizedCoordinates)
{
    save(R"svg(<svg viewBox="0 0 100 50">
      <defs><clipPath id="clip"><rect x="10" y="5" width="40" height="30"/></clipPath></defs>
      <g clip-path="url(#clip)"><line x2="100" y2="50" stroke="blue"/></g>
    </svg>)svg");
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_SVG_INPUT));

    const std::optional<gks::MetafilePrimitive> item = primitive();

    ASSERT_TRUE(item);
    const gks::RetainedPolyline &line = std::get<gks::RetainedPolyline>(item->value);
    ASSERT_TRUE(line.clip);
    EXPECT_NEAR(0.1f, line.clip->xmin, 0.000001f);
    EXPECT_NEAR(0.5f, line.clip->xmax, 0.000001f);
    EXPECT_NEAR(0.15f, line.clip->ymin, 0.000001f);
    EXPECT_NEAR(0.45f, line.clip->ymax, 0.000001f);
}

class TestSvgFillRule : public TestDrawingInput, public testing::WithParamInterface<bool> {};

TEST_P(TestSvgFillRule, tessellatesCompoundContoursWithTheirDeclaredFillRule)
{
    save(std::string(R"(<svg viewBox="0 0 100 100"><path fill-rule=")")
        + (GetParam() ? "evenodd" : "nonzero")
        + R"(" d="M0 0H100V100H0Z M25 25H75V75H25Z"/></svg>)");
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_SVG_INPUT));
    Gfloat area = 0;
    Ggksmit item{};
    std::string data;

    ASSERT_EQ(GERROR_NONE, read(item, data));
    while (item.type != static_cast<Gint>(gks::MetafileItem::End))
    {
        const auto primitive = gks::decodeMetafilePrimitive(static_cast<gks::MetafileItem>(item.type), data);
        ASSERT_TRUE(primitive);
        const std::vector<Gpoint> &points = std::get<gks::FillArea>(primitive->value).points;
        ASSERT_EQ(3u, points.size());
        area += std::abs((points[1].x - points[0].x) * (points[2].y - points[0].y)
            - (points[2].x - points[0].x) * (points[1].y - points[0].y)) / 2;
        ASSERT_EQ(GERROR_NONE, read(item, data));
    }

    EXPECT_NEAR(GetParam() ? 0.75f : 1.0f, area, 0.000001f);
}

INSTANTIATE_TEST_SUITE_P(Rules, TestSvgFillRule, testing::Bool());

TEST_F(TestDrawingInput, reportsMalformedSvg)
{
    save("<svg><rect/></sv>");
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_SVG_INPUT));
    Ggksmit item{};

    const Gint status = ggetgksm(wsId, &item);

    EXPECT_EQ(GERROR_INVALID_ITEM_CONTENT_DATA, status);
}

TEST_F(TestDrawingInput, reportsUnsupportedVisibleSvgFeatures)
{
    save(R"svg(<svg><rect width="10" height="10" fill="url(#gradient)"/></svg>)svg");
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_SVG_INPUT));
    Ggksmit item{};

    const Gint status = ggetgksm(wsId, &item);

    EXPECT_EQ(GERROR_CANT_INTERPRET_ITEM, status);
}

TEST_F(TestDrawingInput, replaysSupportedGeometryFromOurSvgWriter)
{
    ASSERT_EQ(GERROR_NONE, gopenws(43, path.c_str(), GWSTYPE_SVG));
    ASSERT_EQ(GERROR_NONE, gactivatews(43));
    output = 43;
    Gpoint line[]{{0.2f, 0.2f}, {0.8f, 0.7f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(output));
    ASSERT_EQ(GERROR_NONE, gclosews(output));
    output = 0;
    ASSERT_EQ(GERROR_NONE, open(GWSTYPE_SVG_INPUT));
    ASSERT_EQ(GERROR_NONE, gopenws(43, (path + ".svg").c_str(), GWSTYPE_SVG));
    ASSERT_EQ(GERROR_NONE, gactivatews(43));
    output = 43;
    Ggksmit item{};
    std::string data;

    ASSERT_EQ(GERROR_NONE, read(item, data));
    while (item.type != static_cast<Gint>(gks::MetafileItem::End))
    {
        ASSERT_EQ(GERROR_NONE, ginterpret(&item, data.data()));
        ASSERT_EQ(GERROR_NONE, read(item, data));
    }
    ASSERT_EQ(GERROR_NONE, gdeactivatews(output));
    ASSERT_EQ(GERROR_NONE, gclosews(output));
    output = 0;

    std::ifstream file(path + ".svg", std::ios::binary);
    const std::string contents{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    EXPECT_NE(std::string::npos, contents.find("M100 400 L400 150")) << contents;
}
}

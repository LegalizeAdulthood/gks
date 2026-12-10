#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/metafile.h>

#include <TestGKSOpen.h>

#include <algorithm>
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
}

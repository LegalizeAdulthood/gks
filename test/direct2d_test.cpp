#include <gks/direct2d_workstation.h>
#include <gks/gdp.h>

#include <TestGKSOpen.h>

namespace
{
TEST(TestDirect2dTargets, initializesAnOffscreenBitmap)
{
    const std::unique_ptr<gks::Workstation> target = gks::openDirect2d("wic:80x48");

    ASSERT_TRUE(target);
    const std::optional<Gipoint> size = target->rasterSize();
    ASSERT_TRUE(size);
    EXPECT_EQ(80, size->x);
    EXPECT_EQ(48, size->y);
    EXPECT_EQ(0u, gks::direct2dPixelForTest(*target, 20, 10));
}

TEST(TestDirect2dTargets, rejectsInvalidBitmapDimensions)
{
    const std::unique_ptr<gks::Workstation> target = gks::openDirect2d("wic:80x0");

    EXPECT_FALSE(target);
}

struct WindowCreation
{
    HWND handle = nullptr;
    bool allowSoftware;

    static HRESULT withGate(HWND window, D2D1_RENDER_TARGET_TYPE type, void *context)
    {
        WindowCreation &attempt = *static_cast<WindowCreation *>(context);
        attempt.handle = window;
        return type == D2D1_RENDER_TARGET_TYPE_SOFTWARE && attempt.allowSoftware ? S_OK : E_FAIL;
    }
};

TEST(TestDirect2dTargets, fallsBackToSoftwareWhenHardwareCreationFails)
{
    WindowCreation attempt{nullptr, true};

    const std::unique_ptr<gks::Workstation> target = gks::openDirect2dWithGateForTest(nullptr,
        WindowCreation::withGate, &attempt);

    ASSERT_TRUE(target);
    EXPECT_TRUE(IsWindow(attempt.handle));
}

TEST(TestDirect2dTargets, releasesTheWindowOnTargetCreationFailure)
{
    WindowCreation attempt{nullptr, false};

    const std::unique_ptr<gks::Workstation> target = gks::openDirect2dWithGateForTest(nullptr,
        WindowCreation::withGate, &attempt);

    EXPECT_FALSE(target);
    ASSERT_NE(nullptr, attempt.handle);
    EXPECT_FALSE(IsWindow(attempt.handle));
}

class TestDirect2dDrawing : public testing::Test
{
protected:
    void SetUp() override
    {
        target = gks::openDirect2d("wic:64x64");
        ASSERT_TRUE(target);
    }

    std::optional<std::uint32_t> pixel(Gint x, Gint y) const
    {
        return gks::direct2dPixelForTest(*target, x, y);
    }

    std::unique_ptr<gks::Workstation> target;
    const Gtran identity{{0, 63, 0, 63}, {0, 63, 0, 63}};
};

TEST_F(TestDirect2dDrawing, antialiasesADiagonal)
{
    const std::vector<Gpoint> line{{8, 10}, {54, 48}};

    target->polyline(line, identity, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(target->update());

    bool partial = false;
    for (Gint y = 19; y < 48 && !partial; ++y)
    {
        for (Gint x = 12; x < 53 && !partial; ++x)
        {
            const std::optional<std::uint32_t> color = pixel(x, y);
            ASSERT_TRUE(color);
            partial = *color > 0 && *color < 0x00ffffffu;
        }
    }
    EXPECT_TRUE(partial);
}

TEST_F(TestDirect2dDrawing, realizesTheStrokeWidth)
{
    const std::vector<Gpoint> line{{8, 32}, {55, 32}};

    target->polyline(line, identity, GLN_SOLID, 1, 7, nullptr);
    ASSERT_TRUE(target->update());

    EXPECT_EQ(0x00ffffffu, pixel(32, 28));
    EXPECT_EQ(0x00ffffffu, pixel(32, 34));
    EXPECT_EQ(0u, pixel(32, 35));
}

TEST_F(TestDirect2dDrawing, realizesDashedStrokes)
{
    const std::vector<Gpoint> line{{8, 32}, {55, 32}};

    target->polyline(line, identity, GLN_DASHED, 1, 1, nullptr);
    ASSERT_TRUE(target->update());

    EXPECT_EQ(0x00ffffffu, pixel(12, 31));
    EXPECT_EQ(0u, pixel(18, 31));
    EXPECT_EQ(0x00ffffffu, pixel(23, 31));
}

TEST_F(TestDirect2dDrawing, clipsInTheMappedViewport)
{
    const Gtran transform{{0, 1, 0, 1}, {10, 50, 10, 50}};
    const Glimit clip{0.25f, 0.75f, 0, 1};
    const std::vector<Gpoint> line{{0, 0.5f}, {1, 0.5f}};

    target->polyline(line, transform, GLN_SOLID, 1, 1, &clip);
    ASSERT_TRUE(target->update());

    EXPECT_EQ(0x00ffffffu, pixel(30, 33));
    EXPECT_EQ(0u, pixel(15, 33));
    EXPECT_EQ(0u, pixel(45, 33));
}

TEST_F(TestDirect2dDrawing, drawsAPlusWithTheSharedMarkerGeometry)
{
    const Gpoint center{25, 30};

    const bool drawn = target->drawMarker(center, identity, nullptr, GMK_PLUS, 1, 1, 6);
    ASSERT_TRUE(target->update());

    ASSERT_TRUE(drawn);
    EXPECT_EQ(0x00ffffffu, pixel(29, 33));
    EXPECT_EQ(0x00ffffffu, pixel(25, 37));
    EXPECT_EQ(0u, pixel(29, 37));
}

TEST_F(TestDirect2dDrawing, drawsTheSelectedNativeArcSweep)
{
    const Gpoint points[]{{45, 30}, {30, 45}, {15, 30}};
    const std::optional<gks::GdpPath> arc = gks::circularGdp(GGDP_ARC, points);
    ASSERT_TRUE(arc);

    const bool drawn = target->drawGdp(*arc, identity, {GLN_SOLID, 1, 3}, nullptr);
    ASSERT_TRUE(target->update());

    ASSERT_TRUE(drawn);
    EXPECT_EQ(0x00ffffffu, pixel(30, 18));
    EXPECT_EQ(0u, pixel(30, 48));
}

TEST_F(TestDirect2dDrawing, drawsNativeInterpolatingCubics)
{
    const Gpoint points[]{{10, 20}, {28, 45}, {52, 20}};
    const std::optional<gks::GdpPath> curve = gks::interpolatingGdp(GGDP_OPEN_CURVE, 3, points);
    ASSERT_TRUE(curve);

    const bool drawn = target->drawGdp(*curve, identity, {GLN_SOLID, 1, 3}, nullptr);
    ASSERT_TRUE(target->update());

    ASSERT_TRUE(drawn);
    EXPECT_EQ(0x00ffffffu, pixel(28, 18));
}

class TestDirect2dFill : public TestDirect2dDrawing,
    public testing::WithParamInterface<Gflinter>
{
};

TEST_P(TestDirect2dFill, realizesTheSelectedInterior)
{
    const Gflinter interior = GetParam();
    constexpr Gfloat low = 8.0f / 252;
    constexpr Gfloat high = 48.0f / 252;
    const Gtran transform{{0, 0.25f, 0, 0.25f}, {0, 63, 0, 63}};
    const gks::FillArea area{{{low, low}, {high, low}, {high, high}, {low, high}},
        std::nullopt, interior, interior == GHATCH ? -7 : 1, 1,
        {low, 0}, {0, low}, {0, 0}, nullptr, nullptr};

    target->fillArea(area, transform);
    ASSERT_TRUE(target->update());

    int marked = 0;
    for (Gint y = 18; y < 52; ++y)
    {
        for (Gint x = 12; x < 46; ++x)
        {
            const std::optional<std::uint32_t> color = pixel(x, y);
            ASSERT_TRUE(color);
            marked += *color > 0x00808080u;
        }
    }
    switch (interior)
    {
    case GHOLLOW:
        EXPECT_EQ(0, marked);
        EXPECT_EQ(0x00ffffffu, pixel(8, 30));
        break;
    case GSOLID:
        EXPECT_EQ(34 * 34, marked);
        break;
    default:
        EXPECT_GT(marked, 0);
        EXPECT_LT(marked, 34 * 34);
        break;
    }
}

INSTANTIATE_TEST_SUITE_P(Interiors, TestDirect2dFill,
    testing::Values(GHOLLOW, GSOLID, GHATCH, GPATTERN));
}

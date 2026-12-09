#include <gks/direct2d_workstation.h>
#include <gks/gdp.h>
#include <gks/stroke_text.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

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

gks::Text directWriteText(std::string text)
{
    return {{12, 22}, {12, 0}, {0, 12}, std::move(text), std::nullopt,
        {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
}

TEST_F(TestDirect2dDrawing, keepsNativeTextInsideItsMeasuredExtent)
{
    const gks::Text text = directWriteText("GKS ");
    Gextent extent{};

    const bool measured = target->textExtent(text, identity, extent);
    target->drawText(text, identity);
    ASSERT_TRUE(target->update());

    ASSERT_TRUE(measured);
    EXPECT_GT(extent.concat.x, text.anchor.x + 20);
    EXPECT_NE(gks::strokeTextExtent(text).concat.x, extent.concat.x);
    bool marked = false;
    for (Gint y = 0; y < 64; ++y)
    {
        for (Gint x = 0; x < 64; ++x)
        {
            const std::optional<std::uint32_t> color = pixel(x, y);
            ASSERT_TRUE(color);
            if (*color != 0u)
            {
                marked = true;
                EXPECT_GE(x, std::floor(extent.corner_1.x));
                EXPECT_LE(x, std::ceil(extent.corner_2.x));
                EXPECT_GE(63 - y, std::floor(extent.corner_1.y));
                EXPECT_LE(63 - y, std::ceil(extent.corner_4.y));
            }
        }
    }
    EXPECT_TRUE(marked);
}

TEST_F(TestDirect2dDrawing, measuresUnsupportedTextWithStrokeMetrics)
{
    gks::Text text = directWriteText("GKS");
    text.expansion = 1.5f;
    Gextent extent{};

    const bool measured = target->textExtent(text, identity, extent);

    ASSERT_TRUE(measured);
    const Gextent expected = gks::strokeTextExtent(text, gks::usesGliFilledFont(text));
    EXPECT_FLOAT_EQ(expected.concat.x, extent.concat.x);
    EXPECT_FLOAT_EQ(expected.corner_4.y, extent.corner_4.y);
}

class TestDirect2dGks : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;

    void TearDown() override
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }

        TestGKSOpen::TearDown();
    }

    Gint open(const Gconn *connection)
    {
        const Gint status = gopenws(wsId, connection, GWSTYPE_DIRECT2D);
        opened = status == GERROR_NONE;
        return status;
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    bool active = false;
    bool opened = false;
};

class TestDirect2dNativeDrawing : public TestDirect2dGks
{
protected:
    Gint draw(Gdirect2ddrawhandler callback, void *context = nullptr)
    {
        const Gdirect2ddrawing request{callback, context};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_DIRECT2D_DRAW, &input, 0, nullptr, nullptr);
    }
};

TEST_F(TestDirect2dNativeDrawing, drawsOnTheBorrowedTarget)
{
    ASSERT_EQ(GERROR_NONE, open("wic:65x65"));
    const Gpixelread request{{32, 32}, {1, 1}, GPIXEL_RGB};
    Gescin input{};
    input.workstation = {wsId, &request, sizeof(request)};
    Gint pixel = -1;
    Gescout output{};
    output.extension = &pixel;

    ASSERT_EQ(GERROR_NONE, draw([](ID2D1RenderTarget *target, void *context) {
        EXPECT_EQ(nullptr, context);
        target->Clear(D2D1::ColorF(1.0f, 0.0f, 0.0f));
    }));

    ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_READ_PIXELS, &input, sizeof(pixel), &output, nullptr));
    EXPECT_EQ(0xff0000, pixel);
}

TEST_F(TestDirect2dNativeDrawing, restoresTheTargetsTransformAfterTheCallback)
{
    ASSERT_EQ(GERROR_NONE, open("wic:65x65"));
    D2D1_MATRIX_3X2_F transform{};

    ASSERT_EQ(GERROR_NONE, draw([](ID2D1RenderTarget *target, void *context) {
        EXPECT_EQ(nullptr, context);
        target->SetTransform(D2D1::Matrix3x2F::Translation(10, 20));
    }));
    ASSERT_EQ(GERROR_NONE, draw([](ID2D1RenderTarget *target, void *context) {
        target->GetTransform(static_cast<D2D1_MATRIX_3X2_F *>(context));
    }, &transform));

    EXPECT_FLOAT_EQ(0, transform._31);
    EXPECT_FLOAT_EQ(0, transform._32);
}

TEST_F(TestDirect2dNativeDrawing, rejectsAnAbsentCallback)
{
    ASSERT_EQ(GERROR_NONE, open("wic:65x65"));

    const Gint status = draw(nullptr);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

TEST_F(TestDirect2dDrawing, mapsAndClipsIndexedCells)
{
    const Gtran transform{{0, 1, 0, 1}, {10, 50, 10, 50}};
    const gks::CellArray array{{{0, 1}, {1, 0}}, {2, 2}, 2, {2, 3, 4, 1},
        Glimit{0.25f, 1.0f, 0.0f, 1.0f}};

    target->cellArray(array, transform);
    ASSERT_TRUE(target->update());

    EXPECT_EQ(0u, pixel(15, 23));
    EXPECT_EQ(0x00ff0000u, pixel(25, 23));
    EXPECT_EQ(0x0000ff00u, pixel(35, 23));
    EXPECT_EQ(0x000000ffu, pixel(25, 43));
    EXPECT_EQ(0x00ffffffu, pixel(35, 43));
}

TEST_F(TestDirect2dGks, readsIndexedPixelsInTopDownOrder)
{
    ASSERT_EQ(GERROR_NONE, open("wic:65x65"));
    activate();
    Grect rectangle{{0, 1}, {1, 0}};
    Gidim dimensions{1, 2};
    Gint colors[]{2, 4};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    Gint indices[3]{};
    const Gpoint origin{0.5f, 34.0f / 64};
    const Gipoint extent{1, 3};
    Gpxarray result{GABSENT, indices};

    const Gint status = ginqpixelarray(wsId, &origin, &extent, 3, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{2, 2, 4}), (std::vector<Gint>{indices, indices + 3}));
}

TEST_F(TestDirect2dGks, readsPendingNativeRgbPixels)
{
    ASSERT_EQ(GERROR_NONE, open("wic:65x65"));
    activate();
    Grect rectangle{{0, 1}, {1, 0}};
    Gidim dimensions{1, 2};
    Gint colors[]{2, 4};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    const Gpixelread request{{32, 34}, {1, 3}, GPIXEL_RGB};
    Gescin input{};
    input.workstation = {wsId, &request, sizeof(request)};
    std::vector<Gint> pixels(3, -1);
    Gescout output{};
    output.extension = pixels.data();

    const Gint status = gescape(GESC_DISPLAY_READ_PIXELS, &input, 3 * sizeof(Gint), &output, nullptr);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{0xff0000, 0xff0000, 0x0000ff}), pixels);
}

TEST_F(TestDirect2dGks, readsPendingRgbPixelsFromTheWindowBackingTarget)
{
    ASSERT_EQ(GERROR_NONE, open(nullptr));
    activate();
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Grect rectangle{{0, 1}, {1, 0}};
    Gidim dimensions{1, 2};
    Gint colors[]{2, 4};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    const Gpixelread request{{32, 34}, {1, 3}, GPIXEL_RGB};
    Gescin input{};
    input.workstation = {wsId, &request, sizeof(request)};
    std::vector<Gint> pixels(3, -1);
    Gescout output{};
    output.extension = pixels.data();

    const Gint status = gescape(GESC_DISPLAY_READ_PIXELS, &input, 3 * sizeof(Gint), &output, nullptr);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{0xff0000, 0xff0000, 0x0000ff}), pixels);
}

TEST_F(TestDirect2dGks, flagsPixelsOutsideTheSoftwareRaster)
{
    ASSERT_EQ(GERROR_NONE, open("wic:64x64"));
    Gint indices[2]{};
    const Gpoint origin{-1.0f / 63, 0.5f};
    const Gipoint extent{2, 1};
    Gpxarray result{GABSENT, indices};

    const Gint status = ginqpixelarray(wsId, &origin, &extent, 2, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GPRESENT, result.covalid);
    EXPECT_EQ(-1, indices[0]);
    EXPECT_EQ(0, indices[1]);
}

TEST_F(TestDirect2dGks, reportsUnavailableReadbackForAWindow)
{
    ASSERT_EQ(GERROR_NONE, open(nullptr));
    const Gpoint origin{0.5f, 0.5f};
    Gint color = -1;

    const Gint status = ginqpixel(wsId, &origin, &color);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, status);
}

class TestDirect2dRecovery : public TestDirect2dGks
{
protected:
    void openTracked(const Gconn *connection)
    {
        gks::setWorkstationFactoryForTest([&](const Gconn *address)
        {
            std::unique_ptr<gks::Workstation> owner = gks::openDirect2dWithGateForTest(address,
                [](HWND handle, D2D1_RENDER_TARGET_TYPE type, void *context)
                {
                    *static_cast<HWND *>(context) = handle;
                    return type == D2D1_RENDER_TARGET_TYPE_SOFTWARE ? S_OK : E_FAIL;
                }, &window);
            backing = owner.get();
            return owner;
        });
        const Gint status = open(connection);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        activate();
    }

    HWND window = nullptr;
    gks::Workstation *backing = nullptr;
};

TEST_F(TestDirect2dRecovery, replaysRetainedOutputAfterRepeatedTargetLoss)
{
    openTracked("wic:65x65");
    ASSERT_TRUE(backing);
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));
    Gpoint line[]{{0.1f, 0.5f}, {0.9f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    const Gpoint center{0.5f, 0.5f};

    for (int loss = 0; loss < 2; ++loss)
    {
        gks::loseDirect2dTargetForTest(*backing);
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    Gint color = -1;
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &center, &color));
    EXPECT_EQ(3, color);
}

TEST_F(TestDirect2dRecovery, publishesTheResizedRasterAfterRegeneration)
{
    openTracked(nullptr);
    ASSERT_NE(nullptr, window);
    RECT client{};
    ASSERT_TRUE(GetClientRect(window, &client));
    RECT bounds{};
    ASSERT_TRUE(GetWindowRect(window, &bounds));

    ASSERT_TRUE(SetWindowPos(window, nullptr, 0, 0, bounds.right - bounds.left + 12,
        bounds.bottom - bounds.top + 18, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::optional<Gipoint> raster = backing->rasterSize();
    ASSERT_TRUE(raster);
    EXPECT_EQ(client.right + 12, raster->x);
    EXPECT_EQ(client.bottom + 18, raster->y);
}

TEST_F(TestDirect2dRecovery, matchesGksmReplayAfterTargetLoss)
{
    constexpr Gint recorder = 2;
    constexpr Gint playback = 3;
    constexpr Gint replayed = 19;
    constexpr char path[] = "direct2d-recovery.gksm";
    struct RemoveCapture
    {
        const char *path;
        ~RemoveCapture() { std::filesystem::remove(path); }
    } cleanup{path};
    openTracked("wic:65x65");
    ASSERT_EQ(GERROR_NONE, gopenws(recorder, path, GWSTYPE_GKSM_OUTPUT));
    ASSERT_EQ(GERROR_NONE, gactivatews(recorder));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
    Gpoint line[]{{0.1f, 0.5f}, {0.9f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(recorder));
    ASSERT_EQ(GERROR_NONE, gclosews(recorder));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    active = false;
    ASSERT_EQ(GERROR_NONE, gopenws(playback, path, GWSTYPE_GKSM_INPUT));
    ASSERT_EQ(GERROR_NONE, gopenws(replayed, "wic:65x65", GWSTYPE_DIRECT2D));
    ASSERT_EQ(GERROR_NONE, gactivatews(replayed));

    Ggksmit item{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(playback, &item));
    while (item.type != 0)
    {
        std::vector<Gchar> record(item.length);
        ASSERT_EQ(GERROR_NONE, greadgksm(playback, item.length, record.data()));
        ASSERT_EQ(GERROR_NONE, ginterpret(&item, record.data()));
        ASSERT_EQ(GERROR_NONE, ggetgksm(playback, &item));
    }
    gks::loseDirect2dTargetForTest(*backing);
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const Gpoint origin{8.0f / 64, 34.0f / 64};
    const Gipoint extent{48, 5};
    std::vector<Gint> first(extent.x * extent.y, -1);
    std::vector<Gint> second(first.size(), -1);
    Gpxarray picture{GABSENT, first.data()};
    Gpxarray played{GABSENT, second.data()};
    ASSERT_EQ(GERROR_NONE, ginqpixelarray(wsId, &origin, &extent, first.size(), &picture));
    ASSERT_EQ(GERROR_NONE, ginqpixelarray(replayed, &origin, &extent, second.size(), &played));
    EXPECT_EQ(4, first[extent.x * 2 + 10]);
    EXPECT_EQ(first, second);

    EXPECT_EQ(GERROR_NONE, gdeactivatews(replayed));
    EXPECT_EQ(GERROR_NONE, gclosews(replayed));
    EXPECT_EQ(GERROR_NONE, gclosews(playback));
}

class TestDirect2dInput : public TestDirect2dRecovery
{
protected:
    void SetUp() override
    {
        TestDirect2dRecovery::SetUp();
        openTracked(nullptr);
        ASSERT_NE(nullptr, window);
    }

    void click(int x = 100, int y = 100)
    {
        ASSERT_TRUE(PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)));
    }

    void key(char value)
    {
        ASSERT_TRUE(PostMessageW(window, WM_CHAR, static_cast<WPARAM>(value), 0));
    }

    void enter()
    {
        ASSERT_TRUE(PostMessageW(window, WM_KEYDOWN, VK_RETURN, 0));
    }

    void detectableLine()
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(1));
        Gpoint line[]{{0.1f, 0.5f}, {0.9f, 0.5f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
    }

    void clickLine()
    {
        RECT client{};
        ASSERT_TRUE(GetClientRect(window, &client));
        click(client.bottom / 2, client.bottom - 1 - (client.bottom - 1) / 2);
    }
};

TEST_F(TestDirect2dInput, requestsLocatorFromTheWindow)
{
    click();
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOK, result.status);
}

TEST_F(TestDirect2dInput, requestsStrokeFromTheWindow)
{
    click();
    Gpoint path[2]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, path, 2, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1u, result.count);
}

TEST_F(TestDirect2dInput, requestsValuatorFromTheWindow)
{
    click();
    Gqval result{};

    const Gint status = greqval(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_GT(result.value, 0.0f);
}

TEST_F(TestDirect2dInput, requestsChoiceFromTheWindow)
{
    key('3');
    enter();
    Gchoice result{};

    const Gint status = greqchoice(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(3, result.choice);
}

TEST_F(TestDirect2dInput, requestsStringFromTheWindow)
{
    key('a');
    enter();
    Gchar text[8]{};
    Gistat result = GNONE;

    const Gint status = greqstring(wsId, 1, text, sizeof(text), &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result);
    EXPECT_STREQ("a", text);
}

TEST_F(TestDirect2dInput, requestsPickFromTheWindow)
{
    detectableLine();
    clickLine();
    Gqpick result{};

    const Gint status = greqpick(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(1, result.pick.segment);
}

TEST_F(TestDirect2dInput, cancelsARequestOnEscape)
{
    ASSERT_TRUE(PostMessageW(window, WM_KEYDOWN, VK_ESCAPE, 0));
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNONE, result.status);
}

TEST_F(TestDirect2dInput, samplesLocatorInTheResizedViewport)
{
    RECT bounds{};
    ASSERT_TRUE(GetWindowRect(window, &bounds));
    ASSERT_TRUE(SetWindowPos(window, nullptr, 0, 0, bounds.right - bounds.left + 14,
        bounds.bottom - bounds.top + 30, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    RECT client{};
    ASSERT_TRUE(GetClientRect(window, &client));
    const int extent = std::min(client.right, client.bottom) - 1;
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    ASSERT_TRUE(PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(100, client.bottom - 101)));
    Gloc result{};

    const Gint status = gsampleloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NEAR(100.0 / extent, result.position.x, 0.001);
    EXPECT_NEAR(100.0 / extent, result.position.y, 0.001);
}

TEST_F(TestDirect2dInput, samplesStrokePointsFromTheWindow)
{
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, GSAMPLE, GNOECHO));
    click();
    Gpoint path[2]{};
    Gqstroke result{};

    const Gint status = gsamplestroke(wsId, 1, path, 2, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1u, result.count);
}

TEST_F(TestDirect2dInput, samplesValuatorFromTheWindow)
{
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GSAMPLE, GNOECHO));
    click();
    Gfloat result = 0;

    const Gint status = gsampleval(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_GT(result, 0.0f);
}

TEST_F(TestDirect2dInput, samplesChoiceFromTheWindow)
{
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GSAMPLE, GNOECHO));
    key('3');
    Gchoice result{};

    const Gint status = gsamplechoice(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(3, result.choice);
}

TEST_F(TestDirect2dInput, samplesStringFromTheWindow)
{
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GSAMPLE, GNOECHO));
    key('a');
    Gchar text[8]{};

    const Gint status = gsamplestring(wsId, 1, text, sizeof(text));

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_STREQ("a", text);
}

TEST_F(TestDirect2dInput, samplesPickFromTheWindow)
{
    detectableLine();
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GSAMPLE, GNOECHO));
    clickLine();
    Gqpick result{};

    const Gint status = gsamplepick(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(1, result.pick.segment);
}

TEST_F(TestDirect2dInput, dispatchesOneTriggerToAllSixEventDevices)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetstrokemode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetvalmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetchoicemode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GEVENT, GNOECHO));
    click();
    std::vector<Giclass> classes;

    for (int index = 0; index < 6; ++index)
    {
        Gevent event{};
        ASSERT_EQ(GERROR_NONE, gawaitevent(0.0f, &event));
        classes.push_back(event.inputClass);
    }

    std::sort(classes.begin(), classes.end());
    EXPECT_EQ((std::vector<Giclass>{GLOCATOR, GISTROKE, GVALUATOR, GCHOICE, GPICK, GISTRING}),
        classes);
}

TEST_F(TestDirect2dInput, exposesItsBorrowedWindowHandle)
{
    Gescin input{};
    input.workstation = {wsId, nullptr, 0};
    Gwin32window native{};
    Gescout output{};
    output.extension = &native;
    Gint written = 0;

    const Gint status = gescape(GESC_WIN32_INQUIRE_WINDOW, &input, sizeof(native), &output, &written);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(window, native.window);
    EXPECT_EQ(sizeof(native), written);
}

TEST_F(TestDirect2dInput, scalesLocatorMessagesToTheLogicalDisplay)
{
    const Gdisplayextent extent{100, 100};
    Gescin input{};
    input.workstation = {wsId, &extent, sizeof(extent)};
    ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_SET_LOGICAL_EXTENT, &input, 0, nullptr, nullptr));
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    RECT bounds{};
    ASSERT_TRUE(GetClientRect(window, &bounds));
    ASSERT_TRUE(PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(120, bounds.bottom - 121)));
    Gloc position{};

    const Gint status = gsampleloc(wsId, 1, &position);

    ASSERT_EQ(GERROR_NONE, status);
    const double expected = 120.0 / (std::min(bounds.right, bounds.bottom) - 1);
    EXPECT_NEAR(expected, position.position.x, 0.001);
    EXPECT_NEAR(expected, position.position.y, 0.001);
}

TEST_F(TestDirect2dInput, notifiesAfterReplayingThePicture)
{
    Gredrawreason reason = -1;
    const Gdisplayredraw handler{
        [](Gint station, Gredrawreason reported, void *context)
        {
            EXPECT_EQ(wsId, station);
            *static_cast<Gredrawreason *>(context) = reported;
        },
        &reason};
    Gescin input{};
    input.workstation = {wsId, &handler, sizeof(handler)};
    ASSERT_EQ(GERROR_NONE, gescape(GESC_WIN32_NOTIFY_REDRAW, &input, 0, nullptr, nullptr));
    gks::loseDirect2dTargetForTest(*backing);

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GREDRAW_REGENERATION, reason);
}

#ifdef GKS_WIN32
TEST_F(TestDirect2dInput, rejectsGdiDrawingThroughTheDirect2dWorkstation)
{
    bool called = false;
    const Gwin32drawing brush{
        [](HDC device, void *context)
        {
            EXPECT_NE(nullptr, device);
            *static_cast<bool *>(context) = true;
        },
        &called};
    Gescin input{};
    input.workstation = {wsId, &brush, sizeof(brush)};

    const Gint status = gescape(GESC_WIN32_DRAW, &input, 0, nullptr, nullptr);

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);
    EXPECT_FALSE(called);
}
#endif

TEST_F(TestDirect2dGks, rejectsTheWindowInquiryForWic)
{
    ASSERT_EQ(GERROR_NONE, open("wic:64x64"));
    Gescin input{};
    input.workstation = {wsId, nullptr, 0};
    Gwin32window native{};
    Gescout output{};
    output.extension = &native;

    const Gint status = gescape(GESC_WIN32_INQUIRE_WINDOW, &input, sizeof(native), &output, nullptr);

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);
}
}

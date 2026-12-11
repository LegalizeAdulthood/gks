#include <TestGKSOpen.h>
#include <gks/gks.h>
#include <gks/gkserror.h>

#if defined(GKS_TEST_OPENGL) != defined(GKS_OPENGL)
#error GKS_OPENGL must match the OpenGL manifest feature
#endif

TEST_F(TestGKSOpen, openGlRegistryFollowsTheManifestFeature)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_OPENGL, &category);

#ifdef GKS_OPENGL
    EXPECT_EQ(GERROR_NONE, status);
#else
    EXPECT_NE(GERROR_NONE, status);
#endif
}

#ifdef GKS_OPENGL
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <gks/opengl_workstation.h>
#include <gks/gdp.h>
#include <gks/hershey_fonts.h>
#include <gks/outline_fonts.h>

#include <filesystem>
#include <gks/request_input.h>
#include <gks/stroke_text.h>

namespace
{
class TestOpenGl : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        if (!glfwInit())
        {
            GTEST_SKIP() << "No GLFW display";
        }
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        outside = glfwCreateWindow(32, 32, "GLFW context probe", nullptr, nullptr);
        if (!outside)
        {
            GTEST_SKIP() << "No desktop OpenGL 3.3 core context";
        }
    }

    void TearDown() override
    {
        if (outside)
        {
            glfwDestroyWindow(outside);
        }
        TestGKSOpen::TearDown();
    }

    static constexpr Gint first = 14;
    static constexpr Gint second = 15;
    GLFWwindow *outside = nullptr;
};
}

TEST_F(TestOpenGl, opensAndClosesAHiddenWorkstation)
{
    const Gint result = gopenws(first, "hidden", GWSTYPE_OPENGL);

    EXPECT_EQ(GERROR_NONE, result);

    if (result == GERROR_NONE)
    {
        EXPECT_EQ(GERROR_NONE, gclosews(first));
    }
}

TEST_F(TestOpenGl, restoresTheCurrentContextAfterOpen)
{
    glfwMakeContextCurrent(outside);

    const Gint result = gopenws(first, "hidden", GWSTYPE_OPENGL);

    EXPECT_EQ(outside, glfwGetCurrentContext());

    if (result == GERROR_NONE)
    {
        EXPECT_EQ(GERROR_NONE, gclosews(first));
    }
}

TEST_F(TestOpenGl, closingOneWorkstationPreservesOtherContexts)
{
    ASSERT_EQ(GERROR_NONE, gopenws(first, "hidden", GWSTYPE_OPENGL));
    ASSERT_EQ(GERROR_NONE, gopenws(second, "hidden", GWSTYPE_OPENGL));
    glfwMakeContextCurrent(outside);

    ASSERT_EQ(GERROR_NONE, gclosews(first));

    EXPECT_EQ(outside, glfwGetCurrentContext());

    EXPECT_EQ(GERROR_NONE, gclosews(second));
}

TEST_F(TestOpenGl, preservesTheResolvedBackgroundAcrossSwaps)
{
    std::unique_ptr<gks::Workstation> target = gks::openGl("hidden");
    ASSERT_TRUE(target);
    target->setColor(0, {1, 0, 1});

    ASSERT_TRUE(target->clear(GALWAYS));
    ASSERT_TRUE(target->update());
    ASSERT_TRUE(target->update());

    EXPECT_EQ((std::array<unsigned char, 4>{255, 0, 255, 255}),
        gks::openGlPixel(*target, {10, 10}));
}


TEST_F(TestOpenGl, recreatesTheBackingTargetsAtTheNewFramebufferSize)
{
    std::unique_ptr<gks::Workstation> target = gks::openGl("hidden");
    ASSERT_TRUE(target);
    GLFWwindow *window = gks::openGlWindow(*target);
    ASSERT_NE(nullptr, window);
    glfwSetWindowSize(window, 321, 243);
    Gipoint actual{};
    glfwGetFramebufferSize(window, &actual.x, &actual.y);
    if (!actual.x || !actual.y || actual.x == target->rasterSize()->x)
    {
        GTEST_SKIP() << "The window system did not resize the hidden framebuffer";
    }
    Gipoint changed{};

    ASSERT_TRUE(target->prepareRegeneration(changed));

    EXPECT_EQ(actual.x, changed.x);
    EXPECT_EQ(actual.y, changed.y);
}


TEST_F(TestOpenGl, drawsPartiallyCoveredPixelsAlongAnObliqueStroke)
{
    std::unique_ptr<gks::Workstation> target = gks::openGl("hidden");
    ASSERT_TRUE(target);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    target->polyline({{0.10f, 0.12f}, {0.8f, 0.6f}}, transform, GLN_SOLID, 1, 1, nullptr);

    Gint partial = 0;
    for (Gint y = 22; y <= 28; ++y)
    {
        for (Gint x = 27; x <= 32; ++x)
        {
            const std::optional<std::array<unsigned char, 4>> pixel = gks::openGlPixel(*target, {x, y});
            ASSERT_TRUE(pixel);
            if ((*pixel)[0] > 0 && (*pixel)[0] < 255)
            {
                ++partial;
            }
        }
    }
    EXPECT_GT(partial, 0);
}

TEST_F(TestOpenGl, clipsAWideStrokeToTheGraphicsBounds)
{
    std::unique_ptr<gks::Workstation> target = gks::openGl("hidden");
    ASSERT_TRUE(target);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const Glimit clip{0.3f, 0.7f, 0.3f, 0.7f};

    target->polyline({{0.20f, 0.32f}, {0.8f, 0.32f}}, transform, GLN_SOLID, 1, 10, &clip);

    EXPECT_EQ((std::array<unsigned char, 4>{0, 0, 0, 255}),
        gks::openGlPixel(*target, {40, 28}));
}


class TestOpenGlDraw : public TestOpenGl
{
protected:
    void SetUp() override
    {
        TestOpenGl::SetUp();
        if (!IsSkipped())
        {
            target = gks::openGl("hidden");
            ASSERT_TRUE(target);
        }
    }

    std::unique_ptr<gks::Workstation> target;
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
};

TEST_F(TestOpenGlDraw, fillsTheInteriorOfAConcavePolygon)
{
    const gks::FillArea area{{{0.1f, 0.1f}, {0.8f, 0.1f}, {0.8f, 0.8f},
        {0.45f, 0.5f}, {0.1f, 0.8f}}, {}, GSOLID, 1, 2};

    target->fillArea(area, transform);

    EXPECT_EQ((std::array<unsigned char, 4>{255, 0, 0, 255}),
        gks::openGlPixel(*target, {45, 35}));
}

TEST_F(TestOpenGlDraw, leavesTheConcaveNotchOutsideTheFill)
{
    const gks::FillArea area{{{0.1f, 0.1f}, {0.8f, 0.1f}, {0.8f, 0.8f},
        {0.45f, 0.5f}, {0.1f, 0.8f}}, {}, GSOLID, 1, 2};

    target->fillArea(area, transform);

    EXPECT_EQ((std::array<unsigned char, 4>{0, 0, 0, 255}),
        gks::openGlPixel(*target, {45, 70}));
}

TEST_F(TestOpenGlDraw, samplesTheIndexedPatternFromItsReferencePoint)
{
    const std::shared_ptr<const gks::IndexedPattern> tile = std::make_shared<gks::IndexedPattern>(
        gks::IndexedPattern{{2, 1}, {2, 4}});
    const gks::FillArea area{{{0.1f, 0.1f}, {0.8f, 0.1f}, {0.8f, 0.8f}, {0.1f, 0.8f}},
        {}, GPATTERN, 1, 1, {0.04f, 0}, {0, 0.04f}, {0.10f, 0.10f}, tile};

    target->fillArea(area, transform);

    EXPECT_EQ((std::array<unsigned char, 4>{0, 0, 255, 255}),
        gks::openGlPixel(*target, {13, 23}));
}


TEST_F(TestOpenGlDraw, batchesDotsAtTheMappedDevicePixels)
{
    const Gpoint points[]{{0.2f, 0.3f}, {0.4f, 0.5f}};

    target->drawDotBatch(points, 2, transform, nullptr, 3);

    EXPECT_EQ((std::array<unsigned char, 4>{0, 255, 0, 255}),
        gks::openGlPixel(*target, {40, 50}));
}


TEST_F(TestOpenGlDraw, measuresRotatedStrokeTextWithTheSharedLayout)
{
    const gks::Text text{{0.35f, 0.35f}, {0, 0.1f}, {-0.15f, 0},
        "O", {}, {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STROKE}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(target->textExtent(text, transform, extent));

    EXPECT_GT(extent.concat.y, text.anchor.y);
}

class TestOpenGlFont : public TestOpenGlDraw, public testing::WithParamInterface<Gint>
{
};

TEST_P(TestOpenGlFont, drawsStrokeTextInsideItsMeasuredExtent)
{
    const gks::Text text{{0.35f, 0.35f}, {0.1f, 0}, {0, 0.15f},
        "L", {}, {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {GetParam(), GP_STROKE}, 1, 1, 0};
    const Gextent expected = gks::strokeTextExtent(text);

    target->drawText(text, transform);

    bool ink = false;
    for (Gint y = 35; y <= 50 && !ink; ++y)
    {
        for (Gint x = 35; x <= static_cast<Gint>(expected.concat.x * 100) && !ink; ++x)
        {
            const std::optional<std::array<unsigned char, 4>> result = gks::openGlPixel(*target, {x, y});
            ASSERT_TRUE(result);
            ink = (*result)[0] != 0;
        }
    }
    EXPECT_TRUE(ink);
}


#ifdef GKS_HERSHEY_FONTS
INSTANTIATE_TEST_SUITE_P(Font, TestOpenGlFont, testing::Values(1, GTXF_HERSHEY_FUTURAL));
#else
INSTANTIATE_TEST_SUITE_P(Font, TestOpenGlFont, testing::Values(1));
#endif

TEST_F(TestOpenGlDraw, samplesTheUpperRowOfAClippedIndexedCellArray)
{
    const gks::CellArray cells{{{0.2f, 0.8f}, {0.8f, 0.4f}}, {3, 2}, 3,
        {2, 3, 4, 5, 6, 7}, Glimit{0.3f, 0.7f, 0.45f, 0.75f}};

    target->cellArray(cells, transform);

    EXPECT_EQ((std::array<unsigned char, 4>{0, 255, 0, 255}),
        gks::openGlPixel(*target, {50, 70}));
}


TEST_F(TestOpenGlDraw, rendersAClosedGdpWithItsFillAttributes)
{
    const Gpoint points[]{{0.50f, 0.50f}, {0.65f, 0.50f}};
    const std::optional<gks::GdpPath> circle = gks::circleGdp(points);
    ASSERT_TRUE(circle);
    const gks::FillArea area{{}, {}, GSOLID, 1, 4};

    ASSERT_TRUE(target->fillGdp(*circle, transform, area));

    EXPECT_EQ((std::array<unsigned char, 4>{0, 0, 255, 255}),
        gks::openGlPixel(*target, {50, 50}));
}

TEST_F(TestOpenGlDraw, rendersAnOpenGdpWithItsLineAttributes)
{
    const Gpoint points[]{{0.35f, 0.5f}, {0.5f, 0.65f}, {0.65f, 0.5f}};
    const std::optional<gks::GdpPath> arc = gks::circularGdp(GGDP_ARC, points);
    ASSERT_TRUE(arc);

    ASSERT_TRUE(target->drawGdp(*arc, transform, {GLN_SOLID, 2, 5}, nullptr));

    EXPECT_EQ((std::array<unsigned char, 4>{255, 0, 0, 255}),
        gks::openGlPixel(*target, {50, 65}));
}


TEST_F(TestOpenGlDraw, readsOffsetRgbRowsFromTheTopOfTheRegion)
{
    const gks::CellArray cells{{{0.2f, 0.8f}, {0.8f, 0.4f}}, {1, 2}, 1, {2, 4}, {}};
    target->cellArray(cells, transform);
    std::array<Gint, 2> colors{};
    const Gpixelread request{{50, 61}, {1, 2}, GPIXEL_RGB};

    ASSERT_TRUE(target->readDevicePixels(request, colors.data()));

    EXPECT_EQ((std::array<Gint, 2>{0xff0000, 0x0000ff}), colors);
}

TEST_F(TestOpenGlDraw, resolvesAWorkstationPixelToItsPaletteIndex)
{
    target->setColor(0, {1, 0, 1});
    ASSERT_TRUE(target->clear(GALWAYS));
    Gint color = -1;

    ASSERT_TRUE(target->readPixels({14, 34}, {1, 1}, &color, 1));

    EXPECT_EQ(0, color);
}


class TestOpenGlInput : public TestOpenGlDraw
{
protected:
    void SetUp() override
    {
        TestOpenGlDraw::SetUp();
        if (!IsSkipped() && target)
        {
            input = target->requestInput();
            ASSERT_NE(nullptr, input);
            window = gks::openGlWindow(*target);
            ASSERT_NE(nullptr, window);
        }
    }

    gks::RequestInput *input = nullptr;
    GLFWwindow *window = nullptr;
};

TEST_F(TestOpenGlInput, mapsPointerEventsToTheFramebufferOrigin)
{
    ASSERT_TRUE(input->begin({GNOECHO, {}, {}, GFN_REQUEST_LOCATOR}));
    const GLFWcursorposfun motion = glfwSetCursorPosCallback(window, nullptr);
    ASSERT_NE(nullptr, motion);
    glfwSetCursorPosCallback(window, motion);
    int width = 0;
    int height = 0;
    glfwGetWindowSize(window, &width, &height);
    const Gipoint raster = *target->rasterSize();

    motion(window, width * 0.5, height * 0.5);
    const gks::InputEvent event = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_FLOAT_EQ(raster.x * 0.5f, event.position.x);
    EXPECT_FLOAT_EQ(raster.y * 0.5f - 1, event.position.y);

    input->end();
}

TEST_F(TestOpenGlInput, encodesUnicodeCharacterEventsInStringInput)
{
    ASSERT_TRUE(input->begin({GNOECHO, {}, {}, GFN_REQUEST_STRING}));
    const GLFWcharfun character = glfwSetCharCallback(window, nullptr);
    ASSERT_NE(nullptr, character);
    glfwSetCharCallback(window, character);
    gks::StringMeasure measure{"", 0, 8};

    character(window, 0x03a9);
    measure.update(input->read());

    EXPECT_EQ("\xce\xa9", measure.text());

    input->end();
}

TEST_F(TestOpenGlInput, cancelsARequestOnEscape)
{
    ASSERT_TRUE(input->begin({GNOECHO, {}, {}, GFN_REQUEST_CHOICE}));
    const GLFWkeyfun key = glfwSetKeyCallback(window, nullptr);
    ASSERT_NE(nullptr, key);
    glfwSetKeyCallback(window, key);

    key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);

    EXPECT_EQ(gks::InputEventKind::Break, input->read().kind);

    input->end();
}


TEST_F(TestOpenGlInput, deliversSamplePositionsFromTheSelectedWindow)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    const GLFWcursorposfun motion = glfwSetCursorPosCallback(window, nullptr);
    ASSERT_NE(nullptr, motion);
    glfwSetCursorPosCallback(window, motion);
    std::unique_ptr<gks::Workstation> other = gks::openGl("hidden");
    ASSERT_TRUE(other);
    gks::RequestInput *otherInput = other->requestInput();
    ASSERT_EQ(GERROR_NONE, otherInput->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));

    motion(window, 20, 30);

    ASSERT_EQ(gks::InputEventKind::Position, input->poll().kind);
    EXPECT_EQ(gks::InputEventKind::Idle, otherInput->poll().kind);
}

TEST_F(TestOpenGlInput, preservesThePointerTriggerForAnArmedLocator)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_STRING_MODE, 1, GEVENT, GNOECHO));
    const GLFWmousebuttonfun click = glfwSetMouseButtonCallback(window, nullptr);
    ASSERT_NE(nullptr, click);
    glfwSetMouseButtonCallback(window, click);

    click(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    const gks::InputEvent position = input->poll();
    const gks::InputEvent trigger = input->poll();

    ASSERT_EQ(gks::InputEventKind::Position, position.kind);
    ASSERT_EQ(gks::InputEventKind::Trigger, trigger.kind);
    EXPECT_EQ(1u, trigger.targets);
}

TEST_F(TestOpenGlInput, reportingAClosedWindowDoesNotBlockContinuousInput)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    glfwSetWindowShouldClose(window, GLFW_TRUE);

    const gks::InputEvent event = input->poll();

    EXPECT_EQ(gks::InputEventKind::Closed, event.kind);
}

TEST_F(TestOpenGlInput, disablingOneDeviceRemovesItsQueuedEvent)
{
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_STROKE_MODE, 1, GEVENT, GNOECHO));
    const GLFWcursorposfun move = glfwSetCursorPosCallback(window, nullptr);
    ASSERT_NE(nullptr, move);
    glfwSetCursorPosCallback(window, move);
    move(window, 20, 30);

    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GREQUEST, GNOECHO));
    const gks::InputEvent event = input->poll();

    EXPECT_EQ(2u, event.targets);
}


class TestOpenGlGks : public TestOpenGl
{
protected:
    void SetUp() override
    {
        TestOpenGl::SetUp();
        if (IsSkipped())
        {
            return;
        }
        gks::setWorkstationFactoryForTest([this](const Gconn *connection) {
            std::unique_ptr<gks::Workstation> backend = gks::openGl(connection);
            window = backend ? gks::openGlWindow(*backend) : nullptr;
            return backend;
        });
        const Gint result = gopenws(first, "hidden", GWSTYPE_OPENGL);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
        ASSERT_NE(nullptr, window);
    }

    void TearDown() override
    {
        if (window)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(first));
        }
        TestOpenGl::TearDown();
    }

    void movePointer(double x, double y)
    {
        const GLFWcursorposfun move = glfwSetCursorPosCallback(window, nullptr);
        ASSERT_NE(nullptr, move);
        glfwSetCursorPosCallback(window, move);
        move(window, x, y);
    }

    GLFWwindow *window = nullptr;
};

TEST_F(TestOpenGlGks, samplesTheLocatorThroughTheGksEntryPoint)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(first, 1, GSAMPLE, GNOECHO));
    Gloc result{};

    movePointer(25, 30);
    ASSERT_EQ(GERROR_NONE, gsampleloc(first, 1, &result));

    EXPECT_GT(result.position.x, 0);
}

TEST_F(TestOpenGlGks, queuesAWindowTriggerThroughTheGksEntryPoint)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(first, 1, GEVENT, GNOECHO));
    const GLFWmousebuttonfun click = glfwSetMouseButtonCallback(window, nullptr);
    ASSERT_NE(nullptr, click);
    glfwSetMouseButtonCallback(window, click);
    Gevent event{};

    movePointer(25, 30);
    click(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.05f, &event));

    EXPECT_EQ(first, event.wsId);
}


TEST_F(TestOpenGlDraw, fillsTheOutsideBevelOfAWideLineCorner)
{
    const std::vector<Gpoint> points{{0.2f, 0.4f}, {0.5f, 0.4f}, {0.5f, 0.7f}};

    target->polyline(points, transform, GLN_SOLID, 1, 10, nullptr);

    EXPECT_EQ((std::array<unsigned char, 4>{255, 255, 255, 255}),
        gks::openGlPixel(*target, {51, 39}));
}

TEST_F(TestOpenGlDraw, preservesDashPhaseAtTheClipBoundary)
{
    const Glimit clip{0.05f, 0.5f, 0.2f, 0.8f};

    target->polyline({{0, 0.5f}, {0.5f, 0.5f}}, transform, GLN_DASHED, 1, 1, &clip);

    EXPECT_EQ((std::array<unsigned char, 4>{0, 0, 0, 255}),
        gks::openGlPixel(*target, {10, 50}));
}


TEST_F(TestOpenGlGks, readsThePictureThroughThePublicDevicePixelEscape)
{
    Gcobundl color{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(first, 0, &color));
    ASSERT_EQ(GERROR_NONE, gclearws(first, GALWAYS));
    const Gpixelread request{{31, 35}, {1, 1}, GPIXEL_RGB};
    Gescin input{};
    input.workstation = {first, &request, sizeof(request)};
    Gint sample = 0;
    Gescout output{};
    output.extension = &sample;

    ASSERT_EQ(GERROR_NONE, gescape(GESC_DISPLAY_READ_PIXELS, &input, sizeof(sample), &output, nullptr));

    EXPECT_EQ(0xff0000, sample);
}

#ifdef GKS_OUTLINE_FONTS
TEST_F(TestOpenGlGks, preservesTheCounterOfARegisteredOutlineGlyph)
{
    const std::string path = (std::filesystem::path(GKS_OUTLINE_FIXTURES) / "outline_fixture.ttc").u8string();
    const Goutlinefontload request{path.c_str(), 0};
    Gescin input{};
    input.workstation = {0, &request, sizeof(request)};
    Gtxfp font{0, GP_STROKE};
    Gescout output{};
    output.extension = &font.font;
    ASSERT_EQ(GERROR_NONE, gescape(GESC_LOAD_OUTLINE_FONT, &input, sizeof(font.font), &output, nullptr));
    Glimit viewport{0, 200, 0, 200};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(first, &viewport));
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.35f));
    ASSERT_EQ(GERROR_NONE, gactivatews(first));
    Gpoint at{0.2f, 0.3f};

    ASSERT_EQ(GERROR_NONE, gtext(&at, "O"));
    ASSERT_EQ(GERROR_NONE, gupdatews(first, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(first));

    Gint counter = -1;
    Gint rim = -1;
    const Gpoint hole{0.35f, 0.475f};
    const Gpoint stroke{0.22f, 0.475f};
    ASSERT_EQ(GERROR_NONE, ginqpixel(first, &hole, &counter));
    ASSERT_EQ(GERROR_NONE, ginqpixel(first, &stroke, &rim));
    ASSERT_EQ(1, rim);
    EXPECT_EQ(0, counter);
}
#endif

#endif

#include <TestGKSOpen.h>
#include <error.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <initializer_list>

namespace
{
class TestWin32 : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    static constexpr int lineX = 100;
    HWND window = nullptr;
    int lineY = 0;
    DWORD initialGdiCount = 0;

    void SetUp() override
    {
        TestGKSOpen::SetUp();

        initialGdiCount = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, nullptr, GWSTYPE_WIN32));
        window = FindWindowW(L"GKS.Workstation", L"GKS");
        ASSERT_NE(nullptr, window);
        RECT client{};
        ASSERT_TRUE(GetClientRect(window, &client));
        lineY = client.bottom - 1;
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }

        TestGKSOpen::TearDown();
    }

    Gint plotLine()
    {
        Gpoint points[]{{0.0f, 0.0f}, {1.0f, 0.0f}};
        return gpolyline(numOf(points), points);
    }

    COLORREF pixelAt(int x, int y)
    {
        HDC device = GetDC(window);
        if (!device)
        {
            ADD_FAILURE() << "Cannot read the window device context";
            return CLR_INVALID;
        }
        const COLORREF pixel = GetPixel(device, x, y);
        ReleaseDC(window, device);
        return pixel;
    }
};

TEST_F(TestWin32, updatePresentsLinePixels)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(lineX, lineY));
    EXPECT_EQ(RGB(0, 0, 0), pixelAt(lineX, lineY - 1));
}

TEST_F(TestWin32, paintRestoresDamagedPixels)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    HDC device = GetDC(window);
    ASSERT_NE(nullptr, device);
    const COLORREF damaged = SetPixel(device, lineX, lineY, RGB(0, 0, 0));
    ReleaseDC(window, device);
    ASSERT_EQ(RGB(0, 0, 0), damaged);
    const RECT damage{lineX, lineY, lineX + 1, lineY + 1};
    ASSERT_TRUE(InvalidateRect(window, &damage, FALSE));

    const BOOL painted = UpdateWindow(window);

    ASSERT_TRUE(painted);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(lineX, lineY));
}

TEST_F(TestWin32, updateReplaysLineAfterClientResize)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    RECT bounds{0, 0, 400, 240};
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
    ASSERT_TRUE(AdjustWindowRect(&bounds, style, FALSE));
    ASSERT_TRUE(SetWindowPos(window, nullptr, 0, 0, bounds.right - bounds.left,
        bounds.bottom - bounds.top, SWP_NOMOVE | SWP_NOZORDER));
    RECT client{};
    ASSERT_TRUE(GetClientRect(window, &client));
    ASSERT_EQ(240, client.bottom);

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(RGB(255, 255, 255), pixelAt(lineX, client.bottom - 1));
}

class TestWin32Marker : public TestWin32
{
protected:
    static constexpr int markerX = 50;
    static constexpr COLORREF white = RGB(255, 255, 255);
    static constexpr COLORREF black = RGB(0, 0, 0);
    int markerY = 0;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWin32::SetUp());
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        markerY = lineY - 50;
    }

    void plotMarker(Gfloat x = 0.5f)
    {
        Gpoint point{x, 0.5f};
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
};

class TestWin32NativeShape : public TestWin32Marker, public testing::WithParamInterface<Gint>
{
protected:
    void expectGliRaster()
    {
        constexpr int extent = 17;
        constexpr int center = 8;
        HDC windowDc = GetDC(window);
        ASSERT_NE(nullptr, windowDc);
        HDC reference = CreateCompatibleDC(windowDc);
        HBITMAP bitmap = CreateCompatibleBitmap(windowDc, extent, extent);
        if (reference && bitmap)
        {
            HGDIOBJ previous = SelectObject(reference, bitmap);
            PatBlt(reference, 0, 0, extent, extent, BLACKNESS);
            HGDIOBJ pen = SelectObject(reference, GetStockObject(WHITE_PEN));
            switch (GetParam())
            {
            case GMK_DOT:
                SetPixel(reference, center, center, white);
                break;
            case GMK_CIRCLE:
                Arc(reference, 2, 2, 14, 14, 2, 2, 2, 2);
                break;
            case GMK_PLUS:
                drawRays(reference, {{8, 2}, {2, 8}, {8, 14}, {14, 8}});
                break;
            case GMK_STAR:
                drawRays(reference, {{8, 2}, {2, 6}, {4, 14}, {12, 14}, {14, 6}});
                break;
            case GMK_DIAGONAL_CROSS:
                drawRays(reference, {{2, 2}, {2, 14}, {14, 14}, {14, 2}});
                break;
            }

            for (int y = 0; y < extent; ++y)
            {
                for (int x = 0; x < extent; ++x)
                {
                    EXPECT_EQ(GetPixel(reference, x, y),
                        GetPixel(windowDc, markerX - center + x, markerY - center + y))
                        << "marker pixel (" << x << ", " << y << ")";
                }
            }

            SelectObject(reference, pen);
            SelectObject(reference, previous);
        }
        else
        {
            ADD_FAILURE() << "Cannot create the reference bitmap";
        }
        DeleteObject(bitmap);
        DeleteDC(reference);
        ReleaseDC(window, windowDc);
    }

private:
    static void drawRays(HDC device, std::initializer_list<POINT> endpoints)
    {
        for (const POINT &endpoint : endpoints)
        {
            POINT ray[]{{8, 8}, endpoint};
            Polyline(device, ray, numOf(ray));
        }
    }
};

TEST_P(TestWin32NativeShape, matchesGliNativeRaster)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GetParam()));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(GetParam() == GMK_DOT ? 1.0f : 2.0f));

    ASSERT_NO_FATAL_FAILURE(plotMarker());

    expectGliRaster();
}

INSTANTIATE_TEST_SUITE_P(StandardMarkers, TestWin32NativeShape,
    testing::Values(GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS));

TEST_F(TestWin32Marker, drawsADotWithTheBackgroundColorIndex)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_NO_FATAL_FAILURE(plotMarker());
    ASSERT_EQ(white, pixelAt(markerX, markerY));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(0));

    ASSERT_NO_FATAL_FAILURE(plotMarker());

    EXPECT_EQ(black, pixelAt(markerX, markerY));
}

TEST_F(TestWin32Marker, clipsANativeMarkerAtTheWorkstationViewport)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(2.0f));

    ASSERT_NO_FATAL_FAILURE(plotMarker(0.99f));

    EXPECT_EQ(white, pixelAt(100, markerY));
    EXPECT_EQ(black, pixelAt(101, markerY));
}

TEST_F(TestWin32Marker, clipsANativeMarkerAtTheNormalizationViewport)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));

    ASSERT_NO_FATAL_FAILURE(plotMarker(0.98f));

    EXPECT_EQ(white, pixelAt(50, markerY));
    EXPECT_EQ(black, pixelAt(51, markerY));
}

TEST_F(TestWin32Marker, restoresTheClipBeforeDrawingTheNextPrimitive)
{
    Glimit viewport{0.0f, 0.5f, 0.0f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &viewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_NO_FATAL_FAILURE(plotMarker());
    ASSERT_EQ(GERROR_NONE, gselntran(0));

    ASSERT_EQ(GERROR_NONE, plotLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(white, pixelAt(75, lineY));
}

TEST_F(TestWin32Marker, replaysANativeDotAtTheRemappedPosition)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_NO_FATAL_FAILURE(plotMarker());
    Glimit viewport{0.0f, 120.0f, 0.0f, 120.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(white, pixelAt(60, lineY - 60));
    EXPECT_EQ(black, pixelAt(59, lineY - 60));
    EXPECT_EQ(black, pixelAt(markerX, markerY));
}

TEST_F(TestWin32Marker, fallsBackForADotLargerThanOnePixel)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gsetmarkersize(6.0f));

    ASSERT_NO_FATAL_FAILURE(plotMarker());

    EXPECT_EQ(white, pixelAt(markerX - 2, markerY));
}

class TestWin32Text : public TestWin32
{
protected:
    Gpoint anchor{0.25f, 0.25f};
    static constexpr COLORREF white = RGB(255, 255, 255);
    static constexpr COLORREF black = RGB(0, 0, 0);

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWin32::SetUp());
        Glimit viewport{0.0f, 100.0f, 0.0f, 100.0f};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.2f));
    }

    void plotText(const char *string)
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, string));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    bool hasInk(int left, int right, int bottom, int top)
    {
        HDC device = GetDC(window);
        if (!device)
        {
            ADD_FAILURE() << "Cannot read the window device context";
            return false;
        }
        bool ink = false;
        for (int y = bottom; y <= top && !ink; ++y)
        {
            for (int x = left; x <= right && !ink; ++x)
            {
                ink = GetPixel(device, x, lineY - y) == white;
            }
        }
        ReleaseDC(window, device);
        return ink;
    }
};

TEST_F(TestWin32Text, placesNativeGlyphsWithinTheMeasuredExtent)
{
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "HH", &extent));

    ASSERT_NO_FATAL_FAILURE(plotText("HH"));

    EXPECT_GT(extent.concat.x, anchor.x);
    EXPECT_FLOAT_EQ(anchor.y, extent.concat.y);
    EXPECT_TRUE(hasInk(25, static_cast<int>(extent.corner_3.x * 100),
        25, static_cast<int>(extent.corner_3.y * 100)));
}

TEST_F(TestWin32Text, rotatesNativeTextWithTheCharacterUpVector)
{
    Gpoint up{-1.0f, 0.0f};
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "HH", &extent));

    ASSERT_NO_FATAL_FAILURE(plotText("HH"));

    EXPECT_FLOAT_EQ(anchor.x, extent.concat.x);
    EXPECT_GT(extent.concat.y, anchor.y);
    EXPECT_TRUE(hasInk(4, 24, 28, static_cast<int>(extent.concat.y * 100)));
    EXPECT_FALSE(hasInk(27, 48, 27, 48));
}

TEST_F(TestWin32Text, clipsNativeTextToTheWorkstationViewport)
{
    Glimit viewport{0.0f, 50.0f, 0.0f, 50.0f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    anchor = {0.9f, 0.5f};

    ASSERT_NO_FATAL_FAILURE(plotText("HHHH"));

    EXPECT_TRUE(hasInk(45, 50, 25, 36));
    EXPECT_FALSE(hasInk(51, 78, 25, 36));
}

TEST_F(TestWin32Text, replaysNativeTextAfterRemapping)
{
    ASSERT_NO_FATAL_FAILURE(plotText("H"));
    Glimit viewport{0.0f, 160.0f, 0.0f, 160.0f};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_TRUE(hasInk(40, 68, 40, 73));
    EXPECT_FALSE(hasInk(25, 37, 25, 37));
}

TEST_F(TestWin32Text, drawsExplicitStrokePrecisionWithTheStrokeFont)
{
    Gtxfp font{1, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));

    ASSERT_NO_FATAL_FAILURE(plotText("A"));

    EXPECT_EQ(white, pixelAt(26, lineY - 26));
    EXPECT_EQ(white, pixelAt(32, lineY - 38));
    EXPECT_EQ(white, pixelAt(39, lineY - 26));
}

class TestWin32Fill : public TestWin32
{
protected:
    static constexpr COLORREF white = RGB(255, 255, 255);
    static constexpr COLORREF black = RGB(0, 0, 0);

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestWin32::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void draw(Gflinter style, Gint index = 1)
    {
        Gpoint rectangle[]{{0.25f, 0.25f}, {0.75f, 0.25f},
            {0.75f, 0.75f}, {0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(style));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(index));
        ASSERT_EQ(GERROR_NONE, gfillarea(numOf(rectangle), rectangle));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    void clipAtTheMiddle()
    {
        Glimit clip{0.25f, 0.5f, 0, 1};
        ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
        ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
        ASSERT_EQ(GERROR_NONE, gselntran(1));
        ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    }
};

TEST_F(TestWin32Fill, clipsASolidPolygon)
{
    ASSERT_NO_FATAL_FAILURE(clipAtTheMiddle());

    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    EXPECT_EQ(white, pixelAt(49, lineY - 50));
    EXPECT_EQ(black, pixelAt(51, lineY - 50));
}

TEST_F(TestWin32Fill, clipsAHollowOutlineWithoutAddingAnEdge)
{
    ASSERT_NO_FATAL_FAILURE(clipAtTheMiddle());

    ASSERT_NO_FATAL_FAILURE(draw(GHOLLOW));

    EXPECT_EQ(white, pixelAt(25, lineY - 50));
    EXPECT_EQ(white, pixelAt(49, lineY - 25));
    EXPECT_EQ(black, pixelAt(51, lineY - 25));
    EXPECT_EQ(black, pixelAt(50, lineY - 50));
}

TEST_F(TestWin32Fill, tilesTheGliPattern)
{
    ASSERT_NO_FATAL_FAILURE(draw(GPATTERN));

    const int row = ((lineY - 50) / 4) * 4 + 2;
    EXPECT_EQ(black, pixelAt(48, row));
    EXPECT_EQ(white, pixelAt(49, row));
}

TEST_F(TestWin32Fill, realizesTheGliHatch)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));

    ASSERT_NO_FATAL_FAILURE(draw(GHATCH, -1));

    EXPECT_EQ(white, pixelAt(48, lineY - 50));
    EXPECT_EQ(black, pixelAt(49, lineY - 50));
}

TEST_F(TestWin32Fill, replaysTheRetainedInteriorAndColor)
{
    ASSERT_NO_FATAL_FAILURE(draw(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(0));
    Glimit viewport{20, 120, 0, 100};

    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(black, pixelAt(30, lineY - 50));
    EXPECT_EQ(white, pixelAt(80, lineY - 50));
}

TEST_F(TestWin32Fill, scanConvertsVerticesOutsideTheGdiRegionRange)
{
    Gpoint points[]{{-0.1f, 0.25f}, {1000000.0f, 0.25f},
        {1000000.0f, 0.75f}, {-0.1f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(white, pixelAt(50, lineY - 50));
    EXPECT_EQ(black, pixelAt(101, lineY - 50));
}

TEST_F(TestWin32Fill, realizesAnUnknownHatchAsTheDefaultHatch)
{
    ASSERT_NO_FATAL_FAILURE(draw(GHATCH, -1000));

    EXPECT_EQ(white, pixelAt(48, lineY - 50));
    EXPECT_EQ(black, pixelAt(49, lineY - 50));
}

TEST_F(TestGKSOpen, reportsWin32FillFacilities)
{
    Gflinter styles[4]{};
    Gint hatches[11]{};
    Gflfac facilities{0, styles, hatches, 0};
    Gint count{};

    const Gint status = ginqfillfacil(GWSTYPE_WIN32, numOf(hatches), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(4, facilities.n_interiors);
    EXPECT_EQ(GHATCH, styles[3]);
    EXPECT_EQ(11, count);
    EXPECT_EQ(-1, hatches[0]);
    EXPECT_EQ(-11, hatches[10]);
}

TEST_F(TestWin32, closeDestroysWindow)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FALSE(IsWindow(window));
}

TEST_F(TestWin32, closeReleasesGdiObjects)
{
    const Gint status = gclosews(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(initialGdiCount, GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
}
} // namespace

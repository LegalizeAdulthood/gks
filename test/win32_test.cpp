#include <TestGKSOpen.h>
#include <error.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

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

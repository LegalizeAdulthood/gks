#include <gks/direct2d_workstation.h>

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
}

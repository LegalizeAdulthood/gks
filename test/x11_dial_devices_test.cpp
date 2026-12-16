#include <gtest/gtest.h>

#include <gks/x11_dial_devices.h>
#ifdef GKS_HAVE_XINPUT1
#include <gks/x11_dial_legacy.h>
#endif

namespace
{
const std::vector<gks::DialAxis> expectedAxes{
    {0, gks::DialAxisMode::AbsolutePosition, 10, 110},
    {1, gks::DialAxisMode::AbsolutePosition, 20, 120},
    {2, gks::DialAxisMode::AbsolutePosition, 30, 130}};

#ifdef GKS_HAVE_XINPUT2
TEST(TestXInputDialDevices, readsValuatorDescriptionsFromXI2)
{
    XIValuatorClassInfo axes[3]{};
    XIAnyClassInfo *classes[3]{};
    for (int index = 0; index < 3; ++index)
    {
        const gks::DialAxis &axis = expectedAxes[index];
        axes[index].type = XIValuatorClass;
        axes[index].sourceid = 19;
        axes[index].number = axis.number;
        axes[index].mode = XIModeAbsolute;
        axes[index].min = axis.minimum;
        axes[index].max = axis.maximum;
        classes[index] = reinterpret_cast<XIAnyClassInfo *>(&axes[index]);
    }
    XIDeviceInfo device{};
    device.deviceid = 19;
    device.use = XIFloatingSlave;
    device.enabled = True;
    device.num_classes = 3;
    device.classes = classes;

    const gks::DialDevice described = gks::describeXInputDials(device);

    EXPECT_EQ(expectedAxes, described.axes);
}
#endif

#ifdef GKS_HAVE_XINPUT1
TEST(TestXInputDialDevices, handlesAnXI1DeviceThatDisappearedBeforeOpen)
{
    const std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
    if (!display)
    {
        GTEST_SKIP() << "No X11 display";
    }
    int opcode = 0;
    int event = 0;
    int error = 0;
    if (!XQueryExtension(display.get(), INAME, &opcode, &event, &error))
    {
        GTEST_SKIP() << "XInput extension unavailable";
    }
    gks::X11LegacyDialSelection selection(display.get());

    const bool selected = selection.select(DefaultRootWindow(display.get()), {127});

    EXPECT_FALSE(selected);
}

TEST(TestXInputDialDevices, readsValuatorDescriptionsFromXI1)
{
    XAxisInfo axes[3]{};
    for (int index = 0; index < 3; ++index)
    {
        axes[index].min_value = static_cast<int>(expectedAxes[index].minimum);
        axes[index].max_value = static_cast<int>(expectedAxes[index].maximum);
    }
    XValuatorInfo valuators{};
    valuators.c_class = ValuatorClass;
    valuators.length = sizeof(valuators);
    valuators.mode = Absolute;
    valuators.num_axes = 3;
    valuators.axes = axes;
    XDeviceInfo device{};
    device.id = 19;
    device.use = IsXExtensionDevice;
    device.num_classes = 1;
    device.inputclassinfo = reinterpret_cast<XAnyClassInfo *>(&valuators);

    const gks::DialDevice described = gks::describeXInputDials(device);

    EXPECT_EQ(expectedAxes, described.axes);
}
#endif
}

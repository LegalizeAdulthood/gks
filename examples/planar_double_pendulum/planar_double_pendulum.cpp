#include <motion_graphics.h>
#include <pendulum.h>

namespace
{
void draw(const example::DoublePendulum &model, unsigned index)
{
    constexpr Gfloat scale = 0.162f;
    constexpr Gpoint suspension{0.5f, 0.51f};
    std::array<Gpoint, 3> joints = model.joints();
    for (Gpoint &point : joints)
    {
        point = {suspension.x + scale * point.x, suspension.y + scale * point.y};
    }

    example::label({0.075f, 0.955f}, "Planar double pendulum", 0.049f);
    example::check(gsetlinewidth(3.0f));
    example::line({joints[0], joints[1], joints[2]}, 2);
    example::disk(joints[0], 0.012f, 2);
    example::disk(joints[1], 0.024f, 3);
    example::disk(joints[2], 0.036f, 4);
    example::timeLabel(index);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, "planar_double_pendulum [frame] [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &arguments)
        {
            const unsigned first = example::animationStart(output, arguments);
            example::withOutput(output, [&]
            {
                example::ink(2, {0.29f, 0.39f, 0.48f});
                example::ink(3, {38.0f / 255.0f, 147.0f / 255.0f, 163.0f / 255.0f});
                example::ink(4, {223.0f / 255.0f, 128.0f / 255.0f, 81.0f / 255.0f});
                example::animate(output, first, example::DoublePendulum{}, draw);
            });
        });
}

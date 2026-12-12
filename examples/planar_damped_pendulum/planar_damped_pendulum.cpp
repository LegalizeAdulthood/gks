#include <damped_pendulum.h>
#include <motion_graphics.h>

namespace
{
void draw(const example::DampedPendulum &model, unsigned index)
{
    constexpr Gpoint pivot{0.50f, 0.695f};
    constexpr Gfloat scale = 0.28f;
    const example::PendulumMotion motion = model.motion();
    const auto screen = [&](Gpoint point) -> Gpoint
    {
        return {pivot.x + scale * point.x, pivot.y + scale * point.y};
    };
    const Gpoint bob = screen(motion.bob);

    example::label({0.075f, 0.951f}, "Planar damped pendulum", 0.049f);
    example::check(gsetlinewidth(3.0f));
    example::line({pivot, bob}, 2);
    example::check(gsetlinewidth(2.0f));
    example::arrow(bob, screen(example::velocityTip(motion)), 4);
    example::arrow(bob, screen(example::accelerationTip(motion)), 5);
    example::disk(pivot, 0.013f, 2);
    example::disk(bob, 0.032f, 3);
    example::dampedLabels(motion, index, 4, 5);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, "planar_damped_pendulum [frame] [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &arguments)
        {
            const unsigned first = example::animationStart(output, arguments);
            example::withOutput(output, [&]
            {
                example::ink(2, {0.30f, 0.39f, 0.48f});
                example::ink(3, {0.17f, 0.68f, 0.57f});
                example::ink(4, example::velocityInk);
                example::ink(5, example::accelerationInk);
                example::animate(output, first, example::DampedPendulum{}, draw);
            });
        });
}

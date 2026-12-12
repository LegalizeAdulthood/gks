#include <damped_pendulum.h>
#include <projection.h>

namespace
{
example::Point3 lift(Gpoint point)
{
    return {point.x, point.y, 0};
}

void draw(const example::DampedPendulum &model, unsigned index, example::Shades metal, example::Shades bobColor)
{
    constexpr Gint velocity = 8;
    constexpr Gint acceleration = 9;
    const example::PendulumMotion motion = model.motion();
    const example::Point3 pivot{0, 0, 0};
    const example::Point3 bob = lift(motion.bob);
    const example::Camera camera({0.5f, 0.69f}, 0.29f, 0.56f, 0.32f);
    example::ProjectedScene scene(camera);
    scene.rod(pivot, bob, 0.033f, metal);
    scene.ball(pivot, 0.046f, metal);
    scene.ball(bob, 0.114f, bobColor);
    scene.motionArrow(bob, lift(example::velocityTip(motion)), velocity);
    scene.motionArrow(bob, lift(example::accelerationTip(motion)), acceleration);

    example::label({0.075f, 0.951f}, "Projected damped pendulum", 0.049f);
    example::check(gsetlinewidth(2.0f));
    scene.draw();
    example::dampedLabels(motion, index, velocity, acceleration);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, "projected_damped_pendulum [frame] [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &arguments)
        {
            const unsigned first = example::animationStart(output, arguments);
            example::withOutput(output, [&]
            {
                const example::Shades metal = example::shadedColor(2, {0.30f, 0.39f, 0.48f});
                const example::Shades bob = example::shadedColor(5, {0.17f, 0.68f, 0.57f});
                example::ink(8, example::velocityInk);
                example::ink(9, example::accelerationInk);
                example::animate(output, first, example::DampedPendulum{},
                    [&](const example::DampedPendulum &model, unsigned index) { draw(model, index, metal, bob); });
            });
        });
}

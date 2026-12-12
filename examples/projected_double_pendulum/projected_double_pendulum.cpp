#include <pendulum.h>
#include <projection.h>

namespace
{
void draw(const example::DoublePendulum &model, unsigned index,
    example::Shades metal, example::Shades first, example::Shades second)
{
    const std::array<Gpoint, 3> joints = model.joints();
    const example::Point3 support{0, 0, 0};
    const example::Point3 joint{joints[1].x, joints[1].y, 0};
    const example::Point3 end{joints[2].x, joints[2].y, 0};
    const example::Camera camera({0.5f, 0.51f}, 0.167f, 0.58f, 0.34f);
    example::ProjectedScene scene(camera);
    scene.rod(support, joint, 0.040f, metal);
    scene.rod(joint, end, 0.040f, metal);
    scene.ball(support, 0.070f, metal);
    scene.ball(joint, 0.145f, first);
    scene.ball(end, 0.216f, second);

    example::label({0.075f, 0.955f}, "Projected double pendulum", 0.049f);
    scene.draw();
    example::timeLabel(index);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, "projected_double_pendulum [frame] [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &arguments)
        {
            const unsigned first = example::animationStart(output, arguments);
            example::withOutput(output, [&]
            {
                const example::Shades metal = example::shadedColor(2, {0.29f, 0.39f, 0.48f});
                const example::Shades teal = example::shadedColor(5, {0.149f, 0.576f, 0.639f});
                const example::Shades orange = example::shadedColor(8, {0.875f, 0.502f, 0.318f});
                example::animate(output, first, example::DoublePendulum{},
                    [&](const example::DoublePendulum &model, unsigned index)
                    {
                        draw(model, index, metal, teal, orange);
                    });
            });
        });
}

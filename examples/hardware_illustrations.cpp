#include <menu.h>

namespace
{
constexpr example::Menu<4> menu(
    std::array<const char *, 4>{"PWG logo", "Printer", "Ramtek", "HP 9000"});

void logo()
{
    example::shape({{0.22f, 0.44f}, {0.50f, 0.68f}, {0.78f, 0.44f}, {0.50f, 0.20f}}, 5);
    example::line({{0.22f, 0.44f}, {0.50f, 0.68f}, {0.78f, 0.44f},
        {0.50f, 0.20f}, {0.22f, 0.44f}}, 6);
    example::line({{0.30f, 0.39f}, {0.43f, 0.39f}, {0.47f, 0.48f},
        {0.61f, 0.48f}, {0.69f, 0.55f}}, 7);
    example::label({0.36f, 0.33f}, "P W G", 0.070f, 4);
    example::label({0.20f, 0.125f}, "Plotter Workstation Group", 0.043f);
}

void printer()
{
    example::shape({{0.18f, 0.30f}, {0.73f, 0.30f}, {0.86f, 0.42f}, {0.31f, 0.42f}}, 8);
    example::box(0.18f, 0.31f, 0.73f, 0.48f, 6);
    example::shape({{0.18f, 0.48f}, {0.73f, 0.48f}, {0.86f, 0.59f}, {0.31f, 0.59f}}, 4);
    example::shape({{0.73f, 0.31f}, {0.86f, 0.42f}, {0.86f, 0.59f}, {0.73f, 0.48f}}, 8);
    example::shape({{0.34f, 0.52f}, {0.68f, 0.52f}, {0.73f, 0.70f}, {0.39f, 0.70f}}, 4);
    example::line({{0.38f, 0.58f}, {0.65f, 0.58f}}, 5);
    example::line({{0.39f, 0.62f}, {0.67f, 0.62f}}, 5);
    example::box(0.57f, 0.36f, 0.69f, 0.43f, 5);
    example::box(0.59f, 0.385f, 0.61f, 0.405f, 7);
    example::label({0.24f, 0.17f}, "Line printer", 0.05f);
}

void ramtek()
{
    example::shape({{0.18f, 0.29f}, {0.82f, 0.29f}, {0.87f, 0.68f}, {0.13f, 0.68f}}, 8);
    example::box(0.23f, 0.34f, 0.77f, 0.62f, 5);
    example::line({{0.28f, 0.39f}, {0.38f, 0.55f}, {0.54f, 0.43f}, {0.68f, 0.55f}}, 7);
    for (int index = 0; index < 5; ++index)
    {
        const Gfloat x = 0.69f + 0.022f * index;
        example::box(x, 0.306f, x + 0.012f, 0.319f, index == 0 ? 7 : 6);
    }
    example::label({0.27f, 0.18f}, "Ramtek display", 0.048f);
}

void hp9000()
{
    example::box(0.19f, 0.34f, 0.63f, 0.69f, 6);
    example::box(0.23f, 0.41f, 0.59f, 0.65f, 5);
    example::line({{0.28f, 0.57f}, {0.33f, 0.54f}, {0.28f, 0.51f}}, 7);
    example::line({{0.35f, 0.50f}, {0.41f, 0.50f}}, 7);
    example::box(0.45f, 0.17f, 0.80f, 0.32f, 8);
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 9; ++column)
        {
            const Gfloat x = 0.48f + 0.032f * column;
            const Gfloat y = 0.193f + 0.035f * row;
            example::box(x, y, x + 0.023f, y + 0.022f, 4);
        }
    }
    example::label({0.22f, 0.22f}, "HP 9000", 0.044f);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv,
        "hardware_illustrations [\"PWG logo\"|Printer|Ramtek|\"HP 9000\"] [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &positional)
        {
            if (positional.size() > 1)
            {
                throw std::runtime_error("Specify at most one illustration.");
            }
            std::size_t selected = positional.empty() ? 0 : menu.selection(positional.front());
            constexpr std::array<void (*)(), 4> scenes{logo, printer, ramtek, hp9000};
            example::withOutput(output, [&]
            {
                example::menuColors();
                example::ink(5, {0.07f, 0.14f, 0.23f});
                example::ink(6, {0.65f, 0.68f, 0.72f});
                example::ink(7, {0.32f, 0.92f, 0.67f});
                example::ink(8, {0.43f, 0.47f, 0.53f});
                do
                {
                    menu.draw(selected);
                    scenes[selected]();
                    if (!output.interactive())
                    {
                        break;
                    }
                    for (;;)
                    {
                        const std::optional<Gpoint> point = example::click();
                        if (!point)
                        {
                            return;
                        }
                        if (const std::optional<std::size_t> choice = menu.hit(*point))
                        {
                            selected = *choice;
                            break;
                        }
                    }
                    example::clear();
                } while (output.interactive());
            });
        });
}

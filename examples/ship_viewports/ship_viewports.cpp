#include <ship.h>

#include <array>

namespace
{
struct View
{
    Glimit world;
    Glimit viewport;
    const char *title;
};

void drawView(Gint transform, View view)
{
    const Glimit &bounds = view.viewport;
    example::check(gselntran(0));
    example::line({{bounds.xmin, bounds.ymin}, {bounds.xmax, bounds.ymin},
        {bounds.xmax, bounds.ymax}, {bounds.xmin, bounds.ymax}, {bounds.xmin, bounds.ymin}}, 2);
    example::label({bounds.xmin + 0.011f, bounds.ymin - 0.032f}, view.title, 0.030f);

    example::check(gsetwindow(transform, &view.world));
    example::check(gsetviewport(transform, &view.viewport));
    example::check(gselntran(transform));
    example::ship({0, 0}, 1, 3, 4, 5);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        example::ink(2, {0.35f, 0.50f, 0.60f});
        example::ink(3, {0.18f, 0.36f, 0.48f});
        example::ink(4, {0.65f, 0.32f, 0.19f});
        example::ink(5, {0.96f, 0.89f, 0.70f});
        example::label({0.055f, 0.945f}, "Ship in three viewports", 0.053f);
        example::check(gsetclip(GCLIP));

        constexpr std::array<View, 3> views{{
            {{0, 100, 0, 50}, {0.055f, 0.945f, 0.582f, 0.895f}, "Broadside"},
            {{33, 68, 15, 50}, {0.055f, 0.48f, 0.09f, 0.513f}, "Bridge"},
            {{63, 101, 0, 38}, {0.52f, 0.945f, 0.09f, 0.513f}, "Bow"}
        }};
        for (std::size_t index = 0; index < views.size(); ++index)
        {
            drawView(static_cast<Gint>(index + 1), views[index]);
        }
        example::check(gselntran(0));
        if (output.interactive())
        {
            example::click();
        }
    });
}

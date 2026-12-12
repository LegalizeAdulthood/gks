#include <ship.h>

#include <array>

namespace
{
constexpr Gint foreground = 1;
constexpr Gint distant = 2;
constexpr Gint horizon = 3;

void drawPicture()
{
    example::ink(2, {0.25f, 0.50f, 0.50f});
    example::ink(3, {0.0f, 0.25f, 0.50f});
    example::ink(4, {0.50f, 0.25f, 0.25f});
    example::ink(5, {0.85f, 0.55f, 0.30f});
    example::ink(6, {0.93f, 0.84f, 0.66f});
    example::ink(7, {0.85f, 0.66f, 0.10f});

    example::check(gcreateseg(foreground));
    example::ship({0.05f, 0.26f}, 0.0090f, 3, 5, 6);
    example::check(gcloseseg());

    example::check(gcreateseg(distant));
    example::ship({0.46f, 0.43f}, 0.0048f, 4, 5, 6);
    example::check(gcloseseg());

    example::check(gcreateseg(horizon));
    example::line({{0.05f, 0.51f}, {0.30f, 0.50f}, {0.49f, 0.52f},
        {0.71f, 0.50f}, {0.95f, 0.51f}}, 2);
    example::check(gcloseseg());

    std::array<Gpoint, 8> stars{{{0.14f, 0.75f}, {0.24f, 0.85f}, {0.35f, 0.77f},
        {0.47f, 0.82f}, {0.60f, 0.74f}, {0.72f, 0.86f}, {0.79f, 0.76f}, {0.88f, 0.82f}}};
    example::check(gsetmarkertype(GMK_DOT));
    example::check(gsetmarkersize(2.0f));
    example::check(gsetmarkercolorind(7));
    example::check(gpolymarker(static_cast<Gint>(stars.size()), stars.data()));
}

void drawLegend(bool priorityOrder)
{
    example::label({0.06f, 0.95f}, "Ship segment priorities", 0.047f);
    example::label({0.06f, 0.12f}, priorityOrder
        ? "Priority order: horizon, distant ship, foreground ship"
        : "Drawing order: click to redraw the segments by priority", 0.025f);
}

void redrawInPriorityOrder()
{
    example::check(gsetsegpri(foreground, 0.8f));
    example::check(gsetsegpri(distant, 0.6f));
    example::check(gsetsegpri(horizon, 0.1f));
    example::check(gredrawsegws(example::display));
    drawLegend(true);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, "ship_segment_priorities [before|after] [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &positional)
        {
            if (positional.size() > 1 ||
                (!positional.empty() && positional.front() != "before" && positional.front() != "after"))
            {
                throw std::runtime_error("Select before or after.");
            }
            const bool showBefore = positional.empty() ? output.interactive() : positional.front() == "before";
            example::withOutput(output, [&]
            {
                drawPicture();
                if (showBefore)
                {
                    drawLegend(false);
                    if (!output.interactive() || !example::click())
                    {
                        return;
                    }
                }
                redrawInPriorityOrder();
                if (output.interactive())
                {
                    example::click();
                }
            });
        });
}

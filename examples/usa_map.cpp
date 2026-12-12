#include <example.h>

#include <algorithm>
#include <iterator>

namespace
{
struct Address
{
    int command;
    int x;
    int y;
};

constexpr Address outline[]{
#include <usa_points.inc>
};

void drawMap()
{
    const auto [left, right] = std::minmax_element(std::begin(outline), std::end(outline),
        [](const Address &first, const Address &second) { return first.x < second.x; });
    const auto [bottom, top] = std::minmax_element(std::begin(outline), std::end(outline),
        [](const Address &first, const Address &second) { return first.y < second.y; });
    const Gfloat scale = std::min(0.87f / (right->x - left->x), 0.72f / (top->y - bottom->y));
    const Gfloat centerX = 0.5f * (right->x + left->x);
    const Gfloat centerY = 0.5f * (top->y + bottom->y);

    std::vector<Gpoint> path;
    const auto drawPath = [&]
    {
        if (path.size() > 1)
        {
            example::check(gpolyline(static_cast<Gint>(path.size()), path.data()));
        }
        path.clear();
    };

    example::check(gsetlinecolorind(2));
    for (const Address &point : outline)
    {
        if (point.command == 3)
        {
            drawPath();
        }
        path.push_back({0.5f + scale * (point.x - centerX), 0.46f + scale * (point.y - centerY)});
    }
    drawPath();
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        example::ink(2, {0.22f, 0.59f, 0.78f});
        example::label({0.065f, 0.94f}, "United States outline", 0.052f);
        drawMap();
        if (output.interactive())
        {
            example::click();
        }
    });
}

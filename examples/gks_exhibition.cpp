#include <menu.h>

#include <cmath>

namespace
{
enum class View { Castle, Car, Draw, Cells, Quit };
constexpr example::Menu<5> menu(std::array<const char *, 5>{"Castle", "Car", "Draw", "Cells", "Quit"});
constexpr Glimit canvas{0.06f, 0.94f, 0.14f, 0.79f};
using Strokes = std::vector<std::vector<Gpoint>>;

Gint castleColor(int x, int y)
{
    const bool flag = (x == 16 && y >= 2 && y <= 6) || (y >= 2 && y <= 3 && x >= 16 && x <= 20);
    if (flag)
    {
        return 12;
    }
    const bool tower = ((x >= 8 && x <= 12) || (x >= 20 && x <= 24)) && y >= 6 && y <= 16;
    const bool rampart = x >= 12 && x <= 20 && y >= 9 && y <= 16;
    if (tower || rampart)
    {
        if ((y == 6 || y == 9) && x % 2 == 1)
        {
            return 5;
        }
        if ((x >= 15 && x <= 17 && y > 12) || ((x == 10 || x == 22) && y >= 9 && y <= 11))
        {
            return 8;
        }
        return (x + y) % 5 == 0 ? 4 : 7;
    }
    const int left = x - 4;
    const int right = x - 28;
    const int leafHeight = y - 10;
    if ((left * left + leafHeight * leafHeight <= 11) ||
        (right * right + leafHeight * leafHeight <= 11))
    {
        return (x + 2 * y) % 11 == 0 ? 12 : 9;
    }
    if ((x == 4 || x == 28) && y >= 10 && y <= 16)
    {
        return 11;
    }
    return y >= 16 ? 6 : 5;
}

void castleCells(Grect bounds, Gidim dimensions)
{
    std::vector<Gint> cells;
    for (Guint row = 0; row < dimensions.y_dim; ++row)
    {
        for (Guint column = 0; column < dimensions.x_dim; ++column)
        {
            cells.push_back(castleColor(column * 32 / dimensions.x_dim, row * 20 / dimensions.y_dim));
        }
    }
    example::check(gcellarray(&bounds, &dimensions, cells.data()));
}

void castle()
{
    castleCells({{0.10f, 0.78f}, {0.90f, 0.26f}}, {32, 20});
    example::label({0.10f, 0.19f}, "Castle and trees in a GKS cell array", 0.032f);
}

void cellStudies()
{
    castleCells({{0.08f, 0.75f}, {0.45f, 0.40f}}, {9, 9});
    castleCells({{0.54f, 0.75f}, {0.91f, 0.40f}}, {20, 20});
    example::label({0.08f, 0.35f}, "9 by 9 cells", 0.029f);
    example::label({0.54f, 0.35f}, "20 by 20 cells", 0.029f);
    castleCells({{0.12f, 0.28f}, {0.88f, 0.17f}}, {20, 20});
    example::label({0.12f, 0.11f}, "Same 20 by 20 array stretched to a wide viewport", 0.024f);
}

void disk(Gpoint center, Gfloat radius, Gint color)
{
    std::array<Gpoint, 32> outline{};
    for (std::size_t index = 0; index < outline.size(); ++index)
    {
        const Gfloat angle = 6.28318530718f * static_cast<Gfloat>(index) / outline.size();
        outline[index] = {center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)};
    }
    example::check(gsetfillcolorind(color));
    example::check(gfillarea(static_cast<Gint>(outline.size()), outline.data()));
}

void car()
{
    example::box(0.08f, 0.26f, 0.92f, 0.38f, 8);
    example::line({{0.10f, 0.30f}, {0.29f, 0.30f}}, 7);
    example::line({{0.68f, 0.30f}, {0.90f, 0.30f}}, 7);
    example::shape({{0.15f, 0.41f}, {0.19f, 0.52f}, {0.34f, 0.55f},
        {0.43f, 0.67f}, {0.63f, 0.67f}, {0.74f, 0.55f}, {0.83f, 0.53f},
        {0.87f, 0.48f}, {0.87f, 0.40f}, {0.15f, 0.40f}}, 12);
    example::shape({{0.39f, 0.55f}, {0.45f, 0.63f},
        {0.54f, 0.63f}, {0.54f, 0.55f}}, 5);
    example::shape({{0.57f, 0.55f}, {0.57f, 0.63f},
        {0.61f, 0.63f}, {0.69f, 0.55f}}, 5);
    for (const Gfloat x : {0.32f, 0.72f})
    {
        disk({x, 0.39f}, 0.073f, 11);
        disk({x, 0.39f}, 0.035f, 7);
    }
    example::box(0.84f, 0.47f, 0.875f, 0.502f, 4);
    example::label({0.095f, 0.19f}, "Car illustration", 0.035f);
}

bool captureStroke(Strokes &strokes, Gwstype type)
{
    Gdefstroke setup{};
    example::check(ginqdefstroke(type, 1, &setup));
    example::check(ginitstroke(example::display, 1, 0, nullptr, 0, &setup));

    std::vector<Gpoint> points(setup.maxPoints);
    Gqstroke result{};
    example::check(greqstroke(example::display, 1, points.data(), points.size(), &result));
    if (result.status != GOK)
    {
        return false;
    }
    points.resize(result.count);
    if (points.size() > 1)
    {
        strokes.push_back(std::move(points));
    }
    return true;
}

void drawing(Strokes &strokes)
{
    example::line({{canvas.xmin, canvas.ymin + 0.075f}, {canvas.xmax, canvas.ymin + 0.075f},
        {canvas.xmax, canvas.ymax}, {canvas.xmin, canvas.ymax},
        {canvas.xmin, canvas.ymin + 0.075f}}, 2);

    example::selectCanvas({canvas.xmin, canvas.xmax, canvas.ymin + 0.075f, canvas.ymax});
    example::check(gsetlinecolorind(12));
    example::check(gsetlinewidth(2.0f));
    for (std::vector<Gpoint> &path : strokes)
    {
        example::check(gpolyline(static_cast<Gint>(path.size()), path.data()));
    }
    example::check(gsetlinewidth(1.0f));
    example::check(gselntran(0));
    example::label({0.07f, 0.155f}, "Choose Draw, move the pointer, then click to keep the stroke.",
        0.023f);
}

void draw(View view, Strokes &strokes)
{
    example::label({0.06f, 0.955f}, "GKS exhibition", 0.047f);
    menu.draw(static_cast<std::size_t>(view));
    switch (view)
    {
    case View::Castle: castle(); break;
    case View::Car: car(); break;
    case View::Draw: drawing(strokes); break;
    case View::Cells: cellStudies(); break;
    case View::Quit: break;
    }
}

void palette()
{
    example::menuColors();
    example::ink(5, {0.57f, 0.77f, 0.86f});
    example::ink(6, {0.28f, 0.56f, 0.40f});
    example::ink(7, {0.83f, 0.80f, 0.71f});
    example::ink(8, {0.22f, 0.31f, 0.39f});
    example::ink(9, {0.36f, 0.60f, 0.30f});
    example::ink(11, {0.27f, 0.19f, 0.16f});
    example::ink(12, {0.88f, 0.34f, 0.26f});
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, "gks_exhibition [Castle|Car|Draw|Cells] [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &positional)
        {
            if (positional.size() > 1)
            {
                throw std::runtime_error("Specify at most one exhibition view.");
            }
            View view = positional.empty() ? View::Castle : static_cast<View>(menu.selection(positional.front()));
            if (view == View::Quit)
            {
                return;
            }
            Strokes strokes;
            if (!output.interactive() && view == View::Draw)
            {
                strokes = {{{0.2f, 0.35f}, {0.36f, 0.61f}, {0.53f, 0.40f}, {0.78f, 0.60f}}};
            }
            example::withOutput(output, [&]
            {
                palette();
                draw(view, strokes);
                if (!output.interactive())
                {
                    return;
                }
                while (const std::optional<Gpoint> point = example::click())
                {
                    const std::optional<std::size_t> button = menu.hit(*point);
                    if (!button)
                    {
                        continue;
                    }
                    view = static_cast<View>(*button);
                    if (view == View::Quit)
                    {
                        return;
                    }
                    example::clear();
                    draw(view, strokes);
                    if (view == View::Draw)
                    {
                        example::check(gupdatews(example::display, GPERFORM));
                        if (captureStroke(strokes, output.type))
                        {
                            example::clear();
                            draw(view, strokes);
                        }
                    }
                }
            });
        });
}

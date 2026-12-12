#include <menu.h>

#include <algorithm>
#include <cmath>

namespace
{
enum class Tool { Box, Triangle, Select, Move, Rotate, Scale, Quit };

constexpr example::Menu<7> tools(
    std::array<const char *, 7>{"Box", "Triangle", "Select", "Move", "Rotate", "Scale", "Quit"});
constexpr Gint firstColor = 5;
constexpr Gint colorCount = 5;
constexpr Gfloat paletteStart = 0.08f;
constexpr Gfloat palettePitch = 0.087f;

struct Shape
{
    Gpoint center;
    std::vector<Gpoint> vertices;
    Gint color;
    Gfloat angle = 0.0f;
    Gfloat scale = 1.0f;

    std::vector<Gpoint> outline() const
    {
        const Gfloat x = std::cos(angle) * scale;
        const Gfloat y = std::sin(angle) * scale;
        std::vector<Gpoint> points;
        for (const Gpoint &vertex : vertices)
        {
            points.push_back({center.x + x * vertex.x - y * vertex.y,
                center.y + y * vertex.x + x * vertex.y});
        }
        return points;
    }
};

bool contains(const std::vector<Gpoint> &points, Gpoint target)
{
    bool inside = false;
    Gpoint previous = points.back();
    for (const Gpoint &point : points)
    {
        if ((point.y > target.y) != (previous.y > target.y))
        {
            const Gfloat edgeX = point.x + (previous.x - point.x) *
                (target.y - point.y) / (previous.y - point.y);
            inside ^= target.x < edgeX;
        }
        previous = point;
    }
    return inside;
}

class Editor
{
public:
    void add(Gpoint center, bool triangle)
    {
        std::vector<Gpoint> vertices = triangle
            ? std::vector<Gpoint>{{-0.09f, -0.07f}, {0.09f, -0.07f}, {0, 0.10f}}
            : std::vector<Gpoint>{{-0.10f, -0.065f}, {0.10f, -0.065f},
                {0.10f, 0.065f}, {-0.10f, 0.065f}};
        shapes.push_back({center, std::move(vertices), color});
        selected = &shapes.back();
    }

    void select(Gpoint point)
    {
        const auto found = std::find_if(shapes.rbegin(), shapes.rend(), [&](const Shape &shape)
        {
            return contains(shape.outline(), point);
        });
        selected = found == shapes.rend() ? nullptr : &*found;
    }

    void usePaint(Gint index)
    {
        color = index;
        if (selected)
        {
            selected->color = index;
        }
    }

    void move(Gpoint point)
    {
        if (selected)
        {
            selected->center = point;
        }
    }

    void rotate()
    {
        if (selected)
        {
            selected->angle = std::fmod(selected->angle + 0.785398163f, 6.28318531f);
        }
    }

    void scale()
    {
        if (selected)
        {
            selected->scale = selected->scale >= 1.54f ? 0.8f : selected->scale * 1.25f;
        }
    }

    void draw(Tool tool) const
    {
        example::label({0.06f, 0.96f}, "SLED picture editor", 0.042f);
        tools.draw(static_cast<std::size_t>(tool));
        example::line({{0.06f, 0.15f}, {0.94f, 0.15f}, {0.94f, 0.79f},
            {0.06f, 0.79f}, {0.06f, 0.15f}}, 2);
        example::selectCanvas({0.06f, 0.94f, 0.15f, 0.79f});
        for (const Shape &shape : shapes)
        {
            std::vector<Gpoint> path = shape.outline();
            example::check(gsetfillcolorind(shape.color));
            example::check(gfillarea(static_cast<Gint>(path.size()), path.data()));
            if (&shape == selected)
            {
                path.push_back(path.front());
                example::check(gsetlinecolorind(1));
                example::check(gpolyline(static_cast<Gint>(path.size()), path.data()));
            }
        }
        example::check(gselntran(0));
        for (Gint index = 0; index < colorCount; ++index)
        {
            const Gfloat x = paletteStart + index * palettePitch;
            example::box(x, 0.050f, x + 0.066f, 0.111f, firstColor + index);
            if (firstColor + index == color)
            {
                example::line({{x, 0.042f}, {x + 0.066f, 0.042f}});
            }
        }
        example::label({0.54f, 0.075f}, "Pick a paint color", 0.029f);
    }

private:
    std::vector<Shape> shapes;
    Shape *selected = nullptr;
    Gint color = firstColor;
};

std::optional<Gint> paletteHit(const Gpoint &point)
{
    if (point.y < 0.050f || point.y > 0.111f)
    {
        return std::nullopt;
    }
    for (Gint index = 0; index < colorCount; ++index)
    {
        const Gfloat x = paletteStart + index * palettePitch;
        if (point.x >= x && point.x <= x + 0.066f)
        {
            return firstColor + index;
        }
    }
    return std::nullopt;
}

void edit(Editor &editor, Tool &tool, const Gpoint &point)
{
    if (const std::optional<std::size_t> button = tools.hit(point))
    {
        tool = static_cast<Tool>(*button);
        if (tool == Tool::Rotate)
        {
            editor.rotate();
        }
        if (tool == Tool::Scale)
        {
            editor.scale();
        }
        return;
    }
    if (const std::optional<Gint> paint = paletteHit(point))
    {
        editor.usePaint(*paint);
        return;
    }
    if (point.x < 0.06f || point.x > 0.94f || point.y < 0.15f || point.y > 0.79f)
    {
        return;
    }
    switch (tool)
    {
    case Tool::Box:
    case Tool::Triangle: editor.add(point, tool == Tool::Triangle); break;
    case Tool::Select: editor.select(point); break;
    case Tool::Move: editor.move(point); break;
    case Tool::Rotate:
    case Tool::Scale:
    case Tool::Quit: break;
    }
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        example::menuColors();
        example::ink(5, {0.17f, 0.62f, 0.84f});
        example::ink(6, {0.95f, 0.51f, 0.28f});
        example::ink(7, {0.43f, 0.70f, 0.37f});
        example::ink(8, {0.87f, 0.70f, 0.32f});
        example::ink(9, {0.71f, 0.42f, 0.76f});

        Editor editor;
        editor.add({0.38f, 0.47f}, false);
        editor.add({0.57f, 0.48f}, true);
        editor.usePaint(6);
        editor.select({0.38f, 0.47f});
        editor.rotate();
        editor.scale();
        Tool tool = Tool::Select;
        editor.draw(tool);

        if (!output.interactive())
        {
            return;
        }
        while (const std::optional<Gpoint> point = example::click())
        {
            edit(editor, tool, *point);
            if (tool == Tool::Quit)
            {
                break;
            }
            example::clear();
            editor.draw(tool);
        }
    });
}

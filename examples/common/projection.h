#pragma once

#include <motion_graphics.h>

#include <algorithm>

namespace example
{
struct Point3
{
    Gfloat x;
    Gfloat y;
    Gfloat z;
};

struct ProjectedPoint
{
    Gpoint position;
    Gfloat depth;
    Gfloat scale;
};

class Camera
{
public:
    Camera(Gpoint center, Gfloat scale, Gfloat yaw, Gfloat pitch)
        : center(center), scale(scale), cosYaw(std::cos(yaw)), sinYaw(std::sin(yaw)),
          cosPitch(std::cos(pitch)), sinPitch(std::sin(pitch)) {}

    ProjectedPoint view(Point3 point) const
    {
        constexpr Gfloat distance = 6.0f;
        const Gfloat x = cosYaw * point.x + sinYaw * point.z;
        const Gfloat z = -sinYaw * point.x + cosYaw * point.z;
        const Gfloat y = cosPitch * point.y - sinPitch * z;
        const Gfloat depth = sinPitch * point.y + cosPitch * z;
        const Gfloat magnification = scale * distance / (distance - depth);
        return {{center.x + magnification * x, center.y + magnification * y}, depth, magnification};
    }

private:
    Gpoint center;
    Gfloat scale;
    Gfloat cosYaw;
    Gfloat sinYaw;
    Gfloat cosPitch;
    Gfloat sinPitch;
};

struct Shades
{
    Gint shadow;
    Gint base;
    Gint highlight;
};

inline Shades shadedColor(Gint first, Gcobundl color, Gint workstation = display)
{
    Gcobundl palette[]{
        {0.52f * color.red, 0.52f * color.green, 0.52f * color.blue},
        color,
        {0.5f + 0.5f * color.red, 0.5f + 0.5f * color.green, 0.5f + 0.5f * color.blue}
    };
    Gint index = first;
    for (Gcobundl &entry : palette)
    {
        check(gsetcolorrep(workstation, index++, &entry));
    }
    return {first, first + 1, first + 2};
}

class ProjectedScene
{
public:
    explicit ProjectedScene(const Camera &camera) : camera(camera) {}

    void ball(Point3 center, Gfloat radius, Shades shades)
    {
        const ProjectedPoint point = camera.view(center);
        objects.push_back({point, point, radius, shades, Kind::Ball});
    }

    void rod(Point3 start, Point3 end, Gfloat radius, Shades shades)
    {
        objects.push_back({camera.view(start), camera.view(end), radius, shades, Kind::Rod});
    }

    void motionArrow(Point3 start, Point3 end, Gint color)
    {
        objects.push_back({camera.view(start), camera.view(end), 0, {color, color, color}, Kind::Arrow});
    }

    void draw()
    {
        std::stable_sort(objects.begin(), objects.end(), [](const Object &left, const Object &right)
        {
            return left.depth() < right.depth();
        });
        for (const Object &object : objects)
        {
            switch (object.kind)
            {
            case Kind::Ball: drawBall(object); break;
            case Kind::Rod: drawRod(object); break;
            case Kind::Arrow: example::arrow(object.start.position, object.end.position, object.shades.base); break;
            }
        }
    }

private:
    enum class Kind { Ball, Rod, Arrow };

    struct Object
    {
        ProjectedPoint start;
        ProjectedPoint end;
        Gfloat radius;
        Shades shades;
        Kind kind;

        Gfloat depth() const { return (start.depth + end.depth) / 2.0f; }
    };

    static void drawBall(const Object &object)
    {
        const Gpoint center = object.start.position;
        const Gfloat radius = object.radius * object.start.scale;
        disk(center, radius, object.shades.shadow);
        disk({center.x - 0.15f * radius, center.y + 0.12f * radius},
            0.77f * radius, object.shades.base);
        disk({center.x - 0.35f * radius, center.y + 0.38f * radius},
            0.29f * radius, object.shades.highlight);
    }

    static void drawRod(const Object &object)
    {
        const Gpoint start = object.start.position;
        const Gpoint end = object.end.position;
        const Gfloat x = end.x - start.x;
        const Gfloat y = end.y - start.y;
        const Gfloat length = std::hypot(x, y);
        if (length < 0.00001f)
        {
            return;
        }

        const Gpoint perpendicular{-y / length, x / length};
        const auto edge = [&](ProjectedPoint point, Gfloat offset) -> Gpoint
        {
            const Gfloat width = object.radius * point.scale * offset;
            return {point.position.x + perpendicular.x * width,
                point.position.y + perpendicular.y * width};
        };
        const auto facet = [&](Gfloat first, Gfloat last, Gint color)
        {
            shape({edge(object.start, first), edge(object.end, first),
                edge(object.end, last), edge(object.start, last)}, color);
        };
        facet(-1.0f, -0.47f, object.shades.shadow);
        facet(-0.47f, 0.47f, object.shades.base);
        facet(0.47f, 1.0f, object.shades.highlight);
    }

    Camera camera;
    std::vector<Object> objects;
};
}

#pragma once

#include <gks/request_input.h>

namespace gks
{
inline Gpoint scaleDisplayPoint(Gpoint point, double scale)
{
    return {static_cast<Gfloat>(point.x * scale), static_cast<Gfloat>(point.y * scale)};
}

inline Glimit scaleDisplayLimits(const Glimit &area, double horizontal, double vertical)
{
    return {static_cast<Gfloat>(area.xmin * horizontal), static_cast<Gfloat>(area.xmax * horizontal),
        static_cast<Gfloat>(area.ymin * vertical), static_cast<Gfloat>(area.ymax * vertical)};
}

template<typename Paint>
void paintDisplayEcho(const InputEcho &echo, double scale, Paint paint)
{
    if (scale == 1)
    {
        paint(echo);
        return;
    }
    InputEcho projected = echo;
    projected.area = scaleDisplayLimits(echo.area, scale, scale);
    for (EchoPath &path : projected.paths)
    {
        for (Gpoint &point : path.points)
        {
            point = scaleDisplayPoint(point, scale);
        }
    }
    for (EchoRectangle &shape : projected.rectangles)
    {
        shape.rectangle.ul = scaleDisplayPoint(shape.rectangle.ul, scale);
        shape.rectangle.lr = scaleDisplayPoint(shape.rectangle.lr, scale);
    }
    for (EchoLabel &label : projected.labels)
    {
        label.anchor = scaleDisplayPoint(label.anchor, scale);
    }
    paint(projected);
}
}

#pragma once

#include <gks/workstation.h>

#include <cmath>

namespace gks
{
inline unsigned char colorSample(Gfloat value)
{
    return static_cast<unsigned char>(std::lround(value * 255.0f));
}

template<typename Realize, typename Visit>
void forEachCellColorInRow(const CellArray &array, Guint row, const Realize &realize, const Visit &visit)
{
    for (Guint column = 0; column < array.dimensions.x_dim; ++column)
    {
        visit(column, realize(array.colorAt(column, row)));
    }
}

template<typename Realize, typename Write>
void forEachCellSample(const CellArray &array, bool grayscale, const Realize &realize,
    const Write &write)
{
    for (Guint row = 0; row < array.dimensions.y_dim; ++row)
    {
        forEachCellColorInRow(array, row, realize, [&]([[maybe_unused]] Guint column, const Gcobundl &color)
        {
            write(colorSample(color.red));
            if (!grayscale)
            {
                write(colorSample(color.green));
                write(colorSample(color.blue));
            }
        });
    }
}
}

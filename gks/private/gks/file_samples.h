#pragma once

#include <gks/workstation.h>

#include <cmath>

namespace gks
{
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
    const auto sample = [](Gfloat value)
    {
        return static_cast<unsigned char>(std::lround(value * 255.0f));
    };
    for (Guint row = 0; row < array.dimensions.y_dim; ++row)
    {
        forEachCellColorInRow(array, row, realize, [&]([[maybe_unused]] Guint column, const Gcobundl &color)
        {
            write(sample(color.red));
            if (!grayscale)
            {
                write(sample(color.green));
                write(sample(color.blue));
            }
        });
    }
}
}

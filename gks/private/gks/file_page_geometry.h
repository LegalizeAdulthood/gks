#pragma once

#include <gks/gks.h>

#include <cmath>
#include <limits>

namespace gks
{
struct FilePageGeometry
{
    Gpagesize media;
    bool landscape;
    Gfloat margin;

    Gpagesize orientedMedia() const
    {
        return landscape ? Gpagesize{media.height, media.width} : media;
    }

    Glimit drawable() const
    {
        const Gpagesize size = orientedMedia();
        return {0, size.width - 2 * margin, 0, size.height - 2 * margin};
    }

    Gipoint rasterSize() const
    {
        const Glimit bounds = drawable();
        return {static_cast<Gint>(bounds.xmax) + 1, static_cast<Gint>(bounds.ymax) + 1};
    }

    bool valid(const Glimit *viewport) const
    {
        const Glimit bounds = drawable();
        const double maxDimension = std::numeric_limits<Gint>::max();
        return std::isfinite(media.width) && std::isfinite(media.height)
            && media.width < maxDimension && media.height < maxDimension
            && bounds.xmax > 0 && bounds.ymax > 0
            && (!viewport || (viewport->xmin >= bounds.xmin && viewport->xmax <= bounds.xmax
                && viewport->ymin >= bounds.ymin && viewport->ymax <= bounds.ymax));
    }
};
}

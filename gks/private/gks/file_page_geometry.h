#pragma once

#include <gks/file_escapes.h>

#include <cmath>
#include <limits>
#include <optional>

namespace gks
{
struct FilePageGeometry
{
    Gpagesize media;
    bool landscape;
    Gfloat margin;
    std::optional<Gpageplacement> placement = std::nullopt;

    Gpagesize orientedMedia() const
    {
        return landscape ? Gpagesize{media.height, media.width} : media;
    }

    Gpoint origin() const
    {
        return placement ? Gpoint{placement->left, placement->bottom} : Gpoint{margin, margin};
    }

    Glimit drawable() const
    {
        if (placement)
        {
            return {0, placement->width, 0, placement->height};
        }
        const Gpagesize size = orientedMedia();
        return {0, size.width - 2 * margin, 0, size.height - 2 * margin};
    }

    std::optional<Glimit> backgroundBounds(Gpagebackground policy, const Gcobundl &color) const
    {
        if (policy == GPAGE_BACKGROUND_NONE || (policy == GPAGE_BACKGROUND_AUTO
                && color.red == 1 && color.green == 1 && color.blue == 1))
        {
            return std::nullopt;
        }
        if (policy == GPAGE_BACKGROUND_FULL)
        {
            const Gpoint offset = origin();
            const Gpagesize size = orientedMedia();
            return Glimit{-offset.x, size.width - offset.x, -offset.y, size.height - offset.y};
        }
        return drawable();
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
            && bounds.xmax > 0 && bounds.ymax > 0 && placementFits()
            && (!viewport || (viewport->xmin >= bounds.xmin && viewport->xmax <= bounds.xmax
                && viewport->ymin >= bounds.ymin && viewport->ymax <= bounds.ymax));
    }

private:
    bool placementFits() const
    {
        if (!placement)
        {
            return true;
        }
        const Gpagesize size = orientedMedia();
        return placement->left >= 0 && placement->bottom >= 0
            && placement->width <= size.width - placement->left
            && placement->height <= size.height - placement->bottom;
    }
};
}

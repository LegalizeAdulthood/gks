#pragma once

#include <gks/raster_cell.h>

#include <string>
#include <vector>

namespace gks
{
class RasterPicture
{
public:
    explicit RasterPicture(Gipoint size);

    static bool supportsSize(Gipoint size);
    Gipoint size() const { return dimensions; }
    void paint(CellPixelRect area, Gint color);
    void stroke(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint color, Gfloat width, const Glimit *clip);
    void dot(const Gpoint &point, const Gtran &transform, Gint color, const Glimit *clip);
    std::string rgbSamples(const std::vector<Gcobundl> &palette) const;

private:
    Gipoint dimensions;
    std::vector<Gint> pixels;
};
}

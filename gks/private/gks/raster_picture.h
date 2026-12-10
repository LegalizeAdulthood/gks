#pragma once

#include <gks/raster_cell.h>

#include <string>
#include <vector>

namespace gks
{
Gcobundl realizeRasterMonochrome(const Gcobundl &color);
std::optional<CellPixelRect> rasterDotPixel(const Gpoint &point, const Gtran &transform,
    const Glimit *clip, Gipoint dimensions);

class RasterPicture
{
public:
    explicit RasterPicture(Gipoint size);

    static bool supportsSize(Gipoint size);
    Gipoint size() const { return dimensions; }
    bool empty() const { return !drawn; }
    void clear();
    void paint(CellPixelRect area, Gint color);
    void stroke(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint color, Gfloat width, const Glimit *clip);
    void dot(const Gpoint &point, const Gtran &transform, Gint color, const Glimit *clip);
    void fill(const FillArea &area, const Gtran &transform);
    void cells(const CellArray &array, const Gtran &transform);
    std::string monochromeSamples(Gipoint output, const std::vector<Gcobundl> &palette) const;

private:
    void solid(const FillArea &area, const Gtran &transform, const Glimit *clip);
    bool pattern(const FillArea &area, const Gtran &transform, const Glimit *clip);

    Gipoint dimensions;
    std::vector<Gint> pixels;
    bool drawn = false;
};
}

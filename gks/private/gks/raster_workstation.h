#pragma once

#include <gks/raster_picture.h>

namespace gks
{
class IndexedRasterWorkstation : public Workstation
{
public:
    IndexedRasterWorkstation();

    void drawText(const Text &text, const Gtran &transform) override;
    bool textExtent(const Text &text, const Gtran &transform, Gextent &extent) const override;
    void setColor(Gint index, const Gcobundl &color) override;
    ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override;

protected:
    std::vector<Gcobundl> palette;
};

class RasterWorkstation : public IndexedRasterWorkstation
{
public:
    explicit RasterWorkstation(RasterPicture raster);

    std::optional<Gipoint> rasterSize() const override;
    void polyline(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint colorIndex, Gfloat widthScale, const Glimit *clip) override;
    std::size_t drawDotBatch(const Gpoint *centers, std::size_t count, const Gtran &transform,
        const Glimit *clip, Gint colorIndex) override;
    void fillArea(const FillArea &area, const Gtran &transform) override;
    void cellArray(const CellArray &array, const Gtran &transform) override;

protected:
    RasterPicture picture;
};
}

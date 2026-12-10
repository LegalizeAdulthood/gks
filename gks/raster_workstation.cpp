#include <gks/raster_workstation.h>

#include <gks/postscript.h>
#include <gks/stroke_text.h>

#include <algorithm>
#include <utility>

gks::IndexedRasterWorkstation::IndexedRasterWorkstation()
    : palette(makeWorkstationColorTable(postScriptColorCount,
        postScriptColors.data(), static_cast<Gint>(postScriptColors.size())))
{
}

gks::RasterWorkstation::RasterWorkstation(RasterPicture raster)
    : picture(std::move(raster))
{
}

std::optional<Gipoint> gks::RasterWorkstation::rasterSize() const
{
    return picture.size();
}

void gks::RasterWorkstation::polyline(const std::vector<Gpoint> &points, const Gtran &transform,
    Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip)
{
    picture.stroke(points, transform, lineType, colorIndex, widthScale, clip);
}

std::size_t gks::RasterWorkstation::drawDotBatch(const Gpoint *centers, std::size_t count,
    const Gtran &transform, const Glimit *clip, Gint colorIndex)
{
    for (std::size_t index = 0; index < count; ++index)
    {
        picture.dot(centers[index], transform, colorIndex, clip);
    }
    return count;
}

void gks::RasterWorkstation::fillArea(const FillArea &area, const Gtran &transform)
{
    picture.fill(area, transform);
}

void gks::RasterWorkstation::cellArray(const CellArray &array, const Gtran &transform)
{
    picture.cells(array, transform);
}

void gks::IndexedRasterWorkstation::drawText(const Text &text, const Gtran &transform)
{
    const Glimit *clip = text.clip ? &*text.clip : nullptr;
    const bool filled = usesGliFilledFont(text);
    forEachTextStroke(text, [&](const std::vector<Gpoint> &path)
    {
        if (filled && path.size() >= 3)
        {
            fillArea({path, text.clip, GSOLID, 1, text.colorIndex}, transform);
        }
        polyline(path, transform, GLN_SOLID, text.colorIndex, 1, clip);
    }, filled);
}

bool gks::IndexedRasterWorkstation::textExtent(const Text &text, [[maybe_unused]] const Gtran &transform,
    Gextent &extent) const
{
    extent = strokeTextExtent(text, usesGliFilledFont(text));
    return true;
}

void gks::IndexedRasterWorkstation::setColor(Gint index, const Gcobundl &color)
{
    palette[index] = color;
}

gks::ColorRead gks::IndexedRasterWorkstation::readColors(Gint first, std::size_t count, Gcobundl *colors) const
{
    std::copy_n(palette.begin() + first, count, colors);
    return ColorRead::Complete;
}

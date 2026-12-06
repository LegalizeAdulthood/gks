#include <gks/raster_picture.h>

#include <gks/file_samples.h>
#include <gks/postscript.h>
#include <gks/raster_pattern.h>
#include <gks/terminal_stroke.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

gks::RasterPicture::RasterPicture(Gipoint size)
    : dimensions(size), pixels(static_cast<std::size_t>(size.x) * size.y)
{
}

bool gks::RasterPicture::supportsSize(Gipoint size)
{
    // Bound the raster and its temporary RGB samples before allocating either.
    constexpr Gint maxPixels = 16 * 1024 * 1024;
    return size.x > 0 && size.y > 0 && size.x <= maxPixels / size.y;
}

void gks::RasterPicture::clear()
{
    std::fill(pixels.begin(), pixels.end(), 0);
    drawn = false;
}

void gks::RasterPicture::paint(CellPixelRect area, Gint color)
{
    const Gint left = std::clamp(area.left, 0, dimensions.x);
    const Gint right = std::clamp(area.right, 0, dimensions.x);
    const Gint top = std::clamp(area.top, 0, dimensions.y);
    const Gint bottom = std::clamp(area.bottom, 0, dimensions.y);
    if (left >= right || top >= bottom)
    {
        return;
    }
    drawn = true;
    for (Gint y = top; y < bottom; ++y)
    {
        const std::size_t start = static_cast<std::size_t>(y) * dimensions.x + left;
        std::fill_n(pixels.begin() + start, right - left, color);
    }
}

void gks::RasterPicture::stroke(const std::vector<Gpoint> &points, const Gtran &transform,
    Gint lineType, Gint color, Gfloat width, const Glimit *clip)
{
    constexpr Gint maxWidth = 64;
    strokeTerminalPolyline(points, transform, lineType, std::max(width, 1.0f), clip,
        dimensions, maxWidth, [this, color](const CellPixelRect &span) { paint(span, color); });
}

void gks::RasterPicture::dot(const Gpoint &point, const Gtran &transform, Gint color,
    const Glimit *clip)
{
    const Gfloat scale = workstationScale(transform);
    if (!std::isfinite(scale) || scale < 0)
    {
        return;
    }
    const Gpoint mapped = mapWorkstationPoint(point, transform, scale);
    const MarkerPixelClip bounds = markerPixelClip(transform, clip, scale, dimensions.x, dimensions.y);
    const double x = std::round(mapped.x);
    const double y = dimensions.y - 1 - std::round(mapped.y);
    if (bounds.intersects(x, y, 0))
    {
        paint({static_cast<Gint>(x), static_cast<Gint>(y),
            static_cast<Gint>(x) + 1, static_cast<Gint>(y) + 1}, color);
    }
}

void gks::RasterPicture::fill(const FillArea &area, const Gtran &transform)
{
    if (area.points.size() < 3)
    {
        return;
    }
    const Glimit *clip = area.clip ? &*area.clip : nullptr;
    switch (area.interior)
    {
    case GHOLLOW:
    {
        std::vector<Gpoint> outline = area.points;
        outline.push_back(outline.front());
        stroke(outline, transform, GLN_SOLID, area.colorIndex, 1, clip);
        break;
    }
    case GHATCH:
        forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
            [&](const std::vector<Gpoint> &span)
            {
                stroke(span, transform, GLN_SOLID, area.colorIndex, 1, clip);
            });
        break;
    case GPATTERN:
        if (pattern(area, transform, clip))
        {
            break;
        }
        [[fallthrough]];
    case GSOLID:
        solid(area, transform, clip);
        break;
    }
}

void gks::RasterPicture::solid(const FillArea &area, const Gtran &transform, const Glimit *clip)
{
    const Gfloat scale = workstationScale(transform);
    if (!(scale > 0) || !std::isfinite(scale))
    {
        return;
    }
    const MarkerPixelClip bounds = markerPixelClip(transform, clip, scale, dimensions.x, dimensions.y);
    forEachFillSpan(area.points, transform, clip, [&](const std::vector<Gpoint> &span)
    {
        const Gpoint first = mapWorkstationPoint(span.front(), transform, scale);
        const Gpoint last = mapWorkstationPoint(span.back(), transform, scale);
        const double left = std::max(bounds.left, std::ceil(static_cast<double>(first.x)));
        const double right = std::min(bounds.right + 1, std::ceil(static_cast<double>(last.x)));
        const double row = dimensions.y - 1 - std::round(first.y);
        if (left < right && row >= bounds.top && row <= bounds.bottom)
        {
            const Gint y = static_cast<Gint>(row);
            paint({static_cast<Gint>(left), y, static_cast<Gint>(right), y + 1}, area.colorIndex);
        }
    });
}

bool gks::RasterPicture::pattern(const FillArea &area, const Gtran &transform, const Glimit *clip)
{
    const Gfloat scale = workstationScale(transform);
    if (!(scale > 0) || !std::isfinite(scale))
    {
        return false;
    }
    const MarkerPixelClip bounds = markerPixelClip(transform, clip, scale, dimensions.x, dimensions.y);
    const IndexedPattern &tile = area.indexedPattern ? *area.indexedPattern : fileDefaultPattern();
    return drawAffinePattern(area, tile, transform, scale, dimensions.y - 1, bounds,
        [this](Gint x, Gint y, Gint count, Gint color) { paint({x, y, x + count, y + 1}, color); });
}

void gks::RasterPicture::cells(const CellArray &array, const Gtran &transform)
{
    forEachRasterCell(array, transform, dimensions,
        [this](const CellPixelRect &cell, Gint color) { paint(cell, color); });
}

Gcobundl gks::realizeRasterMonochrome(const Gcobundl &color)
{
    const Gfloat value = fileColor(color, true).red < 0.5f ? 0.0f : 1.0f;
    return {value, value, value};
}

namespace
{
struct SampleRange
{
    Gint first;
    Gint last;
};

SampleRange sourceSamples(Gint position, Gint sourceSize, Gint targetSize)
{
    const Gint first = static_cast<Gint>(static_cast<std::int64_t>(position) * sourceSize / targetSize);
    const Gint next = static_cast<Gint>(static_cast<std::int64_t>(position + 1) * sourceSize / targetSize);
    return {first, std::max(first + 1, next)};
}
}

std::string gks::RasterPicture::monochromeSamples(Gipoint output,
    const std::vector<Gcobundl> &palette) const
{
    if (!supportsSize(output))
    {
        return {};
    }

    std::vector<bool> ink;
    ink.reserve(palette.size());
    for (const Gcobundl &color : palette)
    {
        ink.push_back(realizeRasterMonochrome(color).red == 0);
    }

    std::string samples(static_cast<std::size_t>(output.x) * output.y, '\0');
    for (Gint y = 0; y < output.y; ++y)
    {
        const SampleRange rows = sourceSamples(y, dimensions.y, output.y);
        for (Gint x = 0; x < output.x; ++x)
        {
            const SampleRange columns = sourceSamples(x, dimensions.x, output.x);
            for (Gint row = rows.first; row < rows.last; ++row)
            {
                const std::size_t offset = static_cast<std::size_t>(row) * dimensions.x;
                if (std::any_of(pixels.begin() + offset + columns.first,
                    pixels.begin() + offset + columns.last,
                    [&ink](Gint index) { return ink[index]; }))
                {
                    samples[static_cast<std::size_t>(y) * output.x + x] = '\1';
                    break;
                }
            }
        }
    }
    return samples;
}

std::string gks::RasterPicture::rgbSamples(const std::vector<Gcobundl> &palette) const
{
    using Samples = std::array<char, 3>;
    std::vector<Samples> colors;
    colors.reserve(palette.size());
    for (const Gcobundl &color : palette)
    {
        colors.push_back({static_cast<char>(colorSample(color.red)),
            static_cast<char>(colorSample(color.green)), static_cast<char>(colorSample(color.blue))});
    }

    std::string samples;
    samples.reserve(pixels.size() * 3);
    for (Gint index : pixels)
    {
        const Samples &color = colors[index];
        samples.append(color.data(), color.size());
    }
    return samples;
}

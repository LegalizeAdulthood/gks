#include <gks/raster_picture.h>

#include <gks/file_samples.h>
#include <gks/terminal_stroke.h>

#include <algorithm>
#include <array>
#include <cmath>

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

void gks::RasterPicture::paint(CellPixelRect area, Gint color)
{
    const Gint left = std::clamp(area.left, 0, dimensions.x);
    const Gint right = std::clamp(area.right, 0, dimensions.x);
    const Gint top = std::clamp(area.top, 0, dimensions.y);
    const Gint bottom = std::clamp(area.bottom, 0, dimensions.y);
    if (left >= right)
    {
        return;
    }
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

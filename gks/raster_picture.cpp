#include <gks/raster_picture.h>

#include <gks/file_samples.h>

#include <array>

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

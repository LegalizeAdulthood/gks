#include <gks/png_codec.h>

#include <memory>

#ifdef GKS_HAVE_SVG_PNG
#include <png.h>
#endif

bool gks::supportsPng()
{
#ifdef GKS_HAVE_SVG_PNG
    return true;
#else
    return false;
#endif
}

std::optional<std::string> gks::encodePng([[maybe_unused]] Guint width, [[maybe_unused]] Guint height,
    [[maybe_unused]] bool grayscale, [[maybe_unused]] std::string_view samples)
{
#ifdef GKS_HAVE_SVG_PNG
    const std::size_t channels = grayscale ? 1 : 3;
    if (width == 0 || height == 0 || width > PNG_UINT_31_MAX || height > PNG_UINT_31_MAX
        || samples.size() % channels != 0 || samples.size() / channels % width != 0
        || samples.size() / channels / width != height)
    {
        return std::nullopt;
    }

    png_image image{};
    const std::unique_ptr<png_image, decltype(&png_image_free)> cleanup(&image, png_image_free);
    image.version = PNG_IMAGE_VERSION;
    image.width = width;
    image.height = height;
    image.format = grayscale ? PNG_FORMAT_GRAY : PNG_FORMAT_RGB;
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&image, nullptr, &size, 0, samples.data(), 0, nullptr)
        || size > std::string{}.max_size())
    {
        return std::nullopt;
    }
    std::string bytes(size, '\0');
    const bool encoded = png_image_write_to_memory(&image, bytes.data(), &size, 0,
        samples.data(), 0, nullptr) != 0;
    if (encoded)
    {
        bytes.resize(size);
        return bytes;
    }
#endif
    return std::nullopt;
}

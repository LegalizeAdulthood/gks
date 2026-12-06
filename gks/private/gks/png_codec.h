#pragma once

#include <gks/gks.h>

#include <optional>
#include <string>
#include <string_view>

namespace gks
{
using PngEncoder = std::optional<std::string> (*)(Guint width, Guint height, bool grayscale,
    std::string_view samples);

bool supportsPng();

std::optional<std::string> encodePng(Guint width, Guint height, bool grayscale,
    std::string_view samples);
}

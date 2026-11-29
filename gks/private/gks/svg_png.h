#pragma once

#include <gks/gks.h>

#include <optional>
#include <string>
#include <string_view>

namespace gks
{
using SvgPngEncoder = std::optional<std::string> (*)(Guint width, Guint height, bool grayscale,
    std::string_view samples);

bool svgSupportsPng();

std::optional<std::string> encodeSvgPng(Guint width, Guint height, bool grayscale,
    std::string_view samples);
}

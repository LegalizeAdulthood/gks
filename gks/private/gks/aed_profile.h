#pragma once

#include <gks/aed512.h>

namespace gks::aed
{
struct Profile
{
    Gipoint memory;
    Gipoint raster;
    bool superoam;
};

inline constexpr Profile profile512(Gint height)
{
    return {{aed512Width, aed512CcirHeight}, {aed512Width, height}, true};
}
}

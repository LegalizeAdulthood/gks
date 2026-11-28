#pragma once

#include <gks/aed512.h>
#include <gks/aed767.h>

namespace gks::aed
{
enum class Model { Aed512, Aed767 };

struct Profile
{
    Gipoint memory;
    Gipoint raster;
    Model model;
    bool indexedExtensions;
    bool legacyDfp = false;
};

inline constexpr Profile profile512(Gint height)
{
    return {{aed512Width, aed512CcirHeight}, {aed512Width, height}, Model::Aed512, false};
}

inline constexpr Profile profile767(Gipoint raster, bool legacyDfp)
{
    return {{1024, 1024}, raster, Model::Aed767, true, legacyDfp};
}
}

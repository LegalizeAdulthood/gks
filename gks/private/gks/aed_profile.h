#pragma once

#include <gks/aed1024.h>
#include <gks/aed512.h>
#include <gks/aed767.h>

namespace gks::aed
{
enum class Model { Aed512, Aed767, Aed1024 };

struct Profile
{
    Gipoint memory;
    Gipoint raster;
    Model model;
    bool indexedExtensions;
    bool legacyDfp = false;
    std::optional<TabletMode> tabletMode;
    bool stippleBottomUp = false;
    std::optional<Gipoint> visible;
    std::size_t colors = 256;

    Gipoint visibleRaster() const { return visible.value_or(raster); }
};

inline constexpr Profile profile512(Gint height)
{
    return {{aed512Width, aed512CcirHeight}, {aed512Width, height}, Model::Aed512, false};
}

inline constexpr Profile profile512Superoam(Gint height)
{
    return {{1024, 1024}, {1024, 1024}, Model::Aed512, false, false, std::nullopt,
        false, Gipoint{aed512Width, height}, 4};
}

inline constexpr Profile profile767(Gipoint raster, bool legacyDfp)
{
    return {{1024, 1024}, raster, Model::Aed767, true, legacyDfp};
}

inline constexpr Profile profile1024(Gint height, bool legacyDfp, TabletMode mode)
{
    return {{1024, 1024}, {aed1024StandardRaster.x, height}, Model::Aed1024, true, legacyDfp, mode};
}
}

#pragma once

#include <gks/tek4014.h>

namespace gks::tek
{
struct Profile
{
    Gipoint raster;
    Gipoint wireMaximum;
    bool extraBits;
    bool nativeLineStyles;
    bool writeThrough;
    bool shortAddresses = false;
};

inline constexpr Profile storageProfile(Gwstype type)
{
    if (type == GWSTYPE_TEK4010)
    {
        return {{tek4010Width, tek4010Height}, {tek4010Width - 1, tek4010Height - 1},
            false, false, false, true};
    }
    if (type == GWSTYPE_TEK4014_ENHANCED || type == GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED)
    {
        const bool storage = type == GWSTYPE_TEK4014_ENHANCED;
        return {{tek4014EnhancedWidth, tek4014EnhancedHeight},
            {tek4014EnhancedWidth - 1, tek4014EnhancedHeight - 1}, true, storage, storage, storage};
    }
    return {{tek4014Width, tek4014Height}, {tek4014Width - 1, tek4014Height - 1},
        false, false, type != GWSTYPE_WHIZZARD1645_TEK4014, type == GWSTYPE_TEK4014};
}
}

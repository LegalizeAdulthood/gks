#pragma once

#include <gks/gks.h>

#include <array>

namespace gks::wyse
{
// Nominal RGB approximations of the named colors in Appendix H, in selector
// order. The guide specifies names and selection codes, not RGB values.
inline constexpr std::array<unsigned, 64> rgb{
    0x000000, 0x000080, 0x301060, 0x0000ff, 0x408020, 0x0080a0, 0x3050ff, 0x3090ff,
    0x30ff40, 0x60c0a0, 0x40e0d0, 0x70b4ff, 0x00ff00, 0x009050, 0x00a0a0, 0x00ffff,
    0x982c20, 0x9030e0, 0x4b0082, 0x6040c0, 0x708040, 0x383838, 0xb0e0e6, 0x3050a0,
    0x408040, 0x207080, 0x607080, 0xadd8e6, 0x70d030, 0x70daa0, 0xa8e0c8, 0x80ffff,
    0x980010, 0xf06090, 0x9050a0, 0x800080, 0xa06020, 0xc08090, 0x807080, 0x6040a0,
    0x80a020, 0x90a880, 0x808080, 0x8880c8, 0x7fff00, 0xa8e8a8, 0x80b8a8, 0xc8ffff,
    0xff0000, 0xff3090, 0xff00ff, 0xc080e0, 0xff5020, 0xffc0d0, 0xe080c0, 0xc090ff,
    0xffbf00, 0xd2b48c, 0xb090b0, 0xe6c8ef, 0xffff00, 0xffffa0, 0xfff4dc, 0xffffff};

constexpr Gcobundl selectorColor(Gint selector)
{
    const unsigned value = rgb[selector - 1];
    return {((value >> 16) & 255) / 255.0f, ((value >> 8) & 255) / 255.0f,
        (value & 255) / 255.0f};
}

inline Gint nearestSelector(const Gcobundl &color)
{
    Gfloat bestDistance = 4;
    Gint best = 1;
    for (Gint selector = 1; selector <= static_cast<Gint>(rgb.size()); ++selector)
    {
        const Gcobundl named = selectorColor(selector);
        const Gfloat dr = color.red - named.red;
        const Gfloat dg = color.green - named.green;
        const Gfloat db = color.blue - named.blue;
        const Gfloat distance = dr * dr + dg * dg + db * db;
        if (distance < bestDistance)
        {
            best = selector;
            bestDistance = distance;
        }
    }
    return best;
}

inline Gcobundl realizeColor(const Gcobundl &color)
{
    return selectorColor(nearestSelector(color));
}

constexpr Gint defaultSelector(Gint index)
{
    return index == 0 ? 1 : (index == 1 ? 64 : index);
}

inline constexpr std::array<Gcobundl, rgb.size()> colors = [] {
    std::array<Gcobundl, rgb.size()> values{};
    for (Gint index = 0; index < static_cast<Gint>(values.size()); ++index)
    {
        values[index] = selectorColor(defaultSelector(index));
    }
    return values;
}();
} // namespace gks::wyse
